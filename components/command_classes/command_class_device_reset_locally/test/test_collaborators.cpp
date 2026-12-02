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
 ******************************************************************************/
#include "test_collaborators.hpp"

#include "zwave_network_management_remove_failed_report.h"
#include "zwave_tx_scheme_selector.h"

namespace zwave_command_class::test_drl
{
    void Collaborators::reset()
    {
        sends.clear();
        send_status            = SL_STATUS_OK;
        first_send_status      = SL_STATUS_OK;
        subsequent_send_status = SL_STATUS_OK;
        use_per_send_status    = false;
        scheme_calls.clear();
        nm_state = NM_IDLE;
        removed_nodes.clear();
        timer                             = {};
        reset_step                        = nullptr;
        on_node_deleted                   = nullptr;
        reset_step_complete_count         = 0;
        last_reset_step_complete_priority = -1;
    }

    sl_status_t Collaborators::status_for_next_send() const
    {
        if (!use_per_send_status) {
            return send_status;
        }
        if (sends.size() == 1) {
            return first_send_status;
        }
        return subsequent_send_status;
    }

    Collaborators &collaborators()
    {
        static Collaborators instance;
        return instance;
    }
}  // namespace zwave_command_class::test_drl

extern "C" {
void zwave_network_management_publish_remove_failed_report(zwave_node_id_t, const char *) {}

void drl_test_timer_set(struct timer_handle_t *, uint64_t interval, void (*callback)(void *), void *user)
{
    auto &timer       = zwave_command_class::test_drl::collaborators().timer;
    timer.interval_ms = interval;
    timer.callback    = callback;
    timer.user        = user;
    timer.running     = true;
    timer.restarted   = false;
}

void drl_test_timer_stop(struct timer_handle_t *)
{
    auto &timer     = zwave_command_class::test_drl::collaborators().timer;
    timer.running   = false;
    timer.restarted = false;
}

void drl_test_timer_restart(struct timer_handle_t *)
{
    auto &timer     = zwave_command_class::test_drl::collaborators().timer;
    timer.restarted = true;
    timer.running   = true;
}

sl_status_t drl_test_zwave_tx_send_data(const zwave_controller_connection_info_t *connection, uint16_t data_length, const uint8_t *data, const zwave_tx_options_t *tx_options, const on_zwave_tx_send_data_complete_t on_send_complete, void *user, zwave_tx_session_id_t *)
{
    auto &state = zwave_command_class::test_drl::collaborators();
    zwave_command_class::test_drl::TxSend send;
    if (connection != nullptr) {
        send.connection = *connection;
    }
    if (data != nullptr) {
        send.payload.assign(data, data + data_length);
    }
    if (tx_options != nullptr) {
        send.options = *tx_options;
    }
    send.on_send_complete = on_send_complete;
    send.user             = user;
    state.sends.push_back(send);
    return state.status_for_next_send();
}

void drl_test_zwave_tx_scheme_get_node_connection_info(zwave_node_id_t node_id, uint8_t endpoint_id, zwave_controller_connection_info_t *connection_info)
{
    zwave_command_class::test_drl::collaborators().scheme_calls.push_back({node_id, endpoint_id});
    if (connection_info == nullptr) {
        return;
    }
    *connection_info                    = {};
    connection_info->remote.node_id     = node_id;
    connection_info->remote.endpoint_id = endpoint_id;
}

zwave_network_management_state_t drl_test_zwave_network_management_get_state()
{
    return zwave_command_class::test_drl::collaborators().nm_state;
}

sl_status_t drl_test_zwave_network_management_remove_failed(zwave_node_id_t node_id)
{
    zwave_command_class::test_drl::collaborators().removed_nodes.push_back(node_id);
    return SL_STATUS_OK;
}

sl_status_t drl_test_zwave_controller_register_callbacks(const zwave_controller_callbacks_t *callbacks)
{
    if (callbacks != nullptr) {
        zwave_command_class::test_drl::collaborators().on_node_deleted = callbacks->on_node_deleted;
    }
    return SL_STATUS_OK;
}

sl_status_t drl_test_zwave_controller_register_reset_step(zwave_controller_reset_step_t step_function, int32_t)
{
    zwave_command_class::test_drl::collaborators().reset_step = step_function;
    return SL_STATUS_OK;
}

void drl_test_zwave_controller_on_reset_step_complete(int32_t priority)
{
    auto &state = zwave_command_class::test_drl::collaborators();
    ++state.reset_step_complete_count;
    state.last_reset_step_complete_priority = priority;
}
}
