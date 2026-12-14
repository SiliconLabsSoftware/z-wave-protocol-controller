
/******************************************************************************
 * # License
 * <b>Copyright 2021 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and is governed by the
 * sections of the MSLA applicable to Source Code.
 *
 *****************************************************************************/
// Includes from this component
#include "zwave_s2_transport.h"
#include "zwave_s2_keystore.h"
#include "zwave_s2_internal.h"

// Includes from LibS2
#include "S2.h"
#include "s2_inclusion.h"
#include "s2_keystore.h"
#include "s2_protocol.h"
#include "s2_classcmd.h"

// Generic includes
#include <pthread.h>
#include <stdio.h>
#include <string.h>

// Includes from other components
#include "zwave_controller_connection_info.h"
#include "zwave_command_class_indices.h"
#include "zwave_controller_internal.h"
#include "zwave_controller_storage.h"
#include "zwave_network_management.h"
#include "zwave_rx.h"
#include "zwave_tx.h"
#include "zwave_tx_groups.h"
#include "zwave_utils.h"
#include "clock_platform.h"

#include "log.h"
#define LOG_TAG "zwave_s2_transport"

/* Verify Delivery timeout in end nodes. Current 500 and 700 series nodes have a fixed timeout.
 * If that changes, this timeout must be calculated in a more sophisticated way. Unit: milliseconds. */
#define END_NODE_VERIFY_DELIVERY_TIMEOUT 500

// This is the time it takes a z-wave node to do 3*S2 frame decryption + generating a nonce report
#define NONCE_REP_TIME                       250
#define SECURITY_2_NONCE_GET                 0x01
#define SECURITY_2_COMMANDS_SUPPORTED_REPORT 0x0E
#define INVALID_KEY_ID                       0xFF

// Frame parsing constants
#define S2_NONCE_REPORT_MOS_SOS_INDEX 3
#define S2_NONCE_REPORT_MOS_SOS_MASK  0x3

// Number of nodes per byte in NLS state node mask
#define NLS_ENABLED_NODES_PER_BYTE 8

struct S2 *s2_ctx;

typedef enum { SINGLECAST, MULTICAST } zwave_s2_current_transmission_type_t;

// Session data for send data call
typedef struct s2_transport_session_state {
        on_zwave_tx_send_data_complete_t s2_send_callback;
        void *s2_send_user;
        /* Holds the TX_STATUS_TYPE of ZW_SendDataXX() callback for the most recent S2 frame */
        zwapi_tx_report_t s2_send_tx_status;
        clock_time_t transmit_start_time;
        zwave_s2_current_transmission_type_t current_transmission_type;
        zwave_tx_session_id_t parent_session_id;
        bool valid_parent_session_id;
        uint8_t last_frame_data[ZWAVE_MAX_FRAME_SIZE];
        uint16_t last_frame_data_length;
        protocol_metadata_t protocol_metadata;
        zwave_tx_options_t tx_options;
        bool inclusion_in_progress;
        bool abort_in_progress;
        uint8_t abort_generation;
} s2_transport_session_state_t;

// Z-Wave TX settings
static s2_transport_session_state_t state = {};
static protocol_metadata_t app_frame_generation_tags[256];

// Secure NIF contents
static uint8_t secure_nif[ZWAVE_MAX_FRAME_SIZE];
static uint8_t secure_nif_length;

// NLS context
typedef struct s2_node_nls_context {
        zwave_nodemask_t node_list;          // bitmask containing NLS enabled nodes in the network
        uint16_t node_list_length;           // length of the list in bytes (is not equal to the number of nodes in the network)
        zwave_node_id_t next_sent_node_id;   // node ID of the NLS enabled node to be sent next
        uint16_t nls_enabled_node_cnt;       // total number of NLS enabled nodes in the network
        uint16_t nls_enabled_node_sent_cnt;  // number of NLS enabled nodes already sent to the joining node
} s2_node_nls_context_t;

static s2_node_nls_context_t node_nls_context = {0};

static pthread_mutex_t s2_transport_mutex;
static pthread_once_t s2_transport_mutex_once = PTHREAD_ONCE_INIT;

static void s2_transport_mutex_init_once(void)
{
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&s2_transport_mutex, &attr);
    pthread_mutexattr_destroy(&attr);
}

void zwave_s2_transport_lock(void)
{
    pthread_once(&s2_transport_mutex_once, s2_transport_mutex_init_once);
    pthread_mutex_lock(&s2_transport_mutex);
}

void zwave_s2_transport_unlock(void)
{
    pthread_mutex_unlock(&s2_transport_mutex);
}

bool zwave_s2_transport_is_busy(void)
{
    bool busy = false;

    zwave_s2_transport_lock();
    // Active application S2 send session only. Do not use S2_is_busy() here:
    // inclusion bootstrap also sets that, which blocks TX backoff preemption and
    // strands inclusion egress frames until their discard timer expires.
    busy = (state.s2_send_callback != NULL);
    zwave_s2_transport_unlock();
    return busy;
}

