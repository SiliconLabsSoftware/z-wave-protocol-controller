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
 * @defgroup return_route_requests Return route requests
 * @ingroup ucl_mqtt
 * @brief Submits priority return route assign and delete requests, and holds
 *        them for sleeping nodes.
 *
 * The chip sends the return route frames at once, without waiting for the node
 * to be awake. A request for a sleeping (Wake Up) node is therefore kept as an
 * attribute under the node, and handed to Network Management when the node
 * wakes up. The attribute store is persisted, so a held request survives a
 * restart.
 *
 * Requests for every other node go straight to Network Management, which
 * reports their completion through the Z-Wave controller callback
 * on_return_route_request_completed. Only the failures of held requests are
 * reported through the handler given to @ref ReturnRouteRequestsInterface::init.
 *
 * @{
 */

#ifndef RETURN_ROUTE_REQUESTS_HPP
#define RETURN_ROUTE_REQUESTS_HPP

#include <functional>

#include "attribute_store.h"
#include "sl_status.h"
#include "zwave_network_management_types.h"

namespace zwave_component
{
    /// Why a held request was given up on.
    enum class return_route_request_failure_t {
        /// A newer request for the same node, operation and destination replaced it.
        superseded,
        /// The network monitor marked the node as offline before it woke up.
        timeout,
        /// The node was removed from the network.
        node_removed,
        /// Network Management was busy when the node woke up.
        busy,
        /// Network Management refused the request when the node woke up.
        operation_failed,
    };

    /// Called once for every held request that fails without reaching the Z-Wave API.
    using return_route_request_failure_handler_t = std::function<void(const zwave_network_management_return_route_request_t &request, return_route_request_failure_t failure)>;

    /// The held return route requests. Implemented by ZPC, and by the unit tests that need to replace it.
    class ReturnRouteRequestsInterface
    {
        public:
            virtual ~ReturnRouteRequestsInterface() = default;

            /**
             * @brief Starts listening for the events that release or give up held requests:
             *        Wake Up Notifications, a node going offline and a node being removed.
             *
             * @param failure_handler Receives the failure of every held request that is given up on.
             * @returns SL_STATUS_OK once the listeners are registered.
             */
            virtual sl_status_t init(return_route_request_failure_handler_t failure_handler) = 0;

            /**
             * @brief Submits a request, to be held if its node is a sleeping (Wake Up) node.
             *
             * @param request The request. Validating its values is up to the caller.
             * @returns SL_STATUS_OK            The request was handed to Network Management,
             *                                  or is held until the node wakes up.
             *          SL_STATUS_NOT_FOUND     The node is not in the attribute store.
             *          SL_STATUS_BUSY          Network Management is busy, nothing was queued.
             *          SL_STATUS_FAIL          Network Management refused the request.
             */
            virtual sl_status_t submit(const zwave_network_management_return_route_request_t &request) = 0;

            /**
             * @brief Hands the requests held for a node to Network Management. Called when the node wakes up.
             *
             * @param node_id_node The NodeID attribute of the node.
             */
            virtual void release(attribute_store_node_t node_id_node) = 0;

            /**
             * @brief Gives up on the requests held for a node.
             *
             * @param node_id_node The NodeID attribute of the node.
             * @param failure      Reported for every request that was held.
             */
            virtual void fail(attribute_store_node_t node_id_node, return_route_request_failure_t failure) = 0;
    };

    /**
     * @brief Get the shared implementation, built on default_attribute_store() and default_zwave_network().
     * @return Reference to a single instance that lives until the program exits.
     */
    ReturnRouteRequestsInterface &default_return_route_requests();
}  // namespace zwave_component

#endif  // RETURN_ROUTE_REQUESTS_HPP
/** @} end return_route_requests */
