/******************************************************************************
 * # License
 * <b>Copyright 2022 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and is governed by the
 * sections of the MSLA applicable to Source Code.
 *
 *****************************************************************************/
#include "zwave_network_management_return_route_queue.h"
#include "zwave_network_management_callbacks.h"
#include "zwave_network_management_process.h"
#include "zwave_network_management.h"
#include "zwave_controller_internal.h"
#include "zwapi_protocol_controller.h"
#include "zwapi_protocol_transport.h"
#include <pthread.h>
#include <string.h>

// Private queue of elements to assign
static assign_return_route_t queue[ASSIGN_RETURN_ROUTE_QUEUE_SIZE] = {};

// The queue is used by the API callers, the Network Management FSM thread and
// the Z-Wave API receive thread. Client notifications and Z-Wave API calls are
// never made while holding it.
static pthread_mutex_t queue_mutex = PTHREAD_MUTEX_INITIALIZER;

// Values to set in un-assigned entries for the return route queue
#define UNASSIGNED_ENTRY 0

_Static_assert(ZWAVE_NETWORK_MANAGEMENT_PRIORITY_ROUTE_SIZE == ROUTECACHE_LINE_SIZE, "A priority route request must have the size of the Serial API route");

#include "log.h"
#define LOG_TAG "zwave_network_management_callbacks"

/**
 * @brief Resets the value of a queue entry.
 *
 * @param entry Pointer to an entry in the assign return route queue
 */
static void clear_queue_entry(assign_return_route_t *entry)
{
    // Erase the entry
    memset(entry, 0, sizeof(*entry));
    entry->node_id             = UNASSIGNED_ENTRY;
    entry->destination_node_id = UNASSIGNED_ENTRY;
    entry->state               = ROUTE_STATE_UNASSIGNED_ENTRY;
    entry->reuse_timestamp     = 0;
}

/**
 * @brief Tells the clients of Network Management that a client request is done.
 *
 * @param entry  Copy of the queue entry of the request. Must not be a queue entry.
 * @param status Outcome of the request
 */
static void notify_client_request_completed(const assign_return_route_t *entry, sl_status_t status)
{
    zwave_network_management_return_route_request_t request = {
      .operation           = entry->operation,
      .node_id             = entry->node_id,
      .destination_node_id = entry->destination_node_id,
    };
    memcpy(request.priority_route, entry->priority_route, sizeof(request.priority_route));
    zwave_controller_on_return_route_request_completed(&request, status);
}

/**
 * @brief Sends the request of a queue entry to the Z-Wave API.
 *
 * @param entry Copy of the queue entry to send
 * @returns SL_STATUS_OK if the Z-Wave API accepted the request and will call
 *          on_assign_return_route_complete()
 */
static sl_status_t send_request_to_zwave_api(const assign_return_route_t *entry)
{
    if (!entry->is_client_request) {
        const sl_status_t status = zwapi_assign_return_route(entry->node_id, entry->destination_node_id, &on_assign_return_route_complete);
        if (status == SL_STATUS_OK) {
            // The chip replaces the return routes of the node, also a priority one.
            zwave_controller_on_return_routes_changed_by_zpc(entry->node_id);
        }
        return status;
    }

    switch (entry->operation) {
        case ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY:
            // ZPC is the SUC, and the SUC has its own Serial API command.
            if (entry->destination_node_id == zwave_network_management_get_node_id()) {
                return zwapi_assign_priority_suc_return_route(entry->node_id, entry->priority_route, &on_assign_return_route_complete);
            }
            return zwapi_assign_priority_return_route(entry->node_id, entry->destination_node_id, entry->priority_route, &on_assign_return_route_complete);
        case ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE:
            return zwapi_delete_return_route(entry->node_id, &on_assign_return_route_complete);
        case ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE_SUC:
            return zwapi_delete_suc_return_route(entry->node_id, &on_assign_return_route_complete);
    }
    return SL_STATUS_NOT_SUPPORTED;
}

