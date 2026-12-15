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
 *****************************************************************************/

// Return route queue of Network Management: requests made by clients to assign
// priority return routes or delete return routes, next to ZPC's own assignments.

#include "zwave_network_management_return_route_queue.h"
#include "zwave_network_management.h"
#include "zwapi_protocol_controller.h"
#include "zwapi_protocol_transport.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

extern "C" {
#include "zwave_network_management_process.h"
}

namespace
{
    constexpr zwave_node_id_t ZPC_NODE_ID       = 1;
    constexpr zwave_node_id_t END_DEVICE        = 7;
    constexpr zwave_node_id_t OTHER_END_DEVICE  = 8;
    constexpr zwave_node_id_t OTHER_DESTINATION = 4;

    // Four repeaters followed by the speed.
    constexpr uint8_t PRIORITY_ROUTE[ZWAVE_NETWORK_MANAGEMENT_PRIORITY_ROUTE_SIZE] = {2, 3, 0, 0, ZW_PRIORITY_ROUTE_SPEED_40K};

    // Transmit statuses the Z-Wave API calls back with.
    constexpr uint8_t TX_STATUS_OK     = TRANSMIT_COMPLETE_OK;
    constexpr uint8_t TX_STATUS_NO_ACK = 0x01;

    // What the Z-Wave API was asked to do, in call order.
    enum class ApiCall {
        AssignReturnRoute,
        AssignPriorityReturnRoute,
        AssignPrioritySucReturnRoute,
        DeleteReturnRoute,
        DeleteSucReturnRoute,
    };

    struct ApiRecord {
            ApiCall call;
            zwave_node_id_t node_id;
            zwave_node_id_t destination_node_id;
            std::vector<uint8_t> route;
            bool operator==(const ApiRecord &other) const
            {
                return call == other.call && node_id == other.node_id && destination_node_id == other.destination_node_id && route == other.route;
            }
    };

    // What the clients of Network Management were told.
    struct Completion {
            zwave_network_management_return_route_request_t request;
            sl_status_t status;
    };

    std::vector<ApiRecord> api_calls;
    std::vector<Completion> completions;
    std::vector<nm_event_t> posted_events;
    std::vector<zwave_node_id_t> nodes_changed_by_zpc;  // Nodes ZPC announced it replaces the return routes of.
    sl_status_t api_status = SL_STATUS_OK;              // What the Z-Wave API answers to a request.
    clock_time_t current_time;

    zwave_network_management_return_route_request_t priority_assign_request(zwave_node_id_t node_id, zwave_node_id_t destination)
    {
        zwave_network_management_return_route_request_t request = {};
        request.operation                                       = ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY;
        request.node_id                                         = node_id;
        request.destination_node_id                             = destination;
        std::memcpy(request.priority_route, PRIORITY_ROUTE, sizeof(PRIORITY_ROUTE));
        return request;
    }

    assign_return_route_t client_entry(const zwave_network_management_return_route_request_t &request)
    {
        assign_return_route_t entry = {};
        entry.node_id               = request.node_id;
        entry.destination_node_id   = request.destination_node_id;
        entry.is_client_request     = true;
        entry.operation             = request.operation;
        std::memcpy(entry.priority_route, request.priority_route, sizeof(entry.priority_route));
        return entry;
    }

    assign_return_route_t zpc_entry(zwave_node_id_t node_id, zwave_node_id_t destination)
    {
        assign_return_route_t entry = {};
        entry.node_id               = node_id;
        entry.destination_node_id   = destination;
        return entry;
    }

    ApiRecord record_of(ApiCall call, zwave_node_id_t node_id, zwave_node_id_t destination = 0, const uint8_t *route = nullptr)
    {
        ApiRecord record = {call, node_id, destination, {}};
        if (route != nullptr) {
            record.route.assign(route, route + ZWAVE_NETWORK_MANAGEMENT_PRIORITY_ROUTE_SIZE);
        }
        return record;
    }

    class ReturnRouteQueueTest : public ::testing::Test
    {
        protected:
            void SetUp() override
            {
                api_calls.clear();
                completions.clear();
                posted_events.clear();
                nodes_changed_by_zpc.clear();
                api_status   = SL_STATUS_OK;
                current_time = 1000;
                // The queue is process-global state, start every test with it empty.
                zwave_network_management_return_route_clear_queue();
                completions.clear();
            }

