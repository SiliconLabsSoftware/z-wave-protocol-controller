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

/**
 * @defgroup priority_return_route_records Priority return route records
 * @ingroup ucl_mqtt
 * @brief ZPC's record of the priority return routes it assigned to end devices.
 *
 * No Serial API command reads the return routes back from an end device, so
 * ZPC remembers what it assigned. The record is kept in the attribute store
 * under the NodeID, and so survives a restart.
 *
 * A record is added when a priority assignment succeeds. It is dropped when
 * the routes on the device are known to change:
 * - the assignment for its destination fails, which can leave the device
 *   with part of the routes assigned,
 * - the return routes it belongs to are deleted,
 * - ZPC assigns return routes to the node on its own,
 * - the node is removed or included again.
 *
 * ZPC does not apply a record again by itself. The client sets the route
 * again if it still wants it.
 *
 * Both the completion of a request and the record are driven by the Z-Wave
 * controller callback on_return_route_request_completed. Initialize this
 * module before the listener that publishes the report of the request, so
 * that the record is up to date when the report is out.
 *
 * @{
 */

#ifndef PRIORITY_RETURN_ROUTE_RECORDS_HPP
#define PRIORITY_RETURN_ROUTE_RECORDS_HPP

#include <cstdint>
#include <vector>

#include "sl_status.h"
#include "zwave_network_management_types.h"
#include "zwave_node_id_definitions.h"

namespace zwave_component
{
    /// A priority return route that ZPC assigned.
    struct priority_return_route_record_t {
            /// Where the end device sends to with this route. ZPC's own node ID for the SUC return route.
            zwave_node_id_t destination_node_id;
            /// Four repeaters, 0 for unused, then the speed.
            uint8_t priority_route[ZWAVE_NETWORK_MANAGEMENT_PRIORITY_ROUTE_SIZE];
    };

    /// ZPC's record of the priority return routes. Implemented by ZPC, and by the unit tests that need to replace it.
    class PriorityReturnRouteRecordsInterface
    {
        public:
            virtual ~PriorityReturnRouteRecordsInterface() = default;

            /**
             * @brief Starts following the return route events of the Z-Wave controller.
             *
             * @returns SL_STATUS_OK once the callbacks are registered.
             */
            virtual sl_status_t init() = 0;

            /**
             * @brief Returns the priority return routes ZPC assigned to a node.
             *
             * @param node_id The end device.
             * @returns The records, oldest first. Empty if there are none, or the node is unknown.
             */
            virtual std::vector<priority_return_route_record_t> get(zwave_node_id_t node_id) const = 0;
    };

    /**
     * @brief Get the shared implementation, built on default_attribute_store() and default_zwave_network().
     * @return Reference to a single instance that lives until the program exits.
     */
    PriorityReturnRouteRecordsInterface &default_priority_return_route_records();
}  // namespace zwave_component

#endif  // PRIORITY_RETURN_ROUTE_RECORDS_HPP
/** @} end priority_return_route_records */
