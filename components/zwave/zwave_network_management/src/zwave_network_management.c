/* © 2019 Silicon Laboratories Inc. */
/******************************************************************************
 * @file zwave_network_management.c
 * @brief Implementation of zwave_network_management
 *
 * # License
 * <b>Copyright 2021 Silicon Laboratories Inc. www.silabs.com</b>
 *
 *
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and is governed by the
 * sections of the MSLA applicable to Source Code.
 *
 ******************************************************************************/
#include "zwave_network_management.h"
#include "zwave_network_management_process.h"
#include "zwave_network_management_return_route_queue.h"
#include "zwave_network_management_helpers.h"
#include "nm_state_machine.h"

#include "zwave_controller.h"
#include "zwave_controller_types.h"
#include "zwapi_protocol_controller.h"
#include "zwave_s2_keystore.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#define LOG_TAG "zwave_network_managment"

void zwave_network_management_enable_smart_start_add_mode(bool enabled)
{
    // We update the enable state no matter what.
    nms.smart_start_add_mode_enabled = enabled;
    zwave_network_management_post_event(NM_EV_SMART_START_ENABLE, 0);
}

void zwave_network_management_enable_smart_start_learn_mode(bool enabled)
{
    // Tell NMS to use SmartStart learn mode when possible.
    nms.smart_start_learn_mode_enabled = enabled;
    zwave_network_management_post_event(NM_EV_SMART_START_ENABLE, 0);
}

zwave_network_management_state_t zwave_network_management_get_state()
{
    return nm_state_load();
}

zwave_network_management_activity_t zwave_network_management_get_activity(zwave_network_management_state_t state)
{
    switch (state) {
        case NM_WAITING_FOR_ADD:
        case NM_NODE_FOUND:
        case NM_WAIT_FOR_PROTOCOL:
        case NM_WAIT_FOR_SECURE_ADD:
        case NM_REPLACE_FAILED_REQ:
        case NM_PREPARE_SUC_INCLISION:
        case NM_WAIT_FOR_SUC_INCLUSION:
        case NM_PROXY_INCLUSION_WAIT_NIF:
        case NM_WAIT_FOR_TX_TO_SELF_DESTRUCT:
        case NM_WAIT_FOR_SELF_DESTRUCT_REMOVAL:
            return ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_INCLUSION_ONGOING;

        case NM_SEND_NOP:
            if (nms.flags & (NMS_FLAG_SMART_START_INCLUSION | NMS_FLAG_S2_ADD)) {
                return ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_INCLUSION_ONGOING;
            }
            return ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_EXCLUSION_ONGOING;

        case NM_WAITING_FOR_NODE_REMOVAL:
        case NM_WAITING_FOR_FAILED_NODE_REMOVAL:
        case NM_FAILED_NODE_REMOVE:
            return ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_EXCLUSION_ONGOING;

        case NM_LEARN_MODE:
        case NM_LEARN_MODE_STARTED:
        case NM_WAIT_FOR_SECURE_LEARN:
            return ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_LEARNING_ONGOING;

        case NM_SET_DEFAULT:
        case NM_ASSIGNING_RETURN_ROUTE:
        case NM_NEIGHBOR_DISCOVERY_ONGOING:
            return ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_INTERNAL_ONGOING;

        case NM_IDLE:
            return ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_IDLE;

        default:
            return ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_UNKNOWN;
    }
}

sl_status_t zwave_network_management_add_node_with_dsk(const zwave_dsk_t dsk, zwave_keyset_t user_requested_keys, zwave_protocol_t preferred_inclusion)
{
    if (false == network_management_is_ready_for_a_new_operation()) {
        sl_log_info(LOG_TAG,
                    "Network management is not ready for a new operation. "
                    "Ignoring Add node with DSK request.\n");
        return SL_STATUS_FAIL;
    }

    // Stack copy: post_event embeds a by-value copy in the queue entry.
    smartstart_event_data_t smartstart_event_data = {};
    memcpy(smartstart_event_data.dsk, dsk, sizeof(zwave_dsk_t));
    smartstart_event_data.user_requested_keys = user_requested_keys;
    smartstart_event_data.preferred_inclusion = preferred_inclusion;
    zwave_network_management_post_event(NM_EV_NODE_ADD_SMART_START, (void *)&smartstart_event_data);
    return SL_STATUS_OK;
}