            // Queues a request and runs the queue the way the state machine does when idle.
            static sl_status_t add_and_start(const assign_return_route_t &entry)
            {
                sl_status_t status = zwave_network_management_return_route_add_to_queue(&entry);
                zwave_network_management_return_route_assign_next();
                return status;
            }

            static int count_events(nm_event_t event)
            {
                return static_cast<int>(std::count(posted_events.begin(), posted_events.end(), event));
            }
    };
}  // namespace

extern "C" {

void zwave_network_management_post_event(nm_event_t event, void *)
{
    posted_events.push_back(event);
}

zwave_node_id_t zwave_network_management_get_node_id()
{
    return ZPC_NODE_ID;
}

clock_time_t clock_time(void)
{
    return current_time;
}

void zwave_controller_on_return_route_request_completed(const zwave_network_management_return_route_request_t *request, sl_status_t status)
{
    completions.push_back({*request, status});
}

void zwave_controller_on_return_routes_changed_by_zpc(zwave_node_id_t node_id)
{
    nodes_changed_by_zpc.push_back(node_id);
}

sl_status_t zwapi_assign_return_route(zwave_node_id_t src, zwave_node_id_t destination, void (*)(uint8_t))
{
    api_calls.push_back(record_of(ApiCall::AssignReturnRoute, src, destination));
    return api_status;
}

sl_status_t zwapi_assign_priority_return_route(zwave_node_id_t src, zwave_node_id_t destination, const uint8_t *route, void (*)(uint8_t))
{
    api_calls.push_back(record_of(ApiCall::AssignPriorityReturnRoute, src, destination, route));
    return api_status;
}

sl_status_t zwapi_assign_priority_suc_return_route(zwave_node_id_t src, const uint8_t *route, void (*)(uint8_t))
{
    api_calls.push_back(record_of(ApiCall::AssignPrioritySucReturnRoute, src, 0, route));
    return api_status;
}

sl_status_t zwapi_delete_return_route(zwave_node_id_t node_id, void (*)(uint8_t))
{
    api_calls.push_back(record_of(ApiCall::DeleteReturnRoute, node_id));
    return api_status;
}

sl_status_t zwapi_delete_suc_return_route(zwave_node_id_t node_id, void (*)(uint8_t))
{
    api_calls.push_back(record_of(ApiCall::DeleteSucReturnRoute, node_id));
    return api_status;
}
}

// ---------------------------------------------------------------------------
// Which Serial API command a client request becomes
// ---------------------------------------------------------------------------

// A destination other than ZPC uses the assign priority return route command.
TEST_F(ReturnRouteQueueTest, PriorityAssignToOtherNodeUsesPriorityReturnRouteCommand)
{
    ASSERT_EQ(add_and_start(client_entry(priority_assign_request(END_DEVICE, OTHER_DESTINATION))), SL_STATUS_OK);
    EXPECT_EQ(api_calls, (std::vector<ApiRecord> {record_of(ApiCall::AssignPriorityReturnRoute, END_DEVICE, OTHER_DESTINATION, PRIORITY_ROUTE)}));
}

// ZPC is the SUC, so a destination equal to ZPC's node ID uses the SUC command,
// which takes no destination.
TEST_F(ReturnRouteQueueTest, PriorityAssignToZpcUsesSucCommand)
{
    ASSERT_EQ(add_and_start(client_entry(priority_assign_request(END_DEVICE, ZPC_NODE_ID))), SL_STATUS_OK);
    EXPECT_EQ(api_calls, (std::vector<ApiRecord> {record_of(ApiCall::AssignPrioritySucReturnRoute, END_DEVICE, 0, PRIORITY_ROUTE)}));
}

TEST_F(ReturnRouteQueueTest, DeleteRequestUsesDeleteReturnRouteCommand)
{
    zwave_network_management_return_route_request_t request = {};
    request.operation                                       = ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE;
    request.node_id                                         = END_DEVICE;
    ASSERT_EQ(add_and_start(client_entry(request)), SL_STATUS_OK);
    EXPECT_EQ(api_calls, (std::vector<ApiRecord> {record_of(ApiCall::DeleteReturnRoute, END_DEVICE)}));
}

