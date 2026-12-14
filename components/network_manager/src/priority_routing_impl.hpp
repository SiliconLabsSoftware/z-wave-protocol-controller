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

#ifndef PRIORITY_ROUTING_IMPL_HPP
#define PRIORITY_ROUTING_IMPL_HPP

#include "attribute_store_interface.hpp"
#include "priority_return_route_records.hpp"
#include "priority_routing.hpp"
#include "return_route_requests.hpp"
#include "zwave_network_interface.hpp"

namespace zwave_component
{
    class PriorityRouting : public PriorityRoutingInterface
    {
        public:
            PriorityRouting(ZwaveNetworkInterface &zwave_network, AttributeStoreInterface &attribute_store, ReturnRouteRequestsInterface &return_route_requests, PriorityReturnRouteRecordsInterface &records);

            nlohmann::json set_route(const std::string &message) override;
            nlohmann::json get_route(const std::string &message) override;
            nlohmann::json clear_route(const std::string &message) override;
            std::optional<nlohmann::json> set_return_route(const std::string &message) override;
            std::optional<nlohmann::json> delete_return_routes(const std::string &message) override;
            std::optional<nlohmann::json> delete_suc_return_route(const std::string &message) override;
            nlohmann::json get_return_route(const std::string &message) override;
            nlohmann::json return_route_completion_report(const zwave_network_management_return_route_request_t &request, sl_status_t status) const override;
            nlohmann::json return_route_failure_report(const zwave_network_management_return_route_request_t &request, return_route_request_failure_t failure) const override;

        private:
            nlohmann::json failure_report(const char *reason, std::optional<zwave_node_id_t> node_id) const;
            void require_in_network(zwave_node_id_t node_id) const;
            void require_other_node(zwave_node_id_t node_id) const;
            void require_destination(zwave_node_id_t destination, zwave_node_id_t node_id) const;
            template<typename Command> nlohmann::json run(zwave_node_id_t &node_id_for_report, bool &node_id_known, Command command) const;
            std::optional<nlohmann::json> submit(const zwave_network_management_return_route_request_t &request) const;
            std::optional<nlohmann::json> delete_return_route_request(const std::string &message, zwave_network_management_return_route_operation_t operation);

            ZwaveNetworkInterface &network_;
            AttributeStoreInterface &store_;
            ReturnRouteRequestsInterface &requests_;
            PriorityReturnRouteRecordsInterface &records_;
    };
}  // namespace zwave_component

#endif  // PRIORITY_ROUTING_IMPL_HPP
