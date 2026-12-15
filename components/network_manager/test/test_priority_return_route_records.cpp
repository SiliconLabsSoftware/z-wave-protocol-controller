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

// ZPC's record of the priority return routes it assigned to end devices.

#include <gtest/gtest.h>

#include <cstring>

#include "attribute.hpp"
#include "attribute_store.h"
#include "attribute_store_configuration.h"
#include "attribute_store_defined_attribute_types.h"
#include "attribute_store_fixt.h"
#include "attribute_store_helper.h"
#include "attribute_store_type_registration.h"
#include "attribute_store_forwarding.hpp"
#include "network_manager_attribute_store.hpp"
#include "network_manager_mocks.hpp"
#include "priority_return_route_records_impl.hpp"
#include "zpc_attribute_store_type_registration.h"
#include "zwave_controller_callbacks.h"
#include "zwave_network_management.h"

using namespace zwave_component;
using ::testing::_;
using ::testing::NiceMock;
using operation_t = zwave_network_management_return_route_operation_t;
using request_t   = zwave_network_management_return_route_request_t;

namespace
{
    constexpr zwave_home_id_t TEST_HOME_ID = 0x12345678;
    constexpr zwave_node_id_t ZPC_NODE_ID  = 1;

    constexpr zwave_node_id_t END_DEVICE       = 7;
    constexpr zwave_node_id_t OTHER_END_DEVICE = 8;
    constexpr zwave_node_id_t UNKNOWN_NODE_ID  = 99;

    // Destinations an end device sends to. ZPC is the SUC, the other is a plain node.
    constexpr zwave_node_id_t SUC_DESTINATION   = ZPC_NODE_ID;
    constexpr zwave_node_id_t OTHER_DESTINATION = 4;

    // Four repeaters (0 means unused) followed by the speed.
    constexpr uint8_t ROUTE_SPEED_40K  = 0x02;
    constexpr uint8_t ROUTE_SPEED_100K = 0x03;

    // The callbacks the module registers with the Z-Wave controller.
    const zwave_controller_callbacks_t *registered_callbacks = nullptr;

    request_t request_for(operation_t operation, zwave_node_id_t node_id, zwave_node_id_t destination, uint8_t first_repeater, uint8_t speed)
    {
        request_t request                                                        = {};
        request.operation                                                        = operation;
        request.node_id                                                          = node_id;
        request.destination_node_id                                              = destination;
        request.priority_route[0]                                                = first_repeater;
        request.priority_route[ZWAVE_NETWORK_MANAGEMENT_PRIORITY_ROUTE_SIZE - 1] = speed;
        return request;
    }

    request_t priority_assign(zwave_node_id_t node_id, zwave_node_id_t destination, uint8_t first_repeater = 2, uint8_t speed = ROUTE_SPEED_40K)
    {
        return request_for(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY, node_id, destination, first_repeater, speed);
    }

    request_t delete_request(operation_t operation, zwave_node_id_t node_id)
    {
        return request_for(operation, node_id, 0, 0, 0);
    }
}  // namespace

class PriorityReturnRouteRecordsTest : public ::testing::Test
{
    protected:
        void SetUp() override
        {
            registered_callbacks = nullptr;
            forward_to_attribute_store(store, TEST_HOME_ID);
            ON_CALL(network, own_node_id()).WillByDefault(::testing::Return(ZPC_NODE_ID));
            ON_CALL(network, register_controller_callbacks(_)).WillByDefault([](const zwave_controller_callbacks_t *callbacks) {
                registered_callbacks = callbacks;
                return SL_STATUS_OK;
            });
            ASSERT_EQ(SL_STATUS_OK, attribute_store_init());
            ASSERT_EQ(SL_STATUS_OK, zpc_attribute_store_register_known_attribute_types());
            attribute_store_configuration_set_type_validation(true);
            ASSERT_FALSE(attribute_store_is_type_registered(network_manager_attributes_t::priority_return_route_record));
            home_node = attribute_store::attribute::root().emplace_node(ATTRIBUTE_HOME_ID, TEST_HOME_ID);
            home_node.emplace_node(ATTRIBUTE_NODE_ID, END_DEVICE);
            home_node.emplace_node(ATTRIBUTE_NODE_ID, OTHER_END_DEVICE);

            ASSERT_EQ(SL_STATUS_OK, route_records.init());
            ASSERT_NE(registered_callbacks, nullptr);
        }