void zwave_s2_transport_set_inclusion_in_progress(bool active)
{
    on_zwave_tx_send_data_complete_t cb_save   = NULL;
    void *user_save                            = NULL;
    zwapi_tx_report_t tx_status_for_completion = {};

    zwave_s2_transport_lock();
    state.inclusion_in_progress = active;
    if (active && state.s2_send_callback != NULL) {
        cb_save                  = state.s2_send_callback;
        user_save                = state.s2_send_user;
        state.s2_send_callback   = NULL;
        state.s2_send_user       = NULL;
        tx_status_for_completion = state.s2_send_tx_status;
        state.abort_in_progress  = true;
        do {
            S2_send_frame_done_notify(s2_ctx, S2_TRANSMIT_COMPLETE_FAIL, 0);
        } while (S2_is_send_data_busy(s2_ctx));
        state.abort_in_progress = false;
    }
    if (active) {
        state.abort_generation++;
    }
    zwave_s2_transport_unlock();

    if (cb_save) {
        cb_save(TRANSMIT_COMPLETE_FAIL, &tx_status_for_completion, user_save);
    }
}

static bool s2_application_send_is_blocked(const zwave_tx_options_t *tx_options)
{
    if (tx_options->transport.is_protocol_frame) {
        return false;
    }
    if (state.s2_send_callback != NULL) {
        return true;
    }
    if (state.inclusion_in_progress) {
        return true;
    }
    if (s2_ctx != NULL && S2_is_busy(s2_ctx) != 0) {
        return true;
    }
    return false;
}

static bool s2_is_inclusion_bootstrap_egress(void)
{
    return state.inclusion_in_progress;
}

// Set by S2_get_commands_supported, consumed by the next S2_send_frame.
// The on-air frame is Message Encapsulation, so S2_send_frame cannot see command 0x0E.
static bool s2_commands_supported_report_pending;

static uint8_t s2_standalone_number_of_responses(void)
{
    if (s2_is_inclusion_bootstrap_egress()) {
        return 1;
    }
    if (s2_commands_supported_report_pending) {
        return 0;
    }
    return 1;
}

static uint8_t encapsulation_to_class(zwave_controller_encapsulation_scheme_t encap)
{
    switch (encap) {
        case ZWAVE_CONTROLLER_ENCAPSULATION_SECURITY_2_UNAUTHENTICATED:
            return 0;
        case ZWAVE_CONTROLLER_ENCAPSULATION_SECURITY_2_AUTHENTICATED:
            return 1;
        case ZWAVE_CONTROLLER_ENCAPSULATION_SECURITY_2_ACCESS:
            return 2;
        default:
            return INVALID_KEY_ID;
    }
}

static zwave_controller_encapsulation_scheme_t class_to_encapsulation(uint8_t key_class)
{
    switch (key_class) {
        case 0:
            return ZWAVE_CONTROLLER_ENCAPSULATION_SECURITY_2_UNAUTHENTICATED;
        case 1:
            return ZWAVE_CONTROLLER_ENCAPSULATION_SECURITY_2_AUTHENTICATED;
        case 2:
            return ZWAVE_CONTROLLER_ENCAPSULATION_SECURITY_2_ACCESS;
        default:
            assert(0);
            return ZWAVE_CONTROLLER_ENCAPSULATION_NONE;
    }
}

/**
 * @brief Finds out which keyset to use for S2 transmissions to a NodeID.
 *
 * @param node_id       The NodeID to transmit to
 * @returns zwave_s2_keyset_t to use with S2_send_data functions.
 */
static zwave_s2_keyset_t get_s2_keyset_from_node(zwave_node_id_t node_id)
{
    zwave_s2_keyset_t keyset       = UNKNOWN_KEYSET;
    zwave_protocol_t node_protocol = zwave_controller_storage_inclusion_protocol(node_id);
    switch (node_protocol) {
        case PROTOCOL_ZWAVE:
            keyset = ZWAVE_KEYSET;
            break;
        case PROTOCOL_ZWAVE_LONG_RANGE:
            keyset = ZWAVE_LONG_RANGE_KEYSET;
            break;
        default:
            sl_log_error(LOG_TAG, "Unknown keyset for NodeID %d. S2 transmission will fail.", node_id);
            keyset = UNKNOWN_KEYSET;
    }

    return keyset;
}

/**
 * @brief Finds out which keyset to use for S2 transmissions to a Group ID.
 *
 * @param group_id            The GroupID to transmit to
 * @returns zwave_s2_keyset_t to use with S2_send_data functions.
 */
static zwave_s2_keyset_t get_s2_keyset_from_group(zwave_multicast_group_id_t group_id)
{
    // We assume here that the group is uniform. Pick up the first NodeID from the
    // group and get its keyset.
    zwave_nodemask_t node_list = {};
    if (SL_STATUS_OK != zwave_tx_get_nodes(node_list, group_id)) {
        return UNKNOWN_KEYSET;
    }

    for (zwave_node_id_t node_id = ZW_MIN_NODE_ID; node_id <= ZW_LR_MAX_NODE_ID; node_id++) {
        if (ZW_IS_NODE_IN_MASK(node_id, node_list) == true) {
            return get_s2_keyset_from_node(node_id);
        }
    }
    // No node in the mask ?
    sl_log_warning(LOG_TAG, "Unknown keyset for GroupID %d. S2 transmission will fail.", group_id);
    return UNKNOWN_KEYSET;
}