TEST_F(ReturnRouteQueueTest, DeleteSucRequestUsesDeleteSucReturnRouteCommand)
{
    zwave_network_management_return_route_request_t request = {};
    request.operation                                       = ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE_SUC;
    request.node_id                                         = END_DEVICE;
    ASSERT_EQ(add_and_start(client_entry(request)), SL_STATUS_OK);
    EXPECT_EQ(api_calls, (std::vector<ApiRecord> {record_of(ApiCall::DeleteSucReturnRoute, END_DEVICE)}));
}

// ZPC's own requests are the plain assign return route, as before.
TEST_F(ReturnRouteQueueTest, ZpcRequestUsesPlainAssignReturnRouteCommand)
{
    ASSERT_EQ(add_and_start(zpc_entry(END_DEVICE, ZPC_NODE_ID)), SL_STATUS_OK);
    EXPECT_EQ(api_calls, (std::vector<ApiRecord> {record_of(ApiCall::AssignReturnRoute, END_DEVICE, ZPC_NODE_ID)}));
}

// ZPC's own assignment replaces the return routes of the node, which is announced
// so that records of routes a client assigned earlier can be dropped.
TEST_F(ReturnRouteQueueTest, ZpcRequestAnnouncesThatItReplacesReturnRoutesOfTheNode)
{
    add_and_start(zpc_entry(END_DEVICE, ZPC_NODE_ID));
    EXPECT_EQ(nodes_changed_by_zpc, (std::vector<zwave_node_id_t> {END_DEVICE}));
}

// An assignment the Z-Wave API refused changed nothing on the node, so the
// records of its routes are kept.
TEST_F(ReturnRouteQueueTest, RefusedZpcRequestIsNotAnnouncedAsChangeByZpc)
{
    api_status = SL_STATUS_FAIL;

    add_and_start(zpc_entry(END_DEVICE, ZPC_NODE_ID));

    ASSERT_EQ(api_calls.size(), 1U);  // It was tried.
    EXPECT_TRUE(nodes_changed_by_zpc.empty());
}

// A client request is reported when it completes, it is not an own change of ZPC.
TEST_F(ReturnRouteQueueTest, ClientRequestsAreNotAnnouncedAsChangesByZpc)
{
    add_and_start(client_entry(priority_assign_request(END_DEVICE, OTHER_DESTINATION)));
    on_assign_return_route_complete(TX_STATUS_OK);
    EXPECT_TRUE(nodes_changed_by_zpc.empty());
}

// ---------------------------------------------------------------------------
// Completion reports
// ---------------------------------------------------------------------------

// The completed request is handed back as it was made, with the outcome.
TEST_F(ReturnRouteQueueTest, ClientRequestIsReportedAsSuccessWhenNodeAcknowledged)
{
    const auto request = priority_assign_request(END_DEVICE, OTHER_DESTINATION);
    add_and_start(client_entry(request));
    ASSERT_TRUE(completions.empty());  // Not before the Z-Wave API calls back.

    on_assign_return_route_complete(TX_STATUS_OK);

    ASSERT_EQ(completions.size(), 1U);
    EXPECT_EQ(completions[0].status, SL_STATUS_OK);
    EXPECT_EQ(completions[0].request.operation, ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY);
    EXPECT_EQ(completions[0].request.node_id, END_DEVICE);
    EXPECT_EQ(completions[0].request.destination_node_id, OTHER_DESTINATION);
    EXPECT_EQ(std::memcmp(completions[0].request.priority_route, PRIORITY_ROUTE, sizeof(PRIORITY_ROUTE)), 0);
}

// Any transmit status other than OK is a failure for the client.
TEST_F(ReturnRouteQueueTest, ClientRequestIsReportedAsFailureWhenNodeDidNotAcknowledge)
{
    add_and_start(client_entry(priority_assign_request(END_DEVICE, OTHER_DESTINATION)));
    on_assign_return_route_complete(TX_STATUS_NO_ACK);
    ASSERT_EQ(completions.size(), 1U);
    EXPECT_EQ(completions[0].status, SL_STATUS_FAIL);
}

// ZPC's own assignments are not client requests and are not reported.
TEST_F(ReturnRouteQueueTest, ZpcRequestIsNotReported)
{
    add_and_start(zpc_entry(END_DEVICE, ZPC_NODE_ID));
    on_assign_return_route_complete(TX_STATUS_OK);
    EXPECT_TRUE(completions.empty());
}