        void TearDown() override
        {
            attribute_store_configuration_set_type_validation(false);
            attribute_store_teardown();
        }

        // What the Z-Wave controller tells when a request completes.
        static void complete(const request_t &request, sl_status_t status)
        {
            registered_callbacks->on_return_route_request_completed(&request, status);
        }

        static bool has_route(const std::vector<priority_return_route_record_t> &records, const request_t &request)
        {
            for (const auto &record: records) {
                if (record.destination_node_id == request.destination_node_id && std::memcmp(record.priority_route, request.priority_route, sizeof(record.priority_route)) == 0) {
                    return true;
                }
            }
            return false;
        }

        attribute_store::attribute home_node;
        NiceMock<MockAttributeStore> store;
        NiceMock<MockZwaveNetwork> network;
        PriorityReturnRouteRecords route_records {store, network};
};

// A node that was not given a priority return route has no record.
TEST_F(PriorityReturnRouteRecordsTest, NodeWithoutAssignmentHasNoRecord)
{
    EXPECT_TRUE(route_records.get(END_DEVICE).empty());
}

// An unknown node has no record either, and asking does not fail.
TEST_F(PriorityReturnRouteRecordsTest, UnknownNodeHasNoRecord)
{
    EXPECT_TRUE(route_records.get(UNKNOWN_NODE_ID).empty());
}

// A priority assignment that the device acknowledged is remembered exactly as given.
TEST_F(PriorityReturnRouteRecordsTest, SuccessfulPriorityAssignIsRecorded)
{
    const request_t request = priority_assign(END_DEVICE, OTHER_DESTINATION, 2, ROUTE_SPEED_40K);

    complete(request, SL_STATUS_OK);

    const auto records = route_records.get(END_DEVICE);
    ASSERT_EQ(records.size(), 1U);
    EXPECT_TRUE(has_route(records, request));
}

// A failed assignment leaves the device in an unknown state, so nothing is recorded.
TEST_F(PriorityReturnRouteRecordsTest, FailedPriorityAssignIsNotRecorded)
{
    complete(priority_assign(END_DEVICE, OTHER_DESTINATION), SL_STATUS_FAIL);

    EXPECT_TRUE(route_records.get(END_DEVICE).empty());
}

// The record belongs to the node that was assigned, not to the others.
TEST_F(PriorityReturnRouteRecordsTest, RecordIsKeptPerNode)
{
    complete(priority_assign(END_DEVICE, OTHER_DESTINATION), SL_STATUS_OK);

    EXPECT_EQ(route_records.get(END_DEVICE).size(), 1U);
    EXPECT_TRUE(route_records.get(OTHER_END_DEVICE).empty());
}

// A node has one route per destination, so records for different destinations stay side by side.
TEST_F(PriorityReturnRouteRecordsTest, RoutesToDifferentDestinationsAreRecordedSideBySide)
{
    const request_t to_suc   = priority_assign(END_DEVICE, SUC_DESTINATION, 2, ROUTE_SPEED_40K);
    const request_t to_other = priority_assign(END_DEVICE, OTHER_DESTINATION, 3, ROUTE_SPEED_100K);
    complete(to_suc, SL_STATUS_OK);
    complete(to_other, SL_STATUS_OK);

    const auto records = route_records.get(END_DEVICE);
    ASSERT_EQ(records.size(), 2U);
    EXPECT_TRUE(has_route(records, to_suc));
    EXPECT_TRUE(has_route(records, to_other));
}

// Assigning to a destination again replaces the route recorded for it.
TEST_F(PriorityReturnRouteRecordsTest, NewAssignmentForSameDestinationReplacesTheRecord)
{
    const request_t newer = priority_assign(END_DEVICE, OTHER_DESTINATION, 4, ROUTE_SPEED_100K);
    complete(priority_assign(END_DEVICE, OTHER_DESTINATION, 2, ROUTE_SPEED_40K), SL_STATUS_OK);
    complete(newer, SL_STATUS_OK);

    const auto records = route_records.get(END_DEVICE);
    ASSERT_EQ(records.size(), 1U);
    EXPECT_TRUE(has_route(records, newer));
}