static void send_frame_callback(uint8_t status, const zwapi_tx_report_t *tx_info, void *user)
{
    zwave_s2_transport_lock();
    if (user != NULL && user != (void *)&state.protocol_metadata && user != (void *)&app_frame_generation_tags[state.abort_generation]) {
        sl_log_warning(LOG_TAG, "Dropping stale application S2 TX callback after inclusion abort (status=%u)", status);
        zwave_s2_transport_unlock();
        return;
    }
    if (tx_info) {
        state.s2_send_tx_status = *tx_info;
    }
    uint16_t tx_time = (uint16_t)(clock_time() - state.transmit_start_time);
    if (state.current_transmission_type == SINGLECAST) {
        tx_time += NONCE_REP_TIME;
    }
    S2_send_frame_done_notify(s2_ctx, status == TRANSMIT_COMPLETE_OK ? S2_TRANSMIT_COMPLETE_OK : S2_TRANSMIT_COMPLETE_NO_ACK, tx_time);
    zwave_s2_transport_unlock();
}

/*************************** S2 external functions ****************************/

// FIXME: LibS2 should probably have a public API for this.
// S2 passes us a Class ID and we must de-cipher else we believe that LR key
// classes are higher security.
#define UNAUTHENTICATED_KEY_SLOT  0
#define AUTHENTICATED_KEY_SLOT    1
#define ACCESS_KEY_SLOT           2
#define LR_AUTHENTICATED_KEY_SLOT 3
#define LR_ACCESS_KEY_SLOT        4
static uint8_t convert_lr_to_zwave_class_id(uint8_t class_id)
{
    if (class_id == LR_ACCESS_KEY_SLOT) {
        class_id = ACCESS_KEY_SLOT;
    } else if (class_id == LR_AUTHENTICATED_KEY_SLOT) {
        class_id = AUTHENTICATED_KEY_SLOT;
    }
    // Not a LR class ID does not require any convertion.
    return class_id;
}

void S2_get_commands_supported(node_t lnode, uint8_t class_id, const uint8_t **cmdClasses, uint8_t *length)
{
    (void)lnode;
    class_id              = convert_lr_to_zwave_class_id(class_id);
    uint8_t key_mask      = 1 << class_id;
    uint8_t assigned_keys = zwave_s2_keystore_get_assigned_keys() & SECURITY_2_KEY_MASK & ~SECURITY_2_SECURITY_0_NETWORK_KEY;
    sl_log_info(LOG_TAG,
                "Received a S2 Supported Command Get on key class 0x%02X. "
                "Our granted S2 key class set is 0x%02X",
                key_mask,
                assigned_keys);

    if ((assigned_keys & key_mask) > (assigned_keys & ~key_mask)) {
        *cmdClasses = secure_nif;
        *length     = secure_nif_length;
    } else {
        *length = 0;
    }
    s2_commands_supported_report_pending = true;
}

void S2_send_done_event(struct S2 *ctxt, s2_tx_status_t status)
{
    /* The two zeros are padding to align with libs2 numeric value of S2_TRANSMIT_COMPLETE_VERIFIED */
    const uint8_t s2zw_codes[]                 = {TRANSMIT_COMPLETE_OK, TRANSMIT_COMPLETE_NO_ACK, TRANSMIT_COMPLETE_FAIL, 0, 0, TRANSMIT_COMPLETE_VERIFIED};
    on_zwave_tx_send_data_complete_t cb_save   = NULL;
    void *user_save                            = NULL;
    zwapi_tx_report_t tx_status_for_completion = {};

    zwave_s2_transport_lock();
    S2_stop_timeout(ctxt);
    cb_save                  = state.s2_send_callback;
    user_save                = state.s2_send_user;
    state.s2_send_callback   = NULL;
    state.s2_send_user       = NULL;
    tx_status_for_completion = state.s2_send_tx_status;

    // Forget about the parent frame if it triggered the transmission
    state.valid_parent_session_id = false;
    memset(&state.s2_send_tx_status, 0, sizeof(state.s2_send_tx_status));
    if (state.tx_options.transport.is_protocol_frame) {
        memset(&state.protocol_metadata, 0, sizeof(state.protocol_metadata));
        state.tx_options.transport.is_protocol_frame = false;
    }
    zwave_s2_transport_unlock();

    if (cb_save) {
        cb_save(s2zw_codes[status], &tx_status_for_completion, user_save);
    }
}

void S2_msg_received_event(struct S2 *ctxt, s2_connection_t *src, uint8_t *buf, uint16_t len)
{
    (void)ctxt;
    zwave_controller_connection_info_t info = {};
    zwave_rx_receive_options_t options      = {};

    info.encapsulation      = class_to_encapsulation(src->class_id);
    info.local.node_id      = src->l_node;
    info.local.endpoint_id  = 0;
    info.local.is_multicast = (src->rx_options & S2_RXOPTION_MULTICAST) != 0;

    info.remote.node_id     = src->r_node;
    info.remote.endpoint_id = 0;

    options.rssi         = src->zw_rx_RSSIval;
    options.status_flags = src->zw_rx_status;

    zwave_controller_on_frame_received(&info, &options, buf, len);
}