sl_status_t zwave_network_management_set_default()
{
    // If assigning return routes, just abort this
    if (nm_state_load() == NM_ASSIGNING_RETURN_ROUTE) {
        zwave_network_management_return_route_clear_queue();
        nm_state_store(NM_IDLE);
    }
    if (nm_state_load() != NM_IDLE) {
        sl_log_info(LOG_TAG,
                    "Network management is busy. "
                    "Ignoring Set Default request.\n");
        return SL_STATUS_BUSY;
    }
    sl_log_info(LOG_TAG,
                "Reset step: Initiating a Z-Wave "
                "API Set Default / Reset operation\n");
    zwave_network_management_post_event(NM_EV_SET_DEFAULT, 0);
    return SL_STATUS_OK;
}

static sl_status_t zwave_network_management_prepare_remove_failed(zwave_node_id_t node_id)
{
    if (false == network_management_is_ready_for_a_new_operation()) {
        sl_log_info(LOG_TAG,
                    "Network management is not ready for a new operation. "
                    "Ignoring Remove Failed node request.\n");
        return SL_STATUS_FAIL;
    }

    zwave_nodemask_t node_list = {};
    network_management_copy_cached_node_list(node_list);
    if (!ZW_IS_NODE_IN_MASK(node_id, node_list)) {
        sl_log_info(LOG_TAG,
                    "NodeID %d is not part of the network. "
                    "Ignoring Remove Failed node request.\n",
                    node_id);
        return SL_STATUS_NOT_FOUND;
    }

    nms.node_id_being_handled = node_id;
    return SL_STATUS_OK;
}

sl_status_t zwave_network_management_remove_failed(zwave_node_id_t node_id)
{
    sl_status_t status = zwave_network_management_prepare_remove_failed(node_id);
    if (status != SL_STATUS_OK) {
        return status;
    }

    sl_log_info(LOG_TAG, "Initiating a Remove Offline operation for NodeID: %d\n", node_id);
    zwave_network_management_post_event(NM_EV_REMOVE_FAILED, 0);
    return SL_STATUS_OK;
}

sl_status_t zwave_network_management_remove_node(zwave_node_id_t node_id)
{
    if (node_id > ZW_MAX_NODES) {
        sl_log_warning(LOG_TAG, "Cannot target NodeID %d for exclusion; targeted removal supports NodeIDs 1 through %d\n", node_id, ZW_MAX_NODES);
        return SL_STATUS_INVALID_PARAMETER;
    }

    if (false == network_management_is_ready_for_a_new_operation()) {
        sl_log_info(LOG_TAG,
                    "Network management is not ready for a new operation. "
                    "Ignoring Remove Node request.\n");
        return SL_STATUS_FAIL;
    }

    sl_log_info(LOG_TAG, "Initiating a Z-Wave Network Exclusion\n");
    nms.exclusion_node_id_filter = node_id;
    zwave_network_management_post_event(NM_EV_NODE_REMOVE, 0);
    return SL_STATUS_OK;
}

static sl_status_t zwave_network_management_stop_add_mode()
{
    // Checking if the network management operation is in NM_WAITING_FOR_ADD state,
    // and if it does, we stop adding process before Z-Wave Serial API sends
    // ADD_NODE_STATUS_NODE_FOUND event.
    if (nm_state_load() == NM_WAITING_FOR_ADD) {
        sl_log_info(LOG_TAG, "Aborting a Z-Wave add node operation\n");
        zwave_network_management_post_event(NM_EV_ABORT, 0);
        return SL_STATUS_OK;
    }
    return SL_STATUS_FAIL;
}

