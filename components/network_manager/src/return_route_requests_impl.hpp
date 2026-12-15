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

#ifndef RETURN_ROUTE_REQUESTS_IMPL_HPP
#define RETURN_ROUTE_REQUESTS_IMPL_HPP

#include <mutex>
#include <optional>
#include <vector>

#include "attribute_store_interface.hpp"
#include "return_route_requests.hpp"
#include "zwave_network_interface.hpp"

namespace zwave_component
{
    class ReturnRouteRequests : public ReturnRouteRequestsInterface
    {
        public:
            ReturnRouteRequests(AttributeStoreInterface &attribute_store, ZwaveNetworkInterface &zwave_network);
            ~ReturnRouteRequests() override;

            ReturnRouteRequests(const ReturnRouteRequests &)            = delete;
            ReturnRouteRequests &operator=(const ReturnRouteRequests &) = delete;

            sl_status_t init(return_route_request_failure_handler_t failure_handler) override;
            sl_status_t submit(const zwave_network_management_return_route_request_t &request) override;
            void release(attribute_store_node_t node_id_node) override;
            void fail(attribute_store_node_t node_id_node, return_route_request_failure_t failure) override;

            /// The attribute store and Wake Up callbacks of the module end here.
            void on_held_request_changed(attribute_store_node_t held_node, attribute_store_change_t change);
            void on_network_status_changed(attribute_store_node_t network_status_node, attribute_store_change_t change);
            void on_wake_up_notification(attribute_store_node_t endpoint_node);

        private:
            using request_t = zwave_network_management_return_route_request_t;

            std::optional<request_t> read_held_request(attribute_store_node_t held_node) const;
            void notify_failure(const request_t &request, return_route_request_failure_t failure);
            attribute_store_node_t find_held_node(attribute_store_node_t node_id_node, const request_t &request) const;
            std::vector<request_t> delete_held_nodes(const std::vector<attribute_store_node_t> &held_nodes);
            std::optional<request_t> hold(attribute_store_node_t node_id_node, const request_t &request, sl_status_t &status);
            std::vector<request_t> take_held_requests(attribute_store_node_t node_id_node);
            bool is_offline(attribute_store_node_t node_id_node) const;
            void fail_held_requests_of_offline_nodes();

            AttributeStoreInterface &store_;
            ZwaveNetworkInterface &network_;

            // Guards the held requests, so that a request is released or given up on only once.
            std::mutex held_requests_mutex_;

            // Guards the failure handler.
            std::mutex failure_handler_mutex_;
            return_route_request_failure_handler_t failure_handler_;
    };
}  // namespace zwave_component

#endif  // RETURN_ROUTE_REQUESTS_IMPL_HPP