void zwave_network_management_return_route_clear_queue()
{
    assign_return_route_t aborted[ASSIGN_RETURN_ROUTE_QUEUE_SIZE];
    uint8_t aborted_count = 0;

    pthread_mutex_lock(&queue_mutex);
    for (uint8_t i = 0; i < ASSIGN_RETURN_ROUTE_QUEUE_SIZE; i++) {
        if (queue[i].is_client_request && queue[i].state != ROUTE_STATE_UNASSIGNED_ENTRY) {
            aborted[aborted_count++] = queue[i];
        }
        clear_queue_entry(&queue[i]);
    }
    pthread_mutex_unlock(&queue_mutex);

    // Every client request gets its report, also when it never reached the Z-Wave API.
    for (uint8_t i = 0; i < aborted_count; i++) {
        notify_client_request_completed(&aborted[i], SL_STATUS_ABORT);
    }
}

bool we_have_return_routes_to_assign(zwave_node_id_t node_id)
{
    bool found = false;
    pthread_mutex_lock(&queue_mutex);
    for (uint8_t i = 0; i < ASSIGN_RETURN_ROUTE_QUEUE_SIZE; i++) {
        if ((queue[i].node_id == node_id) && (queue[i].state != ROUTE_STATE_ESTABLISHED)) {
            found = true;
            break;
        }
    }
    pthread_mutex_unlock(&queue_mutex);
    return found;
}

sl_status_t zwave_network_management_return_route_add_to_queue(const assign_return_route_t *request)
{
    sl_status_t status = SL_STATUS_FULL;

    pthread_mutex_lock(&queue_mutex);
    for (uint8_t i = 0; i < ASSIGN_RETURN_ROUTE_QUEUE_SIZE; i++) {
        // Clear entry if it can be reused now.
        if ((queue[i].state == ROUTE_STATE_ESTABLISHED) && (queue[i].reuse_timestamp < clock_time())) {
            sl_log_debug(LOG_TAG, "Clearing Return Route queue entry %i for reuse.", i);
            clear_queue_entry(&queue[i]);
        }
        // Check if we already have this return route in the queue (in progress or not).
        // A client asked for this explicitly, so its requests are never dropped.
        if (!request->is_client_request && (queue[i].node_id == request->node_id) && (queue[i].destination_node_id == request->destination_node_id)) {
            sl_log_debug(LOG_TAG,
                         "Assign Return Route request for NodeID %i towards NodeID %i "
                         "already in progress or recently done. Ignoring new request.",
                         request->node_id,
                         request->destination_node_id);
            pthread_mutex_unlock(&queue_mutex);
            return SL_STATUS_OK;
        }
    }

    // If not, find the first available slot:
    for (uint8_t i = 0; i < ASSIGN_RETURN_ROUTE_QUEUE_SIZE; i++) {
        if (queue[i].node_id == UNASSIGNED_ENTRY) {
            queue[i]                 = *request;
            queue[i].state           = ROUTE_STATE_NOT_ESTABLISHED;
            queue[i].reuse_timestamp = 0;
            status                   = SL_STATUS_OK;
            break;
        }
    }
    pthread_mutex_unlock(&queue_mutex);

    if (status == SL_STATUS_OK) {
        zwave_network_management_post_event(NM_EV_ASSIGN_RETURN_ROUTE_START, NULL);
        return SL_STATUS_OK;
    }

    // No luck queue is full, we just return fail.
    sl_log_debug(LOG_TAG,
                 "Assign Return Route request queue is full. "
                 "Ignoring request for NodeID %i towards NodeID %i.",
                 request->node_id,
                 request->destination_node_id);
    return SL_STATUS_FULL;
}