sl_status_t zwave_network_management_abort()
{
    if (zwave_network_management_stop_add_mode() == SL_STATUS_OK) {
        return SL_STATUS_OK;
    }

    if (nm_state_load() != NM_IDLE) {
        sl_log_info(LOG_TAG, "Aborting ongoing Z-Wave Network Management operation\n");
        zwave_network_management_post_event(NM_EV_ABORT, 0);
        return SL_STATUS_OK;
    }

    return SL_STATUS_IDLE;
}

sl_status_t zwave_network_management_add_node()
{
    if (false == network_management_is_ready_for_a_new_operation()) {
        sl_log_info(LOG_TAG,
                    "Network management is not ready for a new operation. "
                    "Ignoring Add node request.\n");
        return SL_STATUS_FAIL;
    }

    sl_log_info(LOG_TAG, "Initiating a Z-Wave Network Inclusion\n");
    zwave_network_management_post_event(NM_EV_NODE_ADD, 0);
    return SL_STATUS_OK;
}

sl_status_t zwave_network_management_keys_set(bool accept, bool csa, zwave_keyset_t granted_keys)
{
    if ((nm_state_load() != NM_WAIT_FOR_SECURE_ADD) || (nms.expected_s2_user_input != NM_S2_USER_INPUT_GRANT_KEYS)) {
        sl_log_error(LOG_TAG,
                     "The Network Management S2 key set operation will not be performed "
                     "since a key response is not expected.\n");
        return SL_STATUS_BUSY;
    }
    nms.accepted_s2_bootstrapping = accept;
    nms.granted_keys              = granted_keys;
    nms.accepted_csa              = csa;
    nms.expected_s2_user_input    = NM_S2_USER_INPUT_NONE;
    zwave_network_management_post_event(NM_EV_ADD_SECURITY_KEYS_SET, 0);
    return SL_STATUS_OK;
}

sl_status_t zwave_network_management_dsk_set(zwave_dsk_t dsk)
{
    if ((nm_state_load() != NM_WAIT_FOR_SECURE_ADD) || (nms.expected_s2_user_input != NM_S2_USER_INPUT_ACCEPT_DSK)) {
        sl_log_error(LOG_TAG,
                     "The Network Management S2 DSK set operation will not be performed "
                     "since a DSK response is not expected.\n");
        return SL_STATUS_BUSY;
    }
    memcpy(nms.verified_dsk_input, dsk, sizeof(zwave_dsk_t));
    nms.expected_s2_user_input = NM_S2_USER_INPUT_NONE;
    zwave_network_management_post_event(NM_EV_ADD_SECURITY_DSK_SET, 0);
    return SL_STATUS_OK;
}

sl_status_t zwave_network_management_learn_mode(zwave_learn_mode_t mode)
{
    if (mode == ZWAVE_NETWORK_MANAGEMENT_LEARN_NONE) {
        if (nm_state_load() == NM_LEARN_MODE) {
            zwave_network_management_post_event(NM_EV_ABORT, 0);
        }
        return SL_STATUS_OK;
    }

    if (false == network_management_is_ready_for_a_new_operation()) {
        sl_log_info(LOG_TAG,
                    "Network management is not ready for a new operation. "
                    "Ignoring Learn Mode request.\n");
        return SL_STATUS_FAIL;
    }

    nms.learn_mode_intent = mode;
    zwave_network_management_post_event(NM_EV_LEARN_SET, 0);
    return SL_STATUS_OK;
}

bool zwave_network_management_is_zpc_sis()
{
    const bool we_have_the_sis_role = ((nms.controller_capabilities_bitmask & CONTROLLER_IS_SECONDARY) == 0) && (nms.controller_capabilities_bitmask & CONTROLLER_NODEID_SERVER_PRESENT) && (nms.controller_capabilities_bitmask & CONTROLLER_IS_SUC);

    return we_have_the_sis_role;
}

bool zwave_network_management_is_protocol_sending_frames_to_node(zwave_node_id_t node_id)
{
    return (we_have_return_routes_to_assign(node_id) || (nm_state_load() == NM_NEIGHBOR_DISCOVERY_ONGOING && nms.node_id_being_handled == node_id));
}

