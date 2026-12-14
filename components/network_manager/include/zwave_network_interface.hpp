/******************************************************************************
 * # License
 * <b>Copyright 2026 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of the Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and is governed by the
 * sections of the MSLA applicable to Source Code.
 *
 *****************************************************************************/

#ifndef ZWAVE_NETWORK_INTERFACE_HPP
#define ZWAVE_NETWORK_INTERFACE_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

#include "sl_status.h"
#include "zwave_controller_callbacks.h"
#include "zwave_generic_types.h"
#include "zwave_network_management_types.h"
#include "zwave_node_id_definitions.h"

namespace zwave_component
{
    /// A route as the Serial API holds it: four repeaters (0 for unused), then the speed.
    using priority_route_t = std::array<std::uint8_t, ZWAVE_NETWORK_MANAGEMENT_PRIORITY_ROUTE_SIZE>;

    /**
     * @brief The Serial API, Network Management and Z-Wave controller calls that the return route components make.
     *
     * The components use this instead of the C API, so that a unit test can give
     * any answer, for example an error of the chip.
     */
    class ZwaveNetworkInterface
    {
        public:
            virtual ~ZwaveNetworkInterface() = default;

            /// @return The NodeID of ZPC.
            virtual zwave_node_id_t own_node_id() const = 0;

            /// @return How the node listens: always, sleeping or FLiRS.
            virtual zwave_operating_mode_t operating_mode(zwave_node_id_t node_id) const = 0;

            /// @return What Network Management is doing, as the text of the `activity` field of a busy report.
            virtual std::string_view current_activity() const = 0;

            /// @return true if the chip can get, set and clear a priority route.
            virtual bool supports_priority_route() const = 0;

            /// @return true if the chip can assign a priority return route.
            virtual bool supports_priority_return_route() const = 0;

            /**
             * @brief Reads the best route the chip holds for a node.
             *
             * @param node_id Node of the route.
             * @param[out] route_type The type of the route, valid on success.
             * @param[out] route The route, valid on success.
             * @return SL_STATUS_OK on success, otherwise the error of the Serial API.
             */
            virtual sl_status_t get_priority_route(zwave_node_id_t node_id, std::uint8_t &route_type, priority_route_t &route) const = 0;

            /// @return SL_STATUS_OK if the chip took the route, SL_STATUS_NOT_AVAILABLE if it did not tell, otherwise the error of the Serial API.
            virtual sl_status_t set_priority_route(zwave_node_id_t node_id, const priority_route_t &route) = 0;

            /// @return SL_STATUS_OK if the chip released the route, SL_STATUS_NOT_AVAILABLE if it did not tell, otherwise the error of the Serial API.
            virtual sl_status_t clear_priority_route(zwave_node_id_t node_id) = 0;

            /// @return SL_STATUS_OK if Network Management accepted the request, SL_STATUS_BUSY if it is busy, otherwise an error.
            virtual sl_status_t request_return_route(const zwave_network_management_return_route_request_t &request) = 0;

            /// Registers callbacks with the Z-Wave controller. The structure must outlive the registration.
            virtual sl_status_t register_controller_callbacks(const zwave_controller_callbacks_t *callbacks) = 0;
    };

    /**
     * @brief Get the shared implementation, built on the Serial API and Network Management of ZPC.
     * @return Reference to a single instance that lives until the program exits.
     */
    ZwaveNetworkInterface &default_zwave_network();
}  // namespace zwave_component

#endif  // ZWAVE_NETWORK_INTERFACE_HPP
