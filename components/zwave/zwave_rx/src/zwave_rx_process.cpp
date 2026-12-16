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

#include "zwave_rx_process.hpp"
#include "zwave_rx_process.h"
#include "zwapi_init.h"
#include "zwapi_protocol_basis.h"
#include "zwave_rx_internals.h"
#include "zpc_config.h"
#include "zwave_rf_region_config.h"
#include "zwave_lr_channel_config.h"
#include "sl_status.h"
#include "log.h"
#include <thread>
#include <sys/poll.h>
#include <mutex>
#include <atomic>
#include <errno.h>
#include <cstring>
#include <memory>
#include <chrono>

#define LOG_TAG "zwave_rx_process"

// Forward declaration
namespace zwave_component
{
    class zwave_rx_process;
}

// Global singleton instance for C API callbacks
// Declared here so it can be accessed from both C++ class methods and C wrapper functions
zwave_component::zwave_rx_process *zwave_rx_process_instance = nullptr;

namespace zwave_component
{
    zwave_rx_process::zwave_rx_process() : threading("Z-Wave RX Process"), zpc_connection_fd(-1), initialized(false) {}

    zwave_rx_process::~zwave_rx_process()
    {
        if (initialized) {
            shutdown();
        }
    }

    sl_status_t zwave_rx_process::initialize()
    {
        if (initialized) {
            return SL_STATUS_OK;
        }

        // Set the global singleton instance for C API callbacks
        // This matches what zwave_rx_process_init_and_start() does
        zwave_rx_process_instance = this;

        sl_status_t rx_init_status = SL_STATUS_FAIL;

        // Enable serial log before init, so we can see initialization frames too
        rx_init_status = zwapi_log_to_file_enable(zpc_get_config()->connection_log_file);

        // Now initialize the serial port
        if (SL_STATUS_OK == rx_init_status) {
            rx_init_status = connect_to_ncp();
        }

        if (SL_STATUS_OK != rx_init_status) {
            return rx_init_status;
        }

        initialized = true;
        return SL_STATUS_OK;
    }

    sl_status_t zwave_rx_process::connect_to_ncp()
    {
        // Configure type
        const zwapi_connection_params_t connection_params = {
          .serial_port = zpc_get_config()->serial_port,
          .ip_address  = zpc_get_config()->ip_address,
          .ip_port     = zpc_get_config()->ip_port,
        };

        zwave_rf_region_t rf_region = ZWAVE_RF_REGION_UNDEFINED;
        // Validated in zpc_config_fixt_setup; failure here is defensive only.
        if (zwave_rf_region_config_from_string(zpc_get_config()->zwave_rf_region, &rf_region) != SL_STATUS_OK) {
            sl_log_error(LOG_TAG, "Invalid zpc.rf_region '%s'", zpc_get_config()->zwave_rf_region);
            return SL_STATUS_FAIL;
        }
        zwave_lr_channel_t lr_channel = ZWAVE_LONG_RANGE_CHANNEL_NOT_SUPPORTED;
        // Validated in zpc_config_fixt_setup; an empty value leaves the module unchanged.
        if (zpc_get_config()->zwave_lr_channel[0] != '\0' && zwave_lr_channel_config_from_string(zpc_get_config()->zwave_lr_channel, &lr_channel) != SL_STATUS_OK) {
            sl_log_error(LOG_TAG, "Invalid zpc.lr_channel '%s'", zpc_get_config()->zwave_lr_channel);
            return SL_STATUS_FAIL;
        }
        return zwave_rx_init(&connection_params, &zpc_connection_fd, zpc_get_config()->zwave_normal_tx_power_dbm, zpc_get_config()->zwave_measured_0dbm_power, zpc_get_config()->zwave_max_lr_tx_power_dbm, static_cast<zwave_controller_region_t>(rf_region), lr_channel);
    }

    sl_status_t zwave_rx_process::enter_bootloader()
    {
        // Recovery owns connection-loss reporting from this command onward.
        reconnecting      = true;
        const auto status = zwapi_enable_auto_program_mode();
        return status == SL_STATUS_OK ? release_port() : status;
    }