// When the Z-Wave API refuses a request, the client is told at once and the
// refusal does not stall the requests behind it.
TEST_F(ReturnRouteQueueTest, RefusedClientRequestsAreReportedAndDoNotStallTheQueue)
{
    api_status        = SL_STATUS_FAIL;
    const auto first  = client_entry(priority_assign_request(END_DEVICE, OTHER_DESTINATION));
    const auto second = client_entry(priority_assign_request(OTHER_END_DEVICE, OTHER_DESTINATION));
    zwave_network_management_return_route_add_to_queue(&first);
    zwave_network_management_return_route_add_to_queue(&second);

    EXPECT_EQ(zwave_network_management_return_route_assign_next(), SL_STATUS_IDLE);
    ASSERT_EQ(api_calls.size(), 2U);
    ASSERT_EQ(completions.size(), 2U);
    EXPECT_EQ(completions[0].status, SL_STATUS_FAIL);
    EXPECT_EQ(completions[0].request.node_id, END_DEVICE);
    EXPECT_EQ(completions[1].status, SL_STATUS_FAIL);
    EXPECT_EQ(completions[1].request.node_id, OTHER_END_DEVICE);
}

// ---------------------------------------------------------------------------
// Duplicates and capacity
// ---------------------------------------------------------------------------

// A client may send the same request twice. Both are sent, in order, and both
// are reported.
TEST_F(ReturnRouteQueueTest, DuplicateClientRequestsAreSentInOrderAndEachReported)
{
    const auto request = client_entry(priority_assign_request(END_DEVICE, OTHER_DESTINATION));
    ASSERT_EQ(zwave_network_management_return_route_add_to_queue(&request), SL_STATUS_OK);
    ASSERT_EQ(zwave_network_management_return_route_add_to_queue(&request), SL_STATUS_OK);
    zwave_network_management_return_route_assign_next();
    ASSERT_EQ(api_calls.size(), 1U) << "One at a time";

    on_assign_return_route_complete(TX_STATUS_OK);
    ASSERT_EQ(api_calls.size(), 2U);
    on_assign_return_route_complete(TX_STATUS_NO_ACK);

    ASSERT_EQ(completions.size(), 2U);
    EXPECT_EQ(completions[0].status, SL_STATUS_OK);
    EXPECT_EQ(completions[1].status, SL_STATUS_FAIL);
}

// ZPC's own duplicate requests are still dropped, to keep association flicker
// from causing repeated assignments.
TEST_F(ReturnRouteQueueTest, DuplicateZpcRequestIsDropped)
{
    const auto request = zpc_entry(END_DEVICE, ZPC_NODE_ID);
    ASSERT_EQ(zwave_network_management_return_route_add_to_queue(&request), SL_STATUS_OK);
    ASSERT_EQ(zwave_network_management_return_route_add_to_queue(&request), SL_STATUS_OK);
    zwave_network_management_return_route_assign_next();
    on_assign_return_route_complete(TX_STATUS_OK);
    EXPECT_EQ(api_calls.size(), 1U);
}

// ZPC's own assignment stays in its cooldown after it completes, which a client
// request for the same node and destination must not be blocked by.
TEST_F(ReturnRouteQueueTest, ClientRequestIsNotBlockedByZpcCooldown)
{
    add_and_start(zpc_entry(END_DEVICE, ZPC_NODE_ID));
    on_assign_return_route_complete(TX_STATUS_OK);
    api_calls.clear();

    add_and_start(client_entry(priority_assign_request(END_DEVICE, ZPC_NODE_ID)));
    EXPECT_EQ(api_calls, (std::vector<ApiRecord> {record_of(ApiCall::AssignPrioritySucReturnRoute, END_DEVICE, 0, PRIORITY_ROUTE)}));
}

