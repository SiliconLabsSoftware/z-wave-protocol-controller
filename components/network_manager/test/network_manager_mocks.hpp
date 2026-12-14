/******************************************************************************
 * # License
 * <b>Copyright 2026 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of the Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and governed by the
 * sections of the MSLA applicable to Source Code.
 *
 ******************************************************************************/

#ifndef NETWORK_MANAGER_MOCKS_HPP
#define NETWORK_MANAGER_MOCKS_HPP

#include <gmock/gmock.h>

#include "attribute_store_interface.hpp"
#include "priority_return_route_records.hpp"
#include "return_route_requests.hpp"
#include "zwave_network_interface.hpp"

namespace zwave_component
{
    class MockAttributeStore : public AttributeStoreInterface
    {
        public:
            MOCK_METHOD(attribute_store_node_t, root, (), (const, override));
            MOCK_METHOD(attribute_store_node_t, node_id_node, (zwave_node_id_t node_id), (const, override));
            MOCK_METHOD(attribute_store_node_t, add_node, (attribute_store_type_t type, attribute_store_node_t parent), (override));
            MOCK_METHOD(sl_status_t, delete_node, (attribute_store_node_t node), (override));
            MOCK_METHOD(sl_status_t, get_reported, (attribute_store_node_t node, void *value, std::size_t expected_size), (const, override));
            MOCK_METHOD(sl_status_t, set_reported, (attribute_store_node_t node, const void *value, std::size_t size), (override));
            MOCK_METHOD(sl_status_t, get_child_reported, (attribute_store_node_t parent, attribute_store_type_t type, void *value, std::size_t expected_size), (const, override));
            MOCK_METHOD(std::size_t, child_count, (attribute_store_node_t parent, attribute_store_type_t type), (const, override));
            MOCK_METHOD(attribute_store_node_t, child, (attribute_store_node_t parent, attribute_store_type_t type, std::uint32_t index), (const, override));
            MOCK_METHOD(attribute_store_node_t, first_parent_with_type, (attribute_store_node_t node, attribute_store_type_t type), (const, override));
            MOCK_METHOD(bool, is_type_registered, (attribute_store_type_t type), (const, override));
            MOCK_METHOD(sl_status_t, register_type, (attribute_store_type_t type, const char *name, attribute_store_type_t parent_type, attribute_store_storage_type_t storage_type), (override));
            MOCK_METHOD(sl_status_t, register_callback_by_type, (attribute_store_node_changed_callback_t callback, attribute_store_type_t type), (override));
            MOCK_METHOD(sl_status_t, register_callback_by_type_and_state, (attribute_store_node_changed_callback_t callback, attribute_store_type_t type, attribute_store_node_value_state_t value_state), (override));
    };

    class MockZwaveNetwork : public ZwaveNetworkInterface
    {
        public:
            MOCK_METHOD(zwave_node_id_t, own_node_id, (), (const, override));
            MOCK_METHOD(zwave_operating_mode_t, operating_mode, (zwave_node_id_t node_id), (const, override));
            MOCK_METHOD(std::string_view, current_activity, (), (const, override));
            MOCK_METHOD(bool, supports_priority_route, (), (const, override));
            MOCK_METHOD(bool, supports_priority_return_route, (), (const, override));
            MOCK_METHOD(sl_status_t, get_priority_route, (zwave_node_id_t node_id, std::uint8_t &route_type, priority_route_t &route), (const, override));
            MOCK_METHOD(sl_status_t, set_priority_route, (zwave_node_id_t node_id, const priority_route_t &route), (override));
            MOCK_METHOD(sl_status_t, clear_priority_route, (zwave_node_id_t node_id), (override));
            MOCK_METHOD(sl_status_t, request_return_route, (const zwave_network_management_return_route_request_t &request), (override));
            MOCK_METHOD(sl_status_t, register_controller_callbacks, (const zwave_controller_callbacks_t *callbacks), (override));
    };

    class MockReturnRouteRequests : public ReturnRouteRequestsInterface
    {
        public:
            MOCK_METHOD(sl_status_t, init, (return_route_request_failure_handler_t failure_handler), (override));
            MOCK_METHOD(sl_status_t, submit, (const zwave_network_management_return_route_request_t &request), (override));
            MOCK_METHOD(void, release, (attribute_store_node_t node_id_node), (override));
            MOCK_METHOD(void, fail, (attribute_store_node_t node_id_node, return_route_request_failure_t failure), (override));
    };

    class MockPriorityReturnRouteRecords : public PriorityReturnRouteRecordsInterface
    {
        public:
            MOCK_METHOD(sl_status_t, init, (), (override));
            MOCK_METHOD(std::vector<priority_return_route_record_t>, get, (zwave_node_id_t node_id), (const, override));
    };
}  // namespace zwave_component

#endif  // NETWORK_MANAGER_MOCKS_HPP