// A failed assignment may have changed the routes on the device, so the record
// for that destination is dropped, while other destinations keep theirs.
TEST_F(PriorityReturnRouteRecordsTest, FailedAssignmentDropsRecordOfItsDestinationOnly)
{
    const request_t kept = priority_assign(END_DEVICE, SUC_DESTINATION);
    complete(kept, SL_STATUS_OK);
    complete(priority_assign(END_DEVICE, OTHER_DESTINATION), SL_STATUS_OK);

    complete(priority_assign(END_DEVICE, OTHER_DESTINATION, 4), SL_STATUS_FAIL);

    const auto records = route_records.get(END_DEVICE);
    ASSERT_EQ(records.size(), 1U);
    EXPECT_TRUE(has_route(records, kept));
}

// Delete return routes removes every route except the one to the SUC.
TEST_F(PriorityReturnRouteRecordsTest, DeleteDropsRecordsExceptTheSucOne)
{
    const request_t to_suc = priority_assign(END_DEVICE, SUC_DESTINATION);
    complete(to_suc, SL_STATUS_OK);
    complete(priority_assign(END_DEVICE, OTHER_DESTINATION), SL_STATUS_OK);

    complete(delete_request(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE, END_DEVICE), SL_STATUS_OK);

    const auto records = route_records.get(END_DEVICE);
    ASSERT_EQ(records.size(), 1U);
    EXPECT_TRUE(has_route(records, to_suc));
}

// Delete SUC return route removes only the route to the SUC.
TEST_F(PriorityReturnRouteRecordsTest, DeleteSucDropsOnlyTheSucRecord)
{
    const request_t to_other = priority_assign(END_DEVICE, OTHER_DESTINATION);
    complete(priority_assign(END_DEVICE, SUC_DESTINATION), SL_STATUS_OK);
    complete(to_other, SL_STATUS_OK);

    complete(delete_request(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE_SUC, END_DEVICE), SL_STATUS_OK);

    const auto records = route_records.get(END_DEVICE);
    ASSERT_EQ(records.size(), 1U);
    EXPECT_TRUE(has_route(records, to_other));
}

// A delete that failed did not remove what it was asked to, so the records stay.
TEST_F(PriorityReturnRouteRecordsTest, FailedDeleteKeepsTheRecords)
{
    complete(priority_assign(END_DEVICE, OTHER_DESTINATION), SL_STATUS_OK);
    complete(priority_assign(END_DEVICE, SUC_DESTINATION), SL_STATUS_OK);

    complete(delete_request(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE, END_DEVICE), SL_STATUS_FAIL);
    complete(delete_request(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE_SUC, END_DEVICE), SL_STATUS_FAIL);

    EXPECT_EQ(route_records.get(END_DEVICE).size(), 2U);
}

// A delete for one node does not touch the records of other nodes.
TEST_F(PriorityReturnRouteRecordsTest, DeleteLeavesOtherNodesRecords)
{
    complete(priority_assign(OTHER_END_DEVICE, OTHER_DESTINATION), SL_STATUS_OK);

    complete(delete_request(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE, END_DEVICE), SL_STATUS_OK);

    EXPECT_EQ(route_records.get(OTHER_END_DEVICE).size(), 1U);
}

// ZPC's own return route assignment overwrites the routes on the device, so
// every record of that node is dropped.
TEST_F(PriorityReturnRouteRecordsTest, ReturnRouteAssignedByZpcDropsAllRecordsOfTheNode)
{
    complete(priority_assign(END_DEVICE, OTHER_DESTINATION), SL_STATUS_OK);
    complete(priority_assign(END_DEVICE, SUC_DESTINATION), SL_STATUS_OK);
    complete(priority_assign(OTHER_END_DEVICE, OTHER_DESTINATION), SL_STATUS_OK);

    registered_callbacks->on_return_routes_changed_by_zpc(END_DEVICE);

    EXPECT_TRUE(route_records.get(END_DEVICE).empty());
    EXPECT_EQ(route_records.get(OTHER_END_DEVICE).size(), 1U);
}

// A node that is included again starts with the routes the inclusion gave it.
TEST_F(PriorityReturnRouteRecordsTest, NodeIncludedAgainLosesItsRecords)
{
    complete(priority_assign(END_DEVICE, OTHER_DESTINATION), SL_STATUS_OK);

    registered_callbacks->on_node_id_assigned(END_DEVICE, true, PROTOCOL_ZWAVE);

    EXPECT_TRUE(route_records.get(END_DEVICE).empty());
}

// A node that left the network has no routes left to remember.
TEST_F(PriorityReturnRouteRecordsTest, NodeDeletedLosesItsRecords)
{
    complete(priority_assign(END_DEVICE, OTHER_DESTINATION), SL_STATUS_OK);

    registered_callbacks->on_node_deleted(END_DEVICE);

    EXPECT_TRUE(route_records.get(END_DEVICE).empty());
}

