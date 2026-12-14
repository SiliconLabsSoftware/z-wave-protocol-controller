/******************************************************************************
 * # License
 * <b>Copyright 2026 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and is governed by the
 * sections of the MSLA applicable to Source Code.
 *
 *****************************************************************************/

#include "S2.h"
#include "clock_platform.h"
#include "log.h"
#include "zwapi_protocol_controller.h"
#include "zwave_controller_internal.h"
#include "zwave_controller_storage.h"
#include "zwave_network_management.h"
#include "zwave_s2_keystore.h"
#include "zwave_tx.h"
#include "zwave_tx_groups.h"
#include "zwave_utils.h"

static zwave_tx_options_t captured_tx_options;

void test_s2_transport_reset_tx_capture(void)
{
    captured_tx_options = (zwave_tx_options_t) {};
}

uint8_t test_s2_transport_captured_number_of_responses(void)
{
    return captured_tx_options.number_of_responses;
}

sl_status_t zwave_tx_send_data(const zwave_controller_connection_info_t *connection, uint16_t data_length, const uint8_t *data, const zwave_tx_options_t *tx_options, const on_zwave_tx_send_data_complete_t on_send_complete, void *user, zwave_tx_session_id_t *session)
{
    (void)connection;
    (void)data_length;
    (void)data;
    (void)on_send_complete;
    (void)user;
    (void)session;
    if (tx_options != NULL) {
        captured_tx_options = *tx_options;
    }
    return SL_STATUS_OK;
}

clock_time_t clock_time(void)
{
    return 0;
}

void sl_log(const char *const tag, sl_log_level_t level, const char *fmtstr, ...)
{
    (void)tag;
    (void)level;
    (void)fmtstr;
}

void S2_application_command_handler(struct S2 *p_context, s2_connection_t *src, uint8_t *buf, uint16_t len)
{
    (void)p_context;
    (void)src;
    (void)buf;
    (void)len;
}

void S2_free_mpan(struct S2 *p_context, node_t owner_id, uint8_t group_id)
{
    (void)p_context;
    (void)owner_id;
    (void)group_id;
}

uint8_t S2_is_busy(struct S2 *p_context)
{
    (void)p_context;
    return 0;
}

uint8_t S2_is_send_data_busy(struct S2 *p_context)
{
    (void)p_context;
    return 0;
}

uint8_t S2_send_data_singlecast_with_keyset(struct S2 *ctxt, s2_connection_t *connection, zwave_s2_keyset_t keyset, const uint8_t *payload, uint16_t payload_length)
{
    (void)ctxt;
    (void)connection;
    (void)keyset;
    (void)payload;
    (void)payload_length;
    return 0;
}

uint8_t S2_send_data_multicast_with_keyset(struct S2 *ctxt, s2_connection_t *connection, zwave_s2_keyset_t keyset, const uint8_t *payload, uint16_t payload_length)
{
    (void)ctxt;
    (void)connection;
    (void)keyset;
    (void)payload;
    (void)payload_length;
    return 0;
}

uint8_t S2_send_data_singlecast_follow_up_with_keyset(struct S2 *ctxt, s2_connection_t *connection, zwave_s2_keyset_t keyset, const uint8_t *payload, uint16_t payload_length)
{
    (void)ctxt;
    (void)connection;
    (void)keyset;
    (void)payload;
    (void)payload_length;
    return 0;
}

void S2_send_frame_done_notify(struct S2 *p_context, s2_tx_status_t status, uint16_t tx_time)
{
    (void)p_context;
    (void)status;
    (void)tx_time;
}

void S2_stop_timeout(struct S2 *ctxt)
{
    (void)ctxt;
}

sl_status_t zwapi_enable_node_nls(const zwave_node_id_t node_id)
{
    (void)node_id;
    return SL_STATUS_OK;
}

sl_status_t zwapi_get_nls_nodes(uint16_t *list_length, zwave_nodemask_t node_list)
{
    (void)list_length;
    (void)node_list;
    return SL_STATUS_OK;
}

void zwave_controller_on_frame_received(const zwave_controller_connection_info_t *connection_info, const zwave_rx_receive_options_t *rx_options, const uint8_t *frame_data, uint16_t frame_length)
{
    (void)connection_info;
    (void)rx_options;
    (void)frame_data;
    (void)frame_length;
}

zwave_protocol_t zwave_controller_storage_inclusion_protocol(zwave_node_id_t node_id)
{
    (void)node_id;
    return PROTOCOL_ZWAVE;
}

sl_status_t zwave_get_node_granted_keys(zwave_node_id_t node_id, zwave_keyset_t *keys)
{
    (void)node_id;
    (void)keys;
    return SL_STATUS_OK;
}

zwave_node_id_t zwave_network_management_get_node_id(void)
{
    return 1;
}

uint8_t zwave_s2_keystore_get_assigned_keys(void)
{
    return 0;
}

sl_status_t zwave_set_node_granted_keys(zwave_node_id_t node_id, zwave_keyset_t *keyset)
{
    (void)node_id;
    (void)keyset;
    return SL_STATUS_OK;
}

sl_status_t zwave_store_nls_state(zwave_node_id_t node_id, bool is_nls_enabled, attribute_store_node_value_state_t value_state)
{
    (void)node_id;
    (void)is_nls_enabled;
    (void)value_state;
    return SL_STATUS_OK;
}

sl_status_t zwave_store_nls_support(zwave_node_id_t node_id, bool is_nls_supported, attribute_store_node_value_state_t value_state)
{
    (void)node_id;
    (void)is_nls_supported;
    (void)value_state;
    return SL_STATUS_OK;
}

sl_status_t zwave_tx_get_nodes(zwave_nodemask_t nodes, zwave_multicast_group_id_t group_id)
{
    (void)nodes;
    (void)group_id;
    return SL_STATUS_OK;
}