// A finished client request frees its entry at once. Entries of finished ZPC
// assignments are kept for the cooldown, so they would run the queue out.
TEST_F(ReturnRouteQueueTest, FinishedClientRequestsDoNotFillTheQueue)
{
    for (int i = 0; i < 2 * ASSIGN_RETURN_ROUTE_QUEUE_SIZE; i++) {
        ASSERT_EQ(add_and_start(client_entry(priority_assign_request(END_DEVICE, OTHER_DESTINATION))), SL_STATUS_OK) << "request " << i;
        on_assign_return_route_complete(TX_STATUS_OK);
    }
    EXPECT_EQ(completions.size(), static_cast<size_t>(2 * ASSIGN_RETURN_ROUTE_QUEUE_SIZE));
}

// Without free entries the request is refused, and nothing is reported for it.
TEST_F(ReturnRouteQueueTest, FullQueueRefusesClientRequest)
{
    const auto request = client_entry(priority_assign_request(END_DEVICE, OTHER_DESTINATION));
    for (int i = 0; i < ASSIGN_RETURN_ROUTE_QUEUE_SIZE; i++) {
        ASSERT_EQ(zwave_network_management_return_route_add_to_queue(&request), SL_STATUS_OK) << "request " << i;
    }
    EXPECT_EQ(zwave_network_management_return_route_add_to_queue(&request), SL_STATUS_FULL);
    EXPECT_TRUE(completions.empty());
}

// ---------------------------------------------------------------------------
// Clearing the queue
// ---------------------------------------------------------------------------

// Whatever is dropped from the queue, waiting or already sent to the Z-Wave API,
// still gets its one report.
TEST_F(ReturnRouteQueueTest, ClearingQueueAbortsWaitingAndSentClientRequests)
{
    const auto in_progress = client_entry(priority_assign_request(END_DEVICE, OTHER_DESTINATION));
    const auto waiting     = client_entry(priority_assign_request(OTHER_END_DEVICE, OTHER_DESTINATION));
    zwave_network_management_return_route_add_to_queue(&in_progress);
    zwave_network_management_return_route_add_to_queue(&waiting);
    zwave_network_management_return_route_assign_next();  // Sends the first one.

    zwave_network_management_return_route_clear_queue();

    ASSERT_EQ(completions.size(), 2U);
    EXPECT_EQ(completions[0].status, SL_STATUS_ABORT);
    EXPECT_EQ(completions[1].status, SL_STATUS_ABORT);
    // The Z-Wave API may still call back for the one that was sent, which is ignored.
    on_assign_return_route_complete(TX_STATUS_OK);
    EXPECT_EQ(completions.size(), 2U);
}

// ZPC's own requests have no client to tell.
TEST_F(ReturnRouteQueueTest, ClearingQueueDoesNotReportZpcRequests)
{
    const auto request = zpc_entry(END_DEVICE, ZPC_NODE_ID);
    zwave_network_management_return_route_add_to_queue(&request);
    zwave_network_management_return_route_clear_queue();
    EXPECT_TRUE(completions.empty());
}

// ---------------------------------------------------------------------------
// State machine events and queue queries
// ---------------------------------------------------------------------------

// The state machine starts assigning when it hears about a new entry, and
// learns that it is done when the queue is empty.
TEST_F(ReturnRouteQueueTest, StateMachineIsToldWhenToStartAndWhenDone)
{
    add_and_start(client_entry(priority_assign_request(END_DEVICE, OTHER_DESTINATION)));
    EXPECT_EQ(count_events(NM_EV_ASSIGN_RETURN_ROUTE_START), 1);
    EXPECT_EQ(count_events(NM_EV_ASSIGN_RETURN_ROUTE_COMPLETED), 0);

    on_assign_return_route_complete(TX_STATUS_OK);
    EXPECT_EQ(count_events(NM_EV_ASSIGN_RETURN_ROUTE_COMPLETED), 1);
}

// The queue tells that frames are going to a node as long as its request is not done.
TEST_F(ReturnRouteQueueTest, NodeHasReturnRoutesToAssignUntilClientRequestCompletes)
{
    EXPECT_FALSE(we_have_return_routes_to_assign(END_DEVICE));
    add_and_start(client_entry(priority_assign_request(END_DEVICE, OTHER_DESTINATION)));
    EXPECT_TRUE(we_have_return_routes_to_assign(END_DEVICE));
    EXPECT_FALSE(we_have_return_routes_to_assign(OTHER_END_DEVICE));
    on_assign_return_route_complete(TX_STATUS_OK);
    EXPECT_FALSE(we_have_return_routes_to_assign(END_DEVICE));
}