// When the node's attribute is gone, a change reported for it is ignored.
TEST_F(PriorityReturnRouteRecordsTest, ChangeForUnknownNodeIsIgnored)
{
    registered_callbacks->on_return_routes_changed_by_zpc(UNKNOWN_NODE_ID);
    complete(priority_assign(UNKNOWN_NODE_ID, OTHER_DESTINATION), SL_STATUS_OK);

    EXPECT_TRUE(route_records.get(UNKNOWN_NODE_ID).empty());
}

// A value that is not a record, for example from a damaged database, is not
// listed, and is cleaned up when the records of the node are dropped.
TEST_F(PriorityReturnRouteRecordsTest, ValueThatIsNotARecordIsNotListedAndIsCleanedUp)
{
    constexpr size_t TRUNCATED_VALUE_SIZE         = 3;
    const uint8_t truncated[TRUNCATED_VALUE_SIZE] = {};
    const request_t valid                         = priority_assign(END_DEVICE, OTHER_DESTINATION);
    complete(valid, SL_STATUS_OK);
    const auto node_id_node = store.node_id_node(END_DEVICE);
    ASSERT_EQ(SL_STATUS_OK, attribute_store_set_reported(attribute_store_add_node(network_manager_attributes_t::priority_return_route_record, node_id_node), truncated, sizeof(truncated)));

    const auto records = route_records.get(END_DEVICE);
    ASSERT_EQ(records.size(), 1U);
    EXPECT_TRUE(has_route(records, valid));

    registered_callbacks->on_return_routes_changed_by_zpc(END_DEVICE);
    EXPECT_EQ(attribute_store_get_node_child_count_by_type(node_id_node, network_manager_attributes_t::priority_return_route_record), 0U);
}

// ---------------------------------------------------------------------------
// Attribute store registration and Z-Wave controller errors
// ---------------------------------------------------------------------------

// Init registers the record attribute type under NodeID as a byte array, and
// re-running init does not fail when the type is already registered.
TEST_F(PriorityReturnRouteRecordsTest, InitRegistersTheRecordAttributeTypeUnderNodeIdAsByteArray)
{
    // SetUp verified the type was unregistered before init() and then called init().
    EXPECT_TRUE(attribute_store_is_type_registered(network_manager_attributes_t::priority_return_route_record));
    EXPECT_EQ(attribute_store_get_registered_parent_type(network_manager_attributes_t::priority_return_route_record), ATTRIBUTE_NODE_ID);
    EXPECT_EQ(attribute_store_get_storage_type(network_manager_attributes_t::priority_return_route_record), BYTE_ARRAY_STORAGE_TYPE);

    // A subsequent init() skips duplicate registration instead of failing.
    EXPECT_EQ(route_records.init(), SL_STATUS_OK);
}

// Without registering its attribute type, the module cannot validate stored records: init fails.
TEST_F(PriorityReturnRouteRecordsTest, InitReturnsTheErrorWhenTheRecordTypeIsNotRegistered)
{
    // Simulate a fresh store where the attribute type is not yet registered and registration fails.
    ON_CALL(store, is_type_registered(_)).WillByDefault(::testing::Return(false));
    ON_CALL(store, register_type(_, _, _, _)).WillByDefault(::testing::Return(SL_STATUS_FAIL));
    EXPECT_CALL(network, register_controller_callbacks(_)).Times(0);

    EXPECT_EQ(route_records.init(), SL_STATUS_FAIL);
}

// A route that the attribute store cannot keep is not listed afterwards.
TEST_F(PriorityReturnRouteRecordsTest, RecordThatCannotBeStoredIsNotListed)
{
    ON_CALL(store, set_reported(_, _, _)).WillByDefault(::testing::Return(SL_STATUS_FAIL));

    complete(priority_assign(END_DEVICE, OTHER_DESTINATION), SL_STATUS_OK);

    EXPECT_TRUE(route_records.get(END_DEVICE).empty());
}

// Without the callbacks the records would go stale, so init tells that they are not registered.
TEST_F(PriorityReturnRouteRecordsTest, InitReturnsTheErrorWhenTheControllerRefusesTheCallbacks)
{
    ON_CALL(network, register_controller_callbacks(_)).WillByDefault(::testing::Return(SL_STATUS_FAIL));

    EXPECT_EQ(route_records.init(), SL_STATUS_FAIL);
}