uint8_t S2_send_frame(struct S2 *ctxt, const s2_connection_t *conn, uint8_t *buf, uint16_t len)
{
    (void)ctxt;
    zwave_controller_connection_info_t info = {};
    zwave_tx_options_t options              = {};

    if (state.tx_options.transport.is_protocol_frame) {
        // TX options provided to zwave_s2_send_data can be used now at libS2 exit
        options = state.tx_options;
    }

    info.encapsulation  = ZWAVE_CONTROLLER_ENCAPSULATION_NONE;
    info.local.node_id  = conn->l_node;
    info.remote.node_id = conn->r_node;

    // If there is no parent frame, S2 falls back on these settings. Standalone
    // encrypted requests (NLS Get, etc.) still expect a report. Commands
    // Supported Report is a reply and must not arm BACKOFF_CURRENT_SESSION_ID.
    // Nonce Get is handled below.
    options.qos_priority                 = ZWAVE_TX_QOS_RECOMMENDED_TIMING_CRITICAL_PRIORITY;
    options.number_of_responses          = s2_standalone_number_of_responses();
    s2_commands_supported_report_pending = false;
    options.discard_timeout_ms           = 0;

    // If the call initiated from outside S2, the parent frame options will take precedence.
    options.transport.valid_parent_session_id = state.valid_parent_session_id;
    options.transport.parent_session_id       = state.parent_session_id;
    if (state.valid_parent_session_id == true) {
        options.number_of_responses = 0;
    }

    // Some exceptions, Nonce Get will require a response.
    if (len > COMMAND_INDEX && buf[COMMAND_INDEX] == SECURITY_2_NONCE_GET) {
        options.number_of_responses = 1;
    } else if ((len > S2_NONCE_REPORT_MOS_SOS_INDEX) && (buf[COMMAND_INDEX] == SECURITY_2_NONCE_REPORT) && (buf[S2_NONCE_REPORT_MOS_SOS_INDEX] & S2_NONCE_REPORT_MOS_SOS_MASK)) {
        // This SOS/MOS NONCE_REPORT is a nonce re-sync that must
        // reach the peer inside its 250 ms window, even while another
        // S2 session is paused in BACKOFF_CURRENT_SESSION_ID. We keep
        // number_of_responses at 0 because the peer's follow-up
        // MESSAGE_ENCAPSULATION is the reply to the paused session,
        // not to this frame.
        //
        // To skip the back-off, the TX process requires the frame to
        // be standalone (valid_parent_session_id = false) and to
        // enable the bypass (ignore_incoming_frames_back_off = true).
        // When an application send is in flight, `state` carries
        // valid_parent_session_id = true, so we override it here.
        // Without the override the frame stays blocked and gets
        // dropped when its discard_timeout_ms expires.
        options.number_of_responses                       = 0;
        options.transport.ignore_incoming_frames_back_off = true;
        options.transport.valid_parent_session_id         = false;
        options.transport.parent_session_id               = NULL;
    } else if (s2_is_inclusion_bootstrap_egress()) {
        // Inclusion bootstrap replies must not wait out a prior frame's
        // BACKOFF_CURRENT_SESSION_ID or they miss their discard window.
        options.transport.ignore_incoming_frames_back_off = true;
        options.transport.valid_parent_session_id         = false;
        options.transport.parent_session_id               = NULL;
        options.discard_timeout_ms                        = 0;
    }

    void *user = NULL;
    if (options.transport.is_protocol_frame) {
        if (state.s2_send_callback != NULL) {
            app_frame_generation_tags[state.abort_generation] = state.protocol_metadata;
            user                                              = (void *)&app_frame_generation_tags[state.abort_generation];
        } else {
            user = (void *)&state.protocol_metadata;
        }
    } else if (state.abort_in_progress || (state.s2_send_callback != NULL && !state.inclusion_in_progress)) {
        user = (void *)&app_frame_generation_tags[state.abort_generation];
    }
    state.transmit_start_time = clock_time();
    return SL_STATUS_OK == zwave_tx_send_data(&info, len, buf, &options, send_frame_callback, user, 0);
}