sl_status_t zwave_network_management_return_route_assign_next()
{
    while (true) {
        assign_return_route_t entry;
        uint8_t index = ASSIGN_RETURN_ROUTE_QUEUE_SIZE;

        pthread_mutex_lock(&queue_mutex);
        // Do not assign the next if one is in progress:
        for (uint8_t i = 0; i < ASSIGN_RETURN_ROUTE_QUEUE_SIZE; i++) {
            if (queue[i].state == ROUTE_STATE_IN_PROGRESS) {
                pthread_mutex_unlock(&queue_mutex);
                return SL_STATUS_IN_PROGRESS;
            }
        }

        // None in progress, find the first entry to send to the Z-Wave API.
        // It is marked in progress before the call, since the Z-Wave API can
        // call back as soon as it accepted the request.
        for (uint8_t i = 0; i < ASSIGN_RETURN_ROUTE_QUEUE_SIZE; i++) {
            if (queue[i].state == ROUTE_STATE_NOT_ESTABLISHED) {
                index          = i;
                queue[i].state = ROUTE_STATE_IN_PROGRESS;
                entry          = queue[i];
                break;
            }
        }
        pthread_mutex_unlock(&queue_mutex);

        if (index == ASSIGN_RETURN_ROUTE_QUEUE_SIZE) {
            // We are not assigning anything anymore
            return SL_STATUS_IDLE;
        }

        sl_log_debug(LOG_TAG, "Establishing return route from NodeIDs %d -> %d", entry.node_id, entry.destination_node_id);
        if (SL_STATUS_OK == send_request_to_zwave_api(&entry)) {
            return SL_STATUS_IN_PROGRESS;
        }

        // The Z-Wave API refused it. A client request is reported and freed,
        // ZPC's own request waits out the cooldown, then we try the next one.
        pthread_mutex_lock(&queue_mutex);
        if (queue[index].state == ROUTE_STATE_IN_PROGRESS) {
            if (entry.is_client_request) {
                clear_queue_entry(&queue[index]);
            } else {
                queue[index].state           = ROUTE_STATE_ESTABLISHED;
                queue[index].reuse_timestamp = clock_time() + ASSIGN_RETURN_ROUTE_COOLDOWN;
            }
        }
        pthread_mutex_unlock(&queue_mutex);
        if (entry.is_client_request) {
            notify_client_request_completed(&entry, SL_STATUS_FAIL);
        }
    }
}

void on_assign_return_route_complete(uint8_t status)
{
    assign_return_route_t completed[ASSIGN_RETURN_ROUTE_QUEUE_SIZE];
    uint8_t completed_count = 0;

    // Mark the route as completed, un-assign the entry that was in progress
    // It should be only 1 ideally
    pthread_mutex_lock(&queue_mutex);
    for (uint8_t i = 0; i < ASSIGN_RETURN_ROUTE_QUEUE_SIZE; i++) {
        if (queue[i].state == ROUTE_STATE_IN_PROGRESS) {
            if (queue[i].is_client_request) {
                // A client has its own report and does not need a cooldown.
                completed[completed_count++] = queue[i];
                clear_queue_entry(&queue[i]);
            } else {
                queue[i].state           = ROUTE_STATE_ESTABLISHED;
                queue[i].reuse_timestamp = clock_time() + ASSIGN_RETURN_ROUTE_COOLDOWN;
            }
        }
    }
    pthread_mutex_unlock(&queue_mutex);

    // ZPC's own assignments do not care about the status, the clients do.
    for (uint8_t i = 0; i < completed_count; i++) {
        if (status != TRANSMIT_COMPLETE_OK) {
            sl_log_info(LOG_TAG, "Return route request for NodeID %d failed with transmit status 0x%02X", completed[i].node_id, status);
        }
        notify_client_request_completed(&completed[i], (status == TRANSMIT_COMPLETE_OK) ? SL_STATUS_OK : SL_STATUS_FAIL);
    }

    // If we have more to do, do it immediately.
    // Else tell the NM state machine that we are done.
    sl_status_t assign_next_status = zwave_network_management_return_route_assign_next();
    if (assign_next_status != SL_STATUS_IN_PROGRESS) {
        zwave_network_management_post_event(NM_EV_ASSIGN_RETURN_ROUTE_COMPLETED, NULL);
    }
}
