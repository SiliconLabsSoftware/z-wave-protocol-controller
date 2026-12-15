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

#include "nm_state_machine.h"
#include "zwave_network_management.h"
#include "zwave_network_management_callbacks.h"
#include "zwave_network_management_helpers.h"
#include "zwave_network_management_return_route_queue.h"
#include "zwave_controller_internal.h"
#include "zwave_controller_storage.h"
#include "zwave_controller_utils.h"
#include "zwave_s0_network.h"
#include "zwave_s2_keystore.h"
#include "zwave_s2_network.h"
#include "zwave_tx.h"
#include "zwapi_protocol_basis.h"
#include "zwapi_protocol_controller.h"
#include "zwapi_protocol_mem.h"
#include "mqtt_handler.h"
#include "smartstart.hpp"
#include "log.h"

#include <string.h>

#include <stdarg.h>

void sl_log(const char *const tag, sl_log_level_t level, const char *fmtstr, ...)
{
    (void)tag;
    (void)level;
    (void)fmtstr;
    va_list args;
    va_start(args, fmtstr);
    va_end(args);
}

void zwave_network_management_post_event(nm_event_t ev, void *data)
{
    (void)ev;
    (void)data;
}

int nm_test_node_added_count;
sl_status_t nm_test_node_added_status;
zwave_kex_fail_type_t nm_test_node_added_kex;
int nm_test_node_deleted_count;
zwave_node_id_t nm_test_deleted_node_id;
bool nm_test_reset_ongoing;

void zwave_network_management_publish_remove_failed_report(zwave_node_id_t node_id, const char *status)
{
    (void)node_id;
    (void)status;
}

sl_status_t zwave_network_management_return_route_assign_next(void)
{
    return SL_STATUS_OK;
}

void zwave_network_management_return_route_clear_queue(void) {}

void on_assign_return_route_complete(uint8_t status)
{
    (void)status;
}

void on_learn_mode_callback(LEARN_INFO *learn_mode_info)
{
    (void)learn_mode_info;
}

void on_set_default_complete(void) {}

void on_request_node_neighbor_update_completed(uint8_t status)
{
    (void)status;
}

void on_set_suc_node_id_completed(uint8_t set_suc_status)
{
    (void)set_suc_status;
}

bool zwave_controller_is_reset_ongoing(void)
{
    return nm_test_reset_ongoing;
}

sl_status_t zwave_network_management_return_route_add_to_queue(const assign_return_route_t *request)
{
    (void)request;
    return SL_STATUS_OK;
}

bool we_have_return_routes_to_assign(zwave_node_id_t node_id)
{
    (void)node_id;
    return false;
}

sl_status_t zwapi_memory_get_ids(zwave_home_id_t *home_id, zwave_node_id_t *node_id)
{
    (void)home_id;
    (void)node_id;
    return SL_STATUS_FAIL;
}

sl_status_t zwapi_get_full_node_list(zwave_nodemask_t node_list)
{
    (void)node_list;
    return SL_STATUS_FAIL;
}

uint8_t zwapi_get_controller_capabilities(void)
{
    return 0;
}

sl_status_t zwapi_set_suc_node_id(zwave_node_id_t nodeID, uint8_t SUCState, uint8_t bTxOption, uint8_t bCapabilities, void (*completedFunc)(uint8_t txStatus))
{
    (void)nodeID;
    (void)SUCState;
    (void)bTxOption;
    (void)bCapabilities;
    (void)completedFunc;
    return SL_STATUS_OK;
}

bool find_dsk_obfuscated_bytes_from_smart_start_list(zwave_dsk_t dsk, uint8_t obfuscated_bytes)
{
    (void)dsk;
    (void)obfuscated_bytes;
    return false;
}

void mqtt_handler_reset_subscriptions(zwave_home_id_t new_home_id)
{
    (void)new_home_id;
}

sl_status_t zwapi_add_smartstart_node_to_network(uint8_t bMode, const uint8_t *dsk, void (*completedFunc)(LEARN_INFO *))
{
    (void)bMode;
    (void)dsk;
    (void)completedFunc;
    return SL_STATUS_OK;
}

sl_status_t zwapi_get_protocol_info(zwave_node_id_t bNodeID, zwapi_node_info_header_t *node_info_header)
{
    (void)bNodeID;
    (void)node_info_header;
    return SL_STATUS_OK;
}

uint8_t zwapi_remove_failed_node(zwave_node_id_t NodeID, void (*completedFunc)(uint8_t))
{
    (void)NodeID;
    (void)completedFunc;
    return 0;
}

sl_status_t zwapi_request_neighbor_update(zwave_node_id_t bNodeID, void (*completedFunc)(uint8_t))
{
    (void)bNodeID;
    (void)completedFunc;
    return SL_STATUS_OK;
}

sl_status_t zwapi_set_default(void (*completedFunc)(void))
{
    (void)completedFunc;
    return SL_STATUS_OK;
}

sl_status_t zwapi_set_learn_mode(uint8_t mode, void (*completedFunc)(LEARN_INFO *))
{
    (void)mode;
    (void)completedFunc;
    return SL_STATUS_OK;
}