uint8_t S2_send_frame_no_cb(struct S2 *ctxt, const s2_connection_t *conn, uint8_t *buf, uint16_t len)
{
    (void)ctxt;
    zwave_controller_connection_info_t info = {};
    zwave_tx_options_t options              = {};

    info.encapsulation  = ZWAVE_CONTROLLER_ENCAPSULATION_NONE;
    info.local.node_id  = conn->l_node;
    info.remote.node_id = conn->r_node;
    // Same reply rule as S2_send_frame. Nonce Get overrides this below.
    options.number_of_responses          = s2_standalone_number_of_responses();
    s2_commands_supported_report_pending = false;
    options.discard_timeout_ms           = NONCE_REP_TIME;
    // Nonce report have to be delivered really quick. We up their OoS to be 10 levels
    // above an S2 bootstrapping. They take precedence over anything else.
    options.qos_priority = ZWAVE_TX_QOS_RECOMMENDED_TIMING_CRITICAL_PRIORITY + (10 * ZWAVE_TX_RECOMMENDED_QOS_GAP);

    options.transport.valid_parent_session_id = state.valid_parent_session_id;
    options.transport.parent_session_id       = state.parent_session_id;
    if (state.valid_parent_session_id == true) {
        options.number_of_responses = 0;
    }

    // Some exceptions, Nonce Get will require a response.
    if (len > COMMAND_INDEX && buf[COMMAND_INDEX] == SECURITY_2_NONCE_GET) {
        options.number_of_responses = 1;
    } else if ((len > S2_NONCE_REPORT_MOS_SOS_INDEX) && (buf[COMMAND_INDEX] == SECURITY_2_NONCE_REPORT) && (buf[S2_NONCE_REPORT_MOS_SOS_INDEX] & S2_NONCE_REPORT_MOS_SOS_MASK)) {
        // This SOS/MOS NONCE_REPORT is a nonce re-sync that must
        // reach the peer inside its 250 ms window, even while another
        // S2 session is paused in BACKOFF_CURRENT_SESSION_ID. We keep
        // number_of_responses at 0 because the peer's follow-up
        // MESSAGE_ENCAPSULATION is the reply to the paused session,
        // not to this frame.
        //
        // To skip the back-off, the TX process requires the frame to
        // be standalone (valid_parent_session_id = false) and to
        // enable the bypass (ignore_incoming_frames_back_off = true).
        // When an application send is in flight, `state` carries
        // valid_parent_session_id = true, so we override it here.
        // Without the override the frame stays blocked and gets
        // dropped when its discard_timeout_ms expires.
        options.number_of_responses                       = 0;
        options.transport.ignore_incoming_frames_back_off = true;
        options.transport.valid_parent_session_id         = false;
        options.transport.parent_session_id               = NULL;
    } else if (s2_is_inclusion_bootstrap_egress()) {
        options.transport.ignore_incoming_frames_back_off = true;
        options.transport.valid_parent_session_id         = false;
        options.transport.parent_session_id               = NULL;
        options.discard_timeout_ms                        = 0;
    }

    return SL_STATUS_OK == zwave_tx_send_data(&info, len, buf, &options, NULL, 0, 0);
}

uint8_t S2_send_frame_multi(struct S2 *ctxt, s2_connection_t *conn, uint8_t *buf, uint16_t len)
{
    (void)ctxt;
    zwave_controller_connection_info_t info = {};
    zwave_tx_options_t options              = {};

    info.encapsulation       = ZWAVE_CONTROLLER_ENCAPSULATION_NONE;
    info.local.node_id       = conn->l_node;
    info.remote.node_id      = conn->r_node;
    info.remote.is_multicast = true;

    // Set the Z-Wave TX Options
    options.transport.group_id                = (zwave_multicast_group_id_t)conn->r_node;
    options.transport.valid_parent_session_id = state.valid_parent_session_id;
    options.transport.parent_session_id       = state.parent_session_id;

    void *user = NULL;
    if (state.s2_send_callback != NULL && !state.inclusion_in_progress) {
        user = (void *)&app_frame_generation_tags[state.abort_generation];
    }
    state.transmit_start_time = clock_time();
    return SL_STATUS_OK == zwave_tx_send_data(&info, len, buf, &options, send_frame_callback, user, 0);
}

void S2_notify_nls_state_report(node_t srcNode, uint8_t class_id, bool nls_capability, bool nls_state)
{
    (void)class_id;

    sl_log_debug(LOG_TAG, "NLS state report received for node %d, capability : %d, state: %d", srcNode, nls_capability, nls_state);

    if (zwave_store_nls_support((zwave_node_id_t)srcNode, nls_capability, REPORTED_ATTRIBUTE) || zwave_store_nls_state((zwave_node_id_t)srcNode, nls_state, REPORTED_ATTRIBUTE)) {
        sl_log_error(LOG_TAG, "Error setting NLS attributes");
        return;
    }

    if (nls_capability && nls_state) {
        if (SL_STATUS_OK != zwapi_enable_node_nls(srcNode)) {
            sl_log_error(LOG_TAG, "Error saving NLS support and state in the controller NVM");
        }
    }
}

void S2_save_nls_state(void)
{
    zwave_node_id_t node_id = zwave_network_management_get_node_id();

    sl_status_t status = zwave_store_nls_state(node_id, s2_ctx->nls_state, REPORTED_ATTRIBUTE);
    if (status != SL_STATUS_OK) {
        sl_log_error(LOG_TAG, "Unable to save NLS state in attribute store for Node ID: %d\n", node_id);
        return;
    }

    if (s2_ctx->nls_state) {
        status = zwapi_enable_node_nls(node_id);
        if (SL_STATUS_OK != status) {
            sl_log_error(LOG_TAG, "Error saving NLS state in the controller NVM for Node ID: %d", node_id);
            return;
        }
    }

    sl_log_debug(LOG_TAG, "NLS state saved in the controller NVM for Node ID: %d\n", node_id);
}

sl_status_t compute_next_nls_enabled_node(void)
{
    for (uint16_t i = (node_nls_context.next_sent_node_id + 1); i <= (node_nls_context.node_list_length * NLS_ENABLED_NODES_PER_BYTE); i++) {
        uint8_t nls_enabled = ZW_IS_NODE_IN_MASK(i, node_nls_context.node_list);
        if (nls_enabled) {
            node_nls_context.next_sent_node_id = i;
            return SL_STATUS_OK;
        }
    }

    return SL_STATUS_NOT_FOUND;
}

