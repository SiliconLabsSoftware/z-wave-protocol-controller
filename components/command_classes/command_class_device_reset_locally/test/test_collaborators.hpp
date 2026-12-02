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
#ifndef TEST_COMMAND_CLASS_DEVICE_RESET_LOCALLY_COLLABORATORS_HPP
#define TEST_COMMAND_CLASS_DEVICE_RESET_LOCALLY_COLLABORATORS_HPP

#include <cstdint>
#include <vector>

#include "timer.hpp"
#include "zwave_controller_callbacks.h"
#include "zwave_network_management.h"
#include "zwave_tx.h"

namespace zwave_command_class::test_drl
{
    // Uninitialized network-management cache is HomeID 0. Incoming frames look up
    // the RAM tree with zwave_network_management_get_home_id(), so the fixture
    // must use the same value.
    constexpr zwave_home_id_t TEST_HOME_ID = 0;

    struct TxSend {
            zwave_controller_connection_info_t connection {};
            std::vector<uint8_t> payload;
            zwave_tx_options_t options {};
            on_zwave_tx_send_data_complete_t on_send_complete = nullptr;
            void *user                                        = nullptr;
    };

    struct SchemeCall {
            zwave_node_id_t node_id = 0;
            uint8_t endpoint_id     = 0;
    };

    struct TimerState {
            uint64_t interval_ms     = 0;
            void (*callback)(void *) = nullptr;
            void *user               = nullptr;
            bool running             = false;
            bool restarted           = false;
    };

    struct Collaborators {
            std::vector<TxSend> sends;
            sl_status_t send_status            = SL_STATUS_OK;
            sl_status_t first_send_status      = SL_STATUS_OK;
            sl_status_t subsequent_send_status = SL_STATUS_OK;
            bool use_per_send_status           = false;
            std::vector<SchemeCall> scheme_calls;
            zwave_network_management_state_t nm_state = NM_IDLE;
            std::vector<zwave_node_id_t> removed_nodes;
            TimerState timer;
            zwave_controller_reset_step_t reset_step  = nullptr;
            void (*on_node_deleted)(zwave_node_id_t)  = nullptr;
            int reset_step_complete_count             = 0;
            int32_t last_reset_step_complete_priority = -1;

            void reset();
            sl_status_t status_for_next_send() const;
    };

    Collaborators &collaborators();
}  // namespace zwave_command_class::test_drl

// CMake remaps these names onto the Device Reset Locally .cpp translation unit
// so the tests can record timer/TX/NM/controller calls without linking those
// libraries' implementations into this test.
extern "C" {
void drl_test_timer_set(struct timer_handle_t *timer, uint64_t interval, void (*callback)(void *), void *user);
void drl_test_timer_stop(struct timer_handle_t *timer);
void drl_test_timer_restart(struct timer_handle_t *timer);
sl_status_t drl_test_zwave_tx_send_data(const zwave_controller_connection_info_t *connection, uint16_t data_length, const uint8_t *data, const zwave_tx_options_t *tx_options, const on_zwave_tx_send_data_complete_t on_send_complete, void *user, zwave_tx_session_id_t *session);
void drl_test_zwave_tx_scheme_get_node_connection_info(zwave_node_id_t node_id, uint8_t endpoint_id, zwave_controller_connection_info_t *connection_info);
zwave_network_management_state_t drl_test_zwave_network_management_get_state();
sl_status_t drl_test_zwave_network_management_remove_failed(zwave_node_id_t node_id);
sl_status_t drl_test_zwave_controller_register_callbacks(const zwave_controller_callbacks_t *callbacks);
sl_status_t drl_test_zwave_controller_register_reset_step(zwave_controller_reset_step_t step_function, int32_t priority);
void drl_test_zwave_controller_on_reset_step_complete(int32_t priority);
}

#endif