sl_status_t zwapi_soft_reset(void)
{
    return SL_STATUS_OK;
}

void zwave_command_class_list_unpack(zwave_node_info_t *node_info, const uint8_t *nif, uint8_t nif_length)
{
    (void)node_info;
    (void)nif;
    (void)nif_length;
}

void zwave_sl_log_dsk(const char *tag, const zwave_dsk_t dsk)
{
    (void)tag;
    (void)dsk;
}

void zwave_controller_on_state_updated(zwave_network_management_state_t state)
{
    (void)state;
}

int nm_test_error_count;
zwave_network_management_error_t nm_test_last_error;

void zwave_controller_on_error(zwave_network_management_error_t error)
{
    nm_test_error_count++;
    nm_test_last_error = error;
}

void zwave_controller_on_node_id_assigned(zwave_node_id_t node_id, zwave_protocol_t inclusion_protocol)
{
    (void)node_id;
    (void)inclusion_protocol;
}

void zwave_controller_on_node_deleted(zwave_node_id_t node_id)
{
    nm_test_node_deleted_count++;
    nm_test_deleted_node_id = node_id;
}

void zwave_controller_on_node_added(sl_status_t status, const zwave_node_info_t *nif, zwave_node_id_t node_id, zwave_dsk_t dsk, zwave_keyset_t granted_keys, zwave_kex_fail_type_t kex_fail_type, zwave_protocol_t inclusion_protocol)
{
    (void)nif;
    (void)node_id;
    (void)dsk;
    (void)granted_keys;
    (void)inclusion_protocol;
    nm_test_node_added_count++;
    nm_test_node_added_status = status;
    nm_test_node_added_kex    = kex_fail_type;
}

void zwave_controller_on_network_address_update(zwave_home_id_t home_id, zwave_node_id_t node_id)
{
    (void)home_id;
    (void)node_id;
}

void zwave_controller_on_new_network_entered(zwave_home_id_t home_id, zwave_node_id_t node_id, zwave_keyset_t granted_keys, zwave_kex_fail_type_t kex_fail_type)
{
    (void)home_id;
    (void)node_id;
    (void)granted_keys;
    (void)kex_fail_type;
}

void zwave_controller_on_keys_report(bool csa, zwave_keyset_t keys)
{
    (void)csa;
    (void)keys;
}

void zwave_controller_on_dsk_report(uint8_t input_length, zwave_dsk_t dsk, zwave_keyset_t keys)
{
    (void)input_length;
    (void)dsk;
    (void)keys;
}

void zwave_controller_on_reset_step_complete(int32_t priority)
{
    (void)priority;
}

sl_status_t zwave_controller_storage_as_set_node_s2_capable(zwave_node_id_t node_id)
{
    (void)node_id;
    return SL_STATUS_OK;
}

void zwave_s2_set_network_callbacks(const zwave_s2_network_callbacks_t *cb)
{
    (void)cb;
}

void zwave_s2_network_init(void) {}

void zwave_s2_start_add_node(zwave_node_id_t node_id)
{
    (void)node_id;
}

void zwave_s2_start_learn_mode(zwave_node_id_t node_id)
{
    (void)node_id;
}

void zwave_s2_neighbor_discovery_complete(void) {}

void zwave_s2_set_node_add_active(bool active)
{
    (void)active;
}

void zwave_s2_key_grant(bool accept, uint8_t keys, bool csa)
{
    (void)accept;
    (void)keys;
    (void)csa;
}

void zwave_s2_dsk_accept(bool accept, uint8_t *dsk, uint8_t len)
{
    (void)accept;
    (void)dsk;
    (void)len;
}

void zwave_s2_abort_join(void) {}

void zwave_s2_keystore_get_dsk(zwave_s2_keystore_ecdh_key_mode_t mode, zwave_dsk_t dsk)
{
    (void)mode;
    (void)dsk;
}

uint8_t zwave_s2_keystore_get_assigned_keys(void)
{
    return 0;
}

void zwave_s2_keystore_reset_assigned_keys(void) {}

void zwave_s2_create_new_network_keys(void) {}

void zwave_s0_set_network_callbacks(const s0_on_bootstrapping_complete_cb cb)
{
    (void)cb;
}

void zwave_s0_start_bootstrapping(zwave_node_id_t node_id, uint8_t is_controller)
{
    (void)node_id;
    (void)is_controller;
}

void zwave_s0_stop_bootstrapping(void) {}

void zwave_s0_start_learn_mode(zwave_node_id_t our_nodeid)
{
    (void)our_nodeid;
}

sl_status_t zwave_tx_send_data(const zwave_controller_connection_info_t *connection, uint16_t data_length, const uint8_t *data, const zwave_tx_options_t *tx_options, const on_zwave_tx_send_data_complete_t on_send_complete, void *user, zwave_tx_session_id_t *session)
{
    (void)connection;
    (void)data_length;
    (void)data;
    (void)tx_options;
    (void)on_send_complete;
    (void)user;
    (void)session;
    return SL_STATUS_OK;
}