static uint16_t compute_nls_enabled_node_cnt(void)
{
    for (uint16_t i = 1; i <= (node_nls_context.node_list_length * NLS_ENABLED_NODES_PER_BYTE); i++) {
        uint8_t nls_enabled = ZW_IS_NODE_IN_MASK(i, node_nls_context.node_list);
        if (nls_enabled) {
            node_nls_context.nls_enabled_node_cnt++;
        }
    }

    return node_nls_context.nls_enabled_node_cnt;
}

/*
This command is received by the trust center (SIS). We can retrieve the list from the controller when the
joining node requests it for the first node (request flag is set to 0) and then send the cached
information for the remaining nodes.

This function is not supposed to send a frame. It just fills the necessary fields of the report frame of the
command in question and let libS2 send it.

If there is no NLS enabled nodes or last NLS enabled node is sent, `nls_state` is not set to true so libS2
should not send the report frame.
*/
int8_t S2_get_nls_node_list(node_t srcNode, bool request, bool *is_last_node, uint16_t *node_id, uint8_t *granted_keys, bool *nls_state)
{
    sl_status_t status = SL_STATUS_OK;
    *is_last_node      = false;
    *node_id           = 0;
    *granted_keys      = 0;
    *nls_state         = false;

    sl_log_debug(LOG_TAG, "NLS Node List Get received from node %d, request: %d", srcNode, request);

    if (request == false) {
        memset(&node_nls_context, 0, sizeof(s2_node_nls_context_t));
        status = zwapi_get_nls_nodes(&node_nls_context.node_list_length, node_nls_context.node_list);
        if (status != SL_STATUS_OK) {
            sl_log_error(LOG_TAG, "Error getting NLS nodes, %d", status);
            return -1;
        }
        compute_nls_enabled_node_cnt();
    }

    if (node_nls_context.nls_enabled_node_cnt == 0) {
        sl_log_warning(LOG_TAG, "No NLS enabled nodes found in the controller NVM");
        return -1;
    }

    if (node_nls_context.nls_enabled_node_sent_cnt == node_nls_context.nls_enabled_node_cnt) {
        sl_log_warning(LOG_TAG, "All NLS enabled nodes are already sent");
        return -1;
    }

    if (node_nls_context.nls_enabled_node_sent_cnt == node_nls_context.nls_enabled_node_cnt - 1) {
        *is_last_node = true;
    }

    status = compute_next_nls_enabled_node();
    if (status != SL_STATUS_OK) {
        sl_log_debug(LOG_TAG, "No NLS enabled nodes found in the controller NVM");
        return -1;
    }

    zwave_keyset_t keyset = {0};
    status                = zwave_get_node_granted_keys(node_nls_context.next_sent_node_id, &keyset);
    if (status != SL_STATUS_OK) {
        sl_log_error(LOG_TAG, "Error getting granted keys of the node %d", node_nls_context.next_sent_node_id);
        return -1;
    }
    *granted_keys = (uint8_t)keyset;

    node_nls_context.nls_enabled_node_sent_cnt++;

    *node_id   = node_nls_context.next_sent_node_id;
    *nls_state = true;

    return 0;
}

/*
This command is received by the joining node (secondary controller).
*/
int8_t S2_notify_nls_node_list_report(node_t srcNode, uint16_t id_of_node, uint8_t keys_node_bitmask, bool nls_state)
{
    sl_status_t status = SL_STATUS_OK;

    sl_log_debug(LOG_TAG, "NLS Node List Report received from the node %d, NLS state: %d", srcNode, nls_state);

    if (nls_state) {
        status = zwapi_enable_node_nls(id_of_node);
        if (SL_STATUS_OK != status) {
            sl_log_error(LOG_TAG, "Error saving NLS state of the node %d in the controller NVM", id_of_node);
            return -1;
        }

        if (zwave_store_nls_support((zwave_node_id_t)id_of_node, true, REPORTED_ATTRIBUTE) || zwave_store_nls_state((zwave_node_id_t)id_of_node, true, REPORTED_ATTRIBUTE)) {
            sl_log_error(LOG_TAG, "Error setting NLS attributes of the node %d", id_of_node);
            return -1;
        }

        status = zwave_set_node_granted_keys((zwave_node_id_t)id_of_node, &keys_node_bitmask);
        if (SL_STATUS_OK != status) {
            sl_log_error(LOG_TAG, "Error setting granted keys of the node %d", id_of_node);
            return -1;
        }

        sl_log_debug(LOG_TAG, "Saved NLS state of the node %d", id_of_node);
        return 0;
    }

    // Consider the case as error where NLS state is sent as 0. The protocol
    // should send only NLS enabled nodes.
    return -1;
}

/************************* Our interface functions ****************************/

