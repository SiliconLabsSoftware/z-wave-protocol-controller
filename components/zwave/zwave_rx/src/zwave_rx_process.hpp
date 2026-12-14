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

#ifndef ZWAVE_RX_PROCESS_HPP
#define ZWAVE_RX_PROCESS_HPP

#include "threading.hpp"
#include <mutex>
#include <atomic>
#include "safe_queue.hpp"
#include "init_builder.hpp"

namespace zwave_component
{
    class zwave_rx_process : public threading::threading, public Initializable
    {
        public:
            zwave_rx_process();
            virtual ~zwave_rx_process();

            // Initializable interface
            sl_status_t initialize() override;
            int shutdown() override;
            std::string name() const override;

            ::threading::safe_queue<int> poll_queue;

            /// Ask the RX thread to stop touching the port and wait for its confirmation.
            sl_status_t release_port();
            /// Reopen the port while released and let the RX thread resume. Not safe to call from the RX thread.
            sl_status_t reconnect();
            bool is_reconnecting() const;
            int connection_fd() const
            {
                return zpc_connection_fd;
            }

        private:
            void run() override;
            sl_status_t connect_to_ncp();

        protected:
            int zpc_connection_fd;
            bool initialized;
            std::atomic<bool> port_release_requested {false};
            std::atomic<bool> port_released {false};
            std::atomic<bool> api_restart_pending {false};
            std::atomic<bool> reconnecting {false};
    };
}  // namespace zwave_component

#endif  // ZWAVE_RX_PROCESS_HPP