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

#include "otw_coordinator.hpp"

#include "network_management_handler.hpp"
#include "zpc_config.h"
#include "zwave_controller.h"
#include "zwave_network_management.h"
#include "zwave_rx_process.h"

namespace otw
{
    std::unique_ptr<Initializable> make_coordinator()
    {
        return std::make_unique<coordinator>(
          zwave_component::get_ncp_link(),
          [] {
              const auto *config = zpc_get_config();
              return coordinator_settings {config->otw_cache_path, static_cast<size_t>(config->otw_max_image_size), config->otw_auto_update, config->otw_image_path, std::chrono::seconds(config->otw_auto_update_delay)};
          },
          [] {
              // Read the upstream queues first, then the state they can change.
              return zwave_component::network_management_handler::has_pending_mqtt_requests() || zwave_network_management_has_pending_events() || zwave_network_management_is_busy() || zwave_controller_is_reset_ongoing();
          },
          zwave_rx_process_on_connection_lost);
    }
}  // namespace otw