sl_status_t zwave_s2_send_data(const zwave_controller_connection_info_t *connection, uint16_t data_length, const uint8_t *cmd_data, const zwave_tx_options_t *tx_options, const on_zwave_tx_send_data_complete_t on_send_complete, void *user, zwave_tx_session_id_t parent_session_id)
{
    on_zwave_tx_send_data_complete_t cb_save;
    void *user_save;
    s2_connection_t s2_connection = {};
    sl_status_t result            = SL_STATUS_OK;

    s2_connection.l_node = connection->local.node_id;
    if (connection->remote.is_multicast == false && !tx_options->skip_s2_verify_delivery) {
        s2_connection.tx_options = S2_TXOPTION_VERIFY_DELIVERY;
    }
    s2_connection.class_id = encapsulation_to_class(connection->encapsulation);
    if (s2_connection.class_id == INVALID_KEY_ID) {
        return SL_STATUS_NOT_SUPPORTED;
    }

    // Can we handle the frame size?
    if (data_length > ZWAVE_MAX_FRAME_SIZE) {
        sl_log_error(LOG_TAG, "Too large frame requested for transmitting. Discarding\n");
        return SL_STATUS_WOULD_OVERFLOW;
    }

    zwave_s2_transport_lock();

    if (s2_application_send_is_blocked(tx_options)) {
        sl_log_debug(LOG_TAG, "zwave_s2_send_data: application send blocked (S2 busy or session active); returning BUSY");
        zwave_s2_transport_unlock();
        return SL_STATUS_BUSY;
    }

    cb_save   = state.s2_send_callback;
    user_save = state.s2_send_user;

    // Call for sending data comes from outside S2, so we use the parent frame functionality
    state.parent_session_id       = parent_session_id;
    state.valid_parent_session_id = true;

    // save the frame data
    state.last_frame_data_length = data_length;
    memcpy(state.last_frame_data, cmd_data, state.last_frame_data_length);

    state.s2_send_callback = on_send_complete;
    state.s2_send_user     = user;

    // Protocol metadata can be used now libS2 exit
    if (tx_options->transport.is_protocol_frame == true) {
        protocol_metadata_t *protocol_metadata = (protocol_metadata_t *)user;
        state.protocol_metadata.session_id     = protocol_metadata->session_id;
        state.protocol_metadata.data_length    = protocol_metadata->data_length;
        memcpy(state.protocol_metadata.data, protocol_metadata->data, state.protocol_metadata.data_length);

        s2_connection.tx_options |= S2_TXOPTION_VERIFY_DELIVERY;

        // TX options metadata can be used now libS2 exit
        state.tx_options = *tx_options;
    }

    if (connection->remote.is_multicast == false) {
        // Singlecast message.
        state.current_transmission_type = SINGLECAST;
        s2_connection.r_node            = connection->remote.node_id;
        s2_connection.zw_tx_options     = 0;  // Z-Wave TX Queue takes the decision here

        zwave_s2_keyset_t keyset = get_s2_keyset_from_node(connection->remote.node_id);
        if (keyset == UNKNOWN_KEYSET) {
            // No usable keyset for this NodeID. Returning BUSY would make
            // zwave_tx_process defer the frame waiting for a transport
            // completion callback that will never fire (libS2 never starts a
            // transmission for an UNKNOWN_KEYSET). Fail fast instead so the
            // resolver can fail the rule immediately.
            state.s2_send_callback = cb_save;
            state.s2_send_user     = user_save;
            result                 = SL_STATUS_FAIL;
            goto done;
        }

        // Is it a Singlecast follow-up ?
        if (tx_options->transport.group_id != ZWAVE_TX_INVALID_GROUP) {
            s2_connection.tx_options |= S2_TXOPTION_SINGLECAST_FOLLOWUP;
            s2_connection.mgrp_group_id = tx_options->transport.group_id;
            if (tx_options->transport.is_first_follow_up == true) {
                s2_connection.tx_options |= S2_TXOPTION_FIRST_SINGLECAST_FOLLOWUP;
            }

            // Always ask for verify delivery on those follow-up frames.
            s2_connection.tx_options |= S2_TXOPTION_VERIFY_DELIVERY;

            if (S2_send_data_singlecast_follow_up_with_keyset(s2_ctx, &s2_connection, keyset, state.last_frame_data, state.last_frame_data_length)) {
                result = SL_STATUS_OK;
                goto done;
            } else {
                state.s2_send_callback = cb_save;
                state.s2_send_user     = user_save;
                result                 = SL_STATUS_BUSY;
                goto done;
            }
        }

        // Else it is a regular singlecast frame
        if (S2_send_data_singlecast_with_keyset(s2_ctx, &s2_connection, keyset, state.last_frame_data, state.last_frame_data_length)) {
            result = SL_STATUS_OK;
            goto done;
        } else {
            state.s2_send_callback = cb_save;
            state.s2_send_user     = user_save;
            result                 = SL_STATUS_BUSY;
            goto done;
        }
    } else {
        // Multicast message.
        s2_connection.r_node            = connection->remote.multicast_group;
        state.current_transmission_type = MULTICAST;

        zwave_s2_keyset_t keyset = get_s2_keyset_from_group(connection->remote.multicast_group);
        if (keyset == UNKNOWN_KEYSET) {
            state.s2_send_callback = cb_save;
            state.s2_send_user     = user_save;
            result                 = SL_STATUS_FAIL;
            goto done;
        }

        if (S2_send_data_multicast_with_keyset(s2_ctx, &s2_connection, keyset, state.last_frame_data, state.last_frame_data_length)) {
            result = SL_STATUS_OK;
            goto done;
        } else {
            state.s2_send_callback = cb_save;
            state.s2_send_user     = user_save;
            result                 = SL_STATUS_BUSY;
            goto done;
        }
    }

done:
    zwave_s2_transport_unlock();
    return result;
}