sl_status_t zwave_network_management_request_node_neighbor_discovery(zwave_node_id_t node_id)
{
    if (false == network_management_is_ready_for_a_new_operation()) {
        sl_log_info(LOG_TAG,
                    "Network management is not ready for a new operation. "
                    "Ignoring Request node neighbor request.\n");
        return SL_STATUS_FAIL;
    }

    zwave_network_management_post_event(NM_EV_REQUEST_NODE_NEIGHBOR_REQUEST, (void *)(intptr_t)node_id);

    return SL_STATUS_OK;
}

sl_status_t zwave_network_management_start_proxy_inclusion(zwave_node_id_t node_id, zwave_node_info_t nif, uint8_t inclusion_step)
{
    if (false == network_management_is_ready_for_a_new_operation()) {
        sl_log_info(LOG_TAG,
                    "Network management is not ready for a new operation. "
                    "Ignoring start proxy inclusion request.\n");
        return SL_STATUS_FAIL;
    }
    nms.node_id_being_handled = node_id;
    nms.flags                 = 0;
    nms.node_info             = nif;
    nms.proxy_inclusion_step  = inclusion_step;
    zwave_network_management_post_event(NM_EV_START_PROXY_INCLUSION, 0);
    return SL_STATUS_OK;
}

sl_status_t zwave_network_management_assign_return_route(zwave_node_id_t node_id, zwave_node_id_t destination_node_id)
{
    if (zwave_controller_is_reset_ongoing()) {
        sl_log_debug(LOG_TAG,
                     "Z-Wave controller is resetting."
                     "Ignoring Assign Return Route request.\n");
        return SL_STATUS_FAIL;
    }

    assign_return_route_t assign_return_request = {.node_id = node_id, .destination_node_id = destination_node_id};
    return zwave_network_management_return_route_add_to_queue(&assign_return_request);
}

sl_status_t zwave_network_management_request_return_route(const zwave_network_management_return_route_request_t *request)
{
    if (zwave_controller_is_reset_ongoing()) {
        sl_log_debug(LOG_TAG,
                     "Z-Wave controller is resetting."
                     "Ignoring Return Route request.\n");
        return SL_STATUS_FAIL;
    }

    // Return routes are carried out one at a time, but not next to inclusion,
    // exclusion or other operations.
    const zwave_network_management_state_t state = nm_state_load();
    if (state != NM_IDLE && state != NM_ASSIGNING_RETURN_ROUTE) {
        sl_log_info(LOG_TAG,
                    "Network management is not ready for a new operation. "
                    "Ignoring Return Route request.\n");
        return SL_STATUS_BUSY;
    }

    assign_return_route_t queue_entry = {
      .node_id             = request->node_id,
      .destination_node_id = request->destination_node_id,
      .is_client_request   = true,
      .operation           = request->operation,
    };
    memcpy(queue_entry.priority_route, request->priority_route, sizeof(queue_entry.priority_route));

    sl_status_t status = zwave_network_management_return_route_add_to_queue(&queue_entry);
    return (status == SL_STATUS_FULL) ? SL_STATUS_BUSY : status;
}

bool zwave_network_management_is_busy()
{
    if (nm_state_load() != NM_IDLE) {
        return true;
    }
    return false;
}

zwave_home_id_t zwave_network_management_get_home_id()
{
    return nm_cached_home_id_load();
}

zwave_node_id_t zwave_network_management_get_node_id()
{
    return nm_cached_node_id_load();
}

uint16_t zwave_network_management_get_network_size()
{
    uint16_t number_of_nodes   = 0;
    zwave_nodemask_t node_list = {};
    network_management_copy_cached_node_list(node_list);
    for (zwave_node_id_t n = ZW_MIN_NODE_ID; n <= ZW_LR_MAX_NODE_ID; n++) {
        if (ZW_IS_NODE_IN_MASK(n, node_list)) {
            number_of_nodes += 1;
        }
    }

    return number_of_nodes;
}

void zwave_network_management_get_network_node_list(zwave_nodemask_t node_list)
{
    network_management_copy_cached_node_list(node_list);
}

zwave_keyset_t zwave_network_management_get_granted_keys()
{
    return zwave_s2_keystore_get_assigned_keys();
}
