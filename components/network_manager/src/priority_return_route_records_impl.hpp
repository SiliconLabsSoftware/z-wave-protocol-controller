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

#ifndef PRIORITY_RETURN_ROUTE_RECORDS_IMPL_HPP
#define PRIORITY_RETURN_ROUTE_RECORDS_IMPL_HPP

#include <mutex>
#include <optional>
#include <vector>

#include "attribute_store_interface.hpp"
#include "priority_return_route_records.hpp"
#include "zwave_network_interface.hpp"

namespace zwave_component
{
    class PriorityReturnRouteRecords : public PriorityReturnRouteRecordsInterface
    {
        public:
            PriorityReturnRouteRecords(AttributeStoreInterface &attribute_store, ZwaveNetworkInterface &zwave_network);
            ~PriorityReturnRouteRecords() override;

            PriorityReturnRouteRecords(const PriorityReturnRouteRecords &)            = delete;
            PriorityReturnRouteRecords &operator=(const PriorityReturnRouteRecords &) = delete;

            sl_status_t init() override;
            std::vector<priority_return_route_record_t> get(zwave_node_id_t node_id) const override;

            /// The Z-Wave controller callbacks of the module end here.
            void on_return_route_request_completed(const zwave_network_management_return_route_request_t &request, sl_status_t status);
            void remove_all_records(zwave_node_id_t node_id);

        private:
            std::optional<priority_return_route_record_t> read_record(attribute_store_node_t record_node) const;
            template<typename Predicate> void remove_records(zwave_node_id_t node_id, Predicate should_remove);
            void store_record(zwave_node_id_t node_id, const zwave_network_management_return_route_request_t &request);

            AttributeStoreInterface &store_;
            ZwaveNetworkInterface &network_;

            // Records are changed from the Z-Wave callbacks and read by the MQTT API.
            mutable std::mutex records_mutex_;
    };
}  // namespace zwave_component

#endif  // PRIORITY_RETURN_ROUTE_RECORDS_IMPL_HPP