sl_status_t zwave_s2_on_frame_received(const zwave_controller_connection_info_t *connection_info, const zwave_rx_receive_options_t *rx_options, const uint8_t *frame_data, uint16_t frame_length)
{
    uint8_t frame_buffer[ZWAVE_MAX_FRAME_SIZE];
    s2_connection_t s2_connection = {};

    // Only process frames that has not yet been de-encapsulated here
    if (connection_info->encapsulation != ZWAVE_CONTROLLER_ENCAPSULATION_NONE) {
        return SL_STATUS_NOT_FOUND;
    }

    if (frame_data[0] != COMMAND_CLASS_SECURITY_2) {
        return SL_STATUS_NOT_FOUND;
    }

    s2_connection.r_node        = connection_info->remote.node_id;
    s2_connection.l_node        = connection_info->local.node_id;
    s2_connection.zw_rx_status  = rx_options->status_flags;
    s2_connection.zw_rx_RSSIval = rx_options->rssi;
    s2_connection.rx_options    = rx_options->status_flags & (RECEIVE_STATUS_TYPE_BROAD | RECEIVE_STATUS_TYPE_MULTI) ? S2_RXOPTION_MULTICAST : 0;

    if (frame_length > sizeof(frame_buffer)) {
        sl_log_warning(LOG_TAG, "S2 frame length %u exceeds the %zu-byte buffer; dropping\n", frame_length, sizeof(frame_buffer));
        return SL_STATUS_WOULD_OVERFLOW;
    }
    // As libs2 is doing inplace decryption of the frame to save memory, we need
    // to make a copy of the frame here.
    memcpy(frame_buffer, frame_data, frame_length);

    zwave_s2_transport_lock();
    // Note that the S2_msg_received_event may be called directly by
    // S2_application_command_handler
    S2_application_command_handler(s2_ctx, &s2_connection, frame_buffer, frame_length);
    zwave_s2_transport_unlock();
    return SL_STATUS_OK;
}

sl_status_t zwave_s2_set_secure_nif(const uint8_t *nif, uint8_t nif_length)
{
    if (nif_length > sizeof(secure_nif)) {
        return SL_STATUS_WOULD_OVERFLOW;
    }

    memcpy(secure_nif, nif, nif_length);
    secure_nif_length = nif_length;
    return SL_STATUS_OK;
}

void zwave_s2_transport_init()
{
    zwave_s2_transport_lock();
    state.s2_send_callback        = NULL;
    state.parent_session_id       = NULL;
    state.valid_parent_session_id = false;
    memset(state.last_frame_data, 0, sizeof(state.last_frame_data));
    state.last_frame_data_length         = 0;
    state.current_transmission_type      = SINGLECAST;
    state.inclusion_in_progress          = false;
    s2_commands_supported_report_pending = false;
    zwave_s2_transport_unlock();
}

void S2_resynchronization_event(node_t remote_node, sos_event_reason_t reason, uint8_t seqno, node_t local_node)
{
    (void)remote_node;
    (void)reason;
    (void)seqno;
    (void)local_node;
    // It is optional to react to this event, so we choose to do nothing.
    // See the Z/IP Gateway 7.14.2 Software Release Notes
    // (and hopefully soon the libs2 doxygen)
    // for suggestions on what could be done here.
}

void zwave_s2_on_on_multicast_group_deleted(zwave_multicast_group_id_t group_id)
{
    sl_log_debug(LOG_TAG, "Deleting MPAN Group ID %d", group_id);
    zwave_s2_transport_lock();
    S2_free_mpan(s2_ctx, 0, group_id);
    zwave_s2_transport_unlock();
}

sl_status_t zwave_s2_abort_send_data(zwave_tx_session_id_t session_id)
{
    sl_status_t status                                     = SL_STATUS_NOT_FOUND;
    on_zwave_tx_send_data_complete_t cb_save               = NULL;
    void *user_save                                        = NULL;
    zwapi_tx_report_t tx_status_for_completion             = {};
    clock_time_t transmit_start_time                       = 0;
    zwave_s2_current_transmission_type_t transmission_type = SINGLECAST;

    zwave_s2_transport_lock();
    if (state.parent_session_id == session_id) {
        sl_log_debug(LOG_TAG, "Aborting S2 send session for frame id=%p", session_id);
        state.parent_session_id       = NULL;
        state.valid_parent_session_id = false;
        cb_save                       = state.s2_send_callback;
        user_save                     = state.s2_send_user;
        state.s2_send_callback        = NULL;
        state.s2_send_user            = NULL;
        tx_status_for_completion      = state.s2_send_tx_status;
        transmit_start_time           = state.transmit_start_time;
        transmission_type             = state.current_transmission_type;
        status                        = SL_STATUS_OK;

        uint16_t tx_time = (uint16_t)(clock_time() - transmit_start_time);
        if (transmission_type == SINGLECAST) {
            tx_time += NONCE_REP_TIME;
        }
        S2_send_frame_done_notify(s2_ctx, S2_TRANSMIT_COMPLETE_NO_ACK, tx_time);
    }
    zwave_s2_transport_unlock();

    if (cb_save) {
        cb_save(TRANSMIT_COMPLETE_FAIL, &tx_status_for_completion, user_save);
    }
    return status;
}