    sl_status_t zwave_rx_process::release_port()
    {
        port_released          = false;
        port_release_requested = true;
        while (!port_released) {
            if (should_stop() || threading::threading::is_kill_switch_activated()) {
                return SL_STATUS_FAIL;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return SL_STATUS_OK;
    }

    sl_status_t zwave_rx_process::reconnect()
    {
        // Entry can fail before either the Serial API fence or the RX handoff.
        reconnecting = true;
        auto status  = zwapi_suspend();
        if (status == SL_STATUS_OK && !port_release_requested) {
            status = release_port();
        }
        if (status != SL_STATUS_OK) {
            reconnecting = false;
            return status;
        }

        zwapi_destroy();
        status       = connect_to_ncp();
        reconnecting = false;
        if (status == SL_STATUS_OK) {
            zwapi_resume();
            api_restart_pending    = true;
            port_release_requested = false;
            while (api_restart_pending) {
                if (should_stop() || threading::threading::is_kill_switch_activated()) {
                    status = SL_STATUS_FAIL;
                    break;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
        return status;
    }

    bool zwave_rx_process::is_reconnecting() const
    {
        return reconnecting;
    }

    int zwave_rx_process::shutdown()
    {
        if (!initialized) {
            // Clear the global singleton instance even if not initialized
            if (zwave_rx_process_instance == this) {
                zwave_rx_process_instance = nullptr;
            }
            return 0;
        }
        stop();
        zwave_rx_shutdown();
        sl_status_t res = zwapi_log_to_file_disable();
        initialized     = false;
        // Clear the global singleton instance
        if (zwave_rx_process_instance == this) {
            zwave_rx_process_instance = nullptr;
        }
        return res;
    }

    std::string zwave_rx_process::name() const
    {
        return "Z-Wave RX";
    }

    void zwave_rx_process::run()
    {
        // Check if we should stop before doing any work
        if (should_stop() || threading::threading::is_kill_switch_activated()) {
            return;
        }

        if (port_release_requested) {
            port_released = true;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            return;
        }

        if (api_restart_pending) {
            zwave_rx_on_zwave_api_started();
            api_restart_pending = false;
        }

        pollfd pfd = {zpc_connection_fd, POLLIN, 0};
        auto value = poll_queue.try_pop();

        bool should_poll = value.has_value();

        // Do not block when work is already queued, but always check the fd so
        // a hangup cannot be hidden by a busy poll queue.
        int poll_result = poll(&pfd, 1, should_poll ? 0 : 100);

        if (should_stop() || threading::threading::is_kill_switch_activated()) {
            return;
        }

        if (poll_result < 0) {
            if (errno != EINTR) {
                sl_log_error(LOG_TAG, "poll() failed: %s", strerror(errno));
                should_poll = false;
            }
        } else if ((poll_result > 0) && ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)) {
            zwapi_notify_connection_lost();
            return;
        } else if (!should_poll) {
            should_poll = (poll_result > 0) && ((pfd.revents & POLLIN) != 0);
        }

        // Process zwapi_poll if queue had a value or file descriptor is ready
        if (should_poll && zwapi_poll()) {
            poll_queue.push(0);
        }
        // sl_log_critical(LOG_TAG, "zw_rx_process: thread polling %d", zpc_connection_fd);
        std::this_thread::yield();
    }
}  // namespace zwave_component

extern "C" {

sl_status_t zwave_rx_process_init_and_start(int fd)
{
    // This C wrapper function is kept for backward compatibility
    // but the fd parameter is now ignored - initialization happens in initialize()
    (void)fd;
    try {
        zwave_rx_process_instance = new zwave_component::zwave_rx_process();
        sl_status_t status        = zwave_rx_process_instance->initialize();
        if (status != SL_STATUS_OK) {
            delete zwave_rx_process_instance;
            zwave_rx_process_instance = nullptr;
            return status;
        }
        return SL_STATUS_OK;
    } catch (const std::exception &e) {
        sl_log_error(LOG_TAG, "Failed to initialize Z-Wave RX process: %s", e.what());
        if (zwave_rx_process_instance != nullptr) {
            delete zwave_rx_process_instance;
            zwave_rx_process_instance = nullptr;
        }
        return SL_STATUS_FAIL;
    }
}

sl_status_t zwave_rx_process_stop_and_cleanup(void)
{
    try {
        if (zwave_rx_process_instance != nullptr) {
            zwave_rx_process_instance->shutdown();
            delete zwave_rx_process_instance;
            zwave_rx_process_instance = nullptr;
        }
        return SL_STATUS_OK;
    } catch (const std::exception &e) {
        sl_log_error(LOG_TAG, "Error during cleanup: %s", e.what());
        return SL_STATUS_FAIL;
    }
}

void zwave_rx_process_request_poll(void)
{
    if (zwave_rx_process_instance != nullptr) {
        zwave_rx_process_instance->poll_queue.push(0);
    }
}

void zwave_rx_process_on_connection_lost(void)
{
    if (zwave_rx_process_instance != nullptr && zwave_rx_process_instance->is_reconnecting()) {
        sl_log_warning(LOG_TAG, "Z-Wave API connection lost during NCP reconnect.");
        return;
    }
    sl_log_critical(LOG_TAG, "Z-Wave API connection lost. Shutting down ZPC.");
    threading::threading::kill_switch_activate();
}

}  // extern "C"
