/******************************************************************************
 * # License
 * <b>Copyright 2026 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of the Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and governed by the
    10| * sections of the MSLA applicable to Source Code.
 *
 ******************************************************************************/

// What the priority routing MQTT commands do: validation, the Serial API calls
// they make, and the reports they give.

#include <gtest/gtest.h>

#include <array>
#include <cstring>
#include <deque>
#include <functional>
#include <set>
#include <vector>

#include <nlohmann/json.hpp>

#include "attribute_store.h"
#include "network_management_activity.hpp"
#include "network_manager_mocks.hpp"
#include "priority_routing_impl.hpp"
#include "zwapi_protocol_controller.h"
#include "zwave_network_management.h"

using namespace zwave_component;
using nlohmann::json;
using ::testing::_;
using ::testing::NiceMock;
using ::testing::Return;
using request_t = zwave_network_management_return_route_request_t;
using route_t   = std::array<uint8_t, ROUTECACHE_LINE_SIZE>;

namespace
{
    constexpr zwave_node_id_t ZPC_NODE_ID = 1;

    // Nodes of the network, one that is not, and one that is Long Range.
    constexpr zwave_node_id_t NODE_ID            = 5;
    constexpr zwave_node_id_t OTHER_NODE_ID      = 6;
    constexpr zwave_node_id_t UNKNOWN_NODE_ID    = 99;
    constexpr zwave_node_id_t LONG_RANGE_NODE_ID = 300;

    // Repeaters of the routes in the tests.
    constexpr uint8_t REPEATER_A = 2;
    constexpr uint8_t REPEATER_B = 3;

    // The values the chip knows for the speed of a route.
    constexpr uint8_t SPEED_9600 = ZW_PRIORITY_ROUTE_SPEED_9600;
    constexpr uint8_t SPEED_40K  = ZW_PRIORITY_ROUTE_SPEED_40K;
    constexpr uint8_t SPEED_100K = ZW_PRIORITY_ROUTE_SPEED_100K;
    constexpr uint8_t BEAM_FLAG  = 0x40;

    // The route type the chip answers when it holds no route for the node.
    constexpr uint8_t ROUTE_TYPE_NONE = 0;

    // What the fakes below answer, and what they were asked.
    std::set<zwave_node_id_t> nodes_in_network;
    bool chip_supports_priority_route;
    bool chip_supports_priority_return_route;

    sl_status_t set_status;
    sl_status_t get_status;
    sl_status_t clear_status;
    uint8_t answered_route_type;
    route_t answered_route;

    // Answers to the next Gets, in order, for the tests where the route changes
    // between them. Once they are used up, Get answers with the values above.
    struct get_answer {
            sl_status_t status;
            uint8_t route_type;
            route_t route;
    };
    std::deque<get_answer> next_get_answers;

    std::vector<std::pair<zwave_node_id_t, route_t>> set_calls;
    std::vector<zwave_node_id_t> get_calls;
    std::vector<zwave_node_id_t> clear_calls;

    sl_status_t submit_status;
    std::vector<request_t> submitted;

    std::vector<priority_return_route_record_t> records;
    zwave_network_management_activity_t activity;

    route_t route_of(std::vector<uint8_t> repeaters, uint8_t speed)
    {
        route_t route = {};
        std::copy(repeaters.begin(), repeaters.end(), route.begin());
        route[ROUTECACHE_LINE_CONF_INDEX] = speed;
        return route;
    }
}  // namespace

class PriorityRoutingTest : public ::testing::Test
{
    protected:
        void SetUp() override
        {
            // The mocks answer from the values below, which a test changes to make the chip or the stores answer differently.
            ON_CALL(network, own_node_id()).WillByDefault(Return(ZPC_NODE_ID));
            ON_CALL(network, current_activity()).WillByDefault([]() { return nm_activity_to_string(activity); });
            ON_CALL(network, supports_priority_route()).WillByDefault([]() { return chip_supports_priority_route; });
            ON_CALL(network, supports_priority_return_route()).WillByDefault([]() { return chip_supports_priority_return_route; });
            ON_CALL(network, set_priority_route(_, _)).WillByDefault([](zwave_node_id_t node_id, const priority_route_t &route) {
                set_calls.emplace_back(node_id, route);
                return set_status;
            });
            ON_CALL(network, get_priority_route(_, _, _)).WillByDefault([](zwave_node_id_t node_id, uint8_t &route_type, priority_route_t &route) {
                get_calls.push_back(node_id);
                get_answer answer = {get_status, answered_route_type, answered_route};
                if (!next_get_answers.empty()) {
                    answer = next_get_answers.front();
                    next_get_answers.pop_front();
                }
                if (answer.status == SL_STATUS_OK) {
                    route_type = answer.route_type;
                    route      = answer.route;
                }
                return answer.status;
            });
            ON_CALL(network, clear_priority_route(_)).WillByDefault([](zwave_node_id_t node_id) {
                clear_calls.push_back(node_id);
                return clear_status;
            });
            // Any valid node that is not ATTRIBUTE_STORE_INVALID_NODE stands for a node in the store.
            ON_CALL(store, node_id_node(_)).WillByDefault([](zwave_node_id_t node_id) { return nodes_in_network.count(node_id) != 0 ? static_cast<attribute_store_node_t>(1) : ATTRIBUTE_STORE_INVALID_NODE; });
            ON_CALL(requests, submit(_)).WillByDefault([](const request_t &request) {
                submitted.push_back(request);
                return submit_status;
            });
            ON_CALL(record_store, get(_)).WillByDefault([](zwave_node_id_t) { return records; });

            nodes_in_network                    = {NODE_ID, OTHER_NODE_ID};
            chip_supports_priority_route        = true;
            chip_supports_priority_return_route = true;
            set_status                          = SL_STATUS_OK;
            get_status                          = SL_STATUS_OK;
            clear_status                        = SL_STATUS_OK;
            answered_route_type                 = ZW_PRIORITY_ROUTE_APP_PR;
            answered_route                      = route_of({REPEATER_A, REPEATER_B}, SPEED_100K);
            next_get_answers.clear();
            set_calls.clear();
            get_calls.clear();
            clear_calls.clear();
            submit_status = SL_STATUS_OK;
            submitted.clear();
            records.clear();
            activity = ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_IDLE;
        }

        NiceMock<MockZwaveNetwork> network;
        NiceMock<MockAttributeStore> store;
        NiceMock<MockReturnRouteRequests> requests;
        NiceMock<MockPriorityReturnRouteRecords> record_store;
        PriorityRouting routing {network, store, requests, record_store};

        static std::string set_payload(const std::string &repeaters = "[2, 3]", const std::string &speed = "\"100k\"", const std::string &node_id = "5")
        {
            return "{\"node_id\": " + node_id + ", \"repeaters\": " + repeaters + ", \"speed\": " + speed + "}";
        }

        static std::string return_route_payload(const std::string &repeaters = "[4]", const std::string &speed = "\"40k\"", const std::string &extra = "")
        {
            return "{\"node_id\": 5, \"repeaters\": " + repeaters + ", \"speed\": " + speed + extra + "}";
        }

        static void expect_failure(const json &report, const std::string &reason)
        {
            EXPECT_EQ(json("fail"), report["status"]) << report.dump();
            EXPECT_EQ(json(reason), report["reason"]) << report.dump();
        }

        void expect_no_chip_call() const
        {
            EXPECT_TRUE(set_calls.empty());
            EXPECT_TRUE(get_calls.empty());
            EXPECT_TRUE(clear_calls.empty());
            EXPECT_TRUE(submitted.empty());
        }
};

///////////////////////////////////////////////////////////////////////////////
// PriorityRoute/Set
///////////////////////////////////////////////////////////////////////////////

// Set gives the chip the route as asked, and reports the route the chip stored.
TEST_F(PriorityRoutingTest, SetRouteStoresTheRouteAndReportsWhatTheChipHolds)
{
    const json report = routing.set_route(set_payload());

    EXPECT_EQ((json {{"status", "success"}, {"node_id", NODE_ID}, {"type", "application"}, {"repeaters", {REPEATER_A, REPEATER_B}}, {"speed", "100k"}}), report);
    ASSERT_EQ(1U, set_calls.size());
    EXPECT_EQ(NODE_ID, set_calls[0].first);
    EXPECT_EQ(route_of({REPEATER_A, REPEATER_B}, SPEED_100K), set_calls[0].second);
    // The route is read once before the Set and once after it.
    EXPECT_EQ((std::vector<zwave_node_id_t> {NODE_ID, NODE_ID}), get_calls);
    EXPECT_TRUE(clear_calls.empty());
}

// A direct route has no repeaters.
TEST_F(PriorityRoutingTest, SetDirectRouteHasNoRepeaters)
{
    answered_route = route_of({}, SPEED_9600);

    const json report = routing.set_route(set_payload("[]", "\"9.6k\""));

    EXPECT_EQ((json {{"status", "success"}, {"node_id", NODE_ID}, {"type", "application"}, {"repeaters", json::array()}, {"speed", "9.6k"}}), report);
    EXPECT_EQ(route_of({}, SPEED_9600), set_calls.at(0).second);
}

// The chip may change the speed, for example for FLiRS nodes. The report tells what it did, not what was asked.
TEST_F(PriorityRoutingTest, SetRouteReportsTheSpeedTheChipChose)
{
    answered_route = route_of({REPEATER_A, REPEATER_B}, SPEED_40K | BEAM_FLAG);

    const json report = routing.set_route(set_payload());

    EXPECT_EQ(json("success"), report["status"]);
    EXPECT_EQ(json("40k"), report["speed"]);
}

// A node ID may be a decimal or a hex string, like everywhere else in the MQTT API.
TEST_F(PriorityRoutingTest, SetRouteAcceptsNodeIdAsHexString)
{
    const json report = routing.set_route(set_payload("[2, 3]", "\"100k\"", "\"0x05\""));

    EXPECT_EQ(json("success"), report["status"]) << report.dump();
    EXPECT_EQ(NODE_ID, set_calls.at(0).first);
}

// A chip that answers with a route it learned instead of the application route did not take the route.
// The report says what the chip holds, and the route is released so that the chip learns routes again.
TEST_F(PriorityRoutingTest, SetRouteIsNotAppliedWhenChipAnswersAnotherRouteType)
{
    answered_route_type = ZW_PRIORITY_ROUTE_ZW_LWR;
    answered_route      = route_of({REPEATER_A, REPEATER_B}, SPEED_100K);

    const json report = routing.set_route(set_payload());

    expect_failure(report, "route_not_applied");
    EXPECT_EQ(NODE_ID, report["node_id"]);
    EXPECT_EQ(json("last_working"), report["type"]);
    EXPECT_EQ((json {REPEATER_A, REPEATER_B}), report["repeaters"]);
    EXPECT_EQ(std::vector<zwave_node_id_t> {NODE_ID}, clear_calls);
}

// A chip that stores other repeaters than the ones asked did not take the route either.
// The node had no application route before, so the route is cleared, and the report
// tells what the chip holds after the clear.
TEST_F(PriorityRoutingTest, SetRouteIsNotAppliedWhenChipHoldsOtherRepeaters)
{
    // Before the Set: no route. Read back: an application route with other repeaters.
    next_get_answers = {{SL_STATUS_OK, ROUTE_TYPE_NONE, route_of({}, 0)}, {SL_STATUS_OK, ZW_PRIORITY_ROUTE_APP_PR, route_of({REPEATER_A}, SPEED_100K)}};
    // After the clear: the route the chip learned.
    answered_route_type = ZW_PRIORITY_ROUTE_ZW_LWR;
    answered_route      = route_of({REPEATER_A}, SPEED_100K);

    const json report = routing.set_route(set_payload());

    expect_failure(report, "route_not_applied");
    EXPECT_EQ(json("last_working"), report["type"]);
    EXPECT_EQ((json {REPEATER_A}), report["repeaters"]);
    EXPECT_EQ(std::vector<zwave_node_id_t> {NODE_ID}, clear_calls);
    EXPECT_EQ(1U, set_calls.size()) << "Nothing is restored for a node that had no application route";
}

// A node that had an application route keeps it when the chip does not take the
// new one: the previous route is set again instead of being cleared.
TEST_F(PriorityRoutingTest, SetRouteRestoresPreviousApplicationRouteWhenNotApplied)
{
    // The node's application route goes through repeater A at 40k, with a beam flag the chip added.
    const route_t previous = route_of({REPEATER_A}, SPEED_40K | BEAM_FLAG);
    // Before the Set and read back: the chip still holds the previous route.
    next_get_answers = {{SL_STATUS_OK, ZW_PRIORITY_ROUTE_APP_PR, previous}, {SL_STATUS_OK, ZW_PRIORITY_ROUTE_APP_PR, previous}};
    // After the restore: the previous route again.
    answered_route = previous;

    const json report = routing.set_route(set_payload());

    // The second Set restores the previous route, with the speed only: the chip adds its flags again.
    ASSERT_EQ(2U, set_calls.size());
    EXPECT_EQ(route_of({REPEATER_A}, SPEED_40K), set_calls[1].second);
    EXPECT_TRUE(clear_calls.empty());

    // The report tells the route the chip holds after the restore.
    expect_failure(report, "route_not_applied");
    EXPECT_EQ(json("application"), report["type"]);
    EXPECT_EQ((json {REPEATER_A}), report["repeaters"]);
    EXPECT_EQ(json("40k"), report["speed"]);
}

// A route that could not be read before the Set is not restored: the route is cleared.
TEST_F(PriorityRoutingTest, SetRouteClearsWhenRouteBeforeSetCannotBeRead)
{
    // Before the Set: the read fails. Read back and after the clear: a learned route.
    next_get_answers    = {{SL_STATUS_FAIL, ROUTE_TYPE_NONE, route_of({}, 0)}};
    answered_route_type = ZW_PRIORITY_ROUTE_ZW_LWR;

    expect_failure(routing.set_route(set_payload()), "route_not_applied");
    EXPECT_EQ(std::vector<zwave_node_id_t> {NODE_ID}, clear_calls);
    EXPECT_EQ(1U, set_calls.size());
}

// If the route cannot be read after the clear, the report does not claim a route.
TEST_F(PriorityRoutingTest, SetRouteNotAppliedReportHasNoRouteWhenReadAfterClearFails)
{
    // Before the Set: no route. Read back: a learned route. After the clear: the read fails.
    next_get_answers = {{SL_STATUS_OK, ROUTE_TYPE_NONE, route_of({}, 0)}, {SL_STATUS_OK, ZW_PRIORITY_ROUTE_ZW_LWR, route_of({REPEATER_A}, SPEED_100K)}};
    get_status       = SL_STATUS_FAIL;

    const json report = routing.set_route(set_payload());

    expect_failure(report, "route_not_applied");
    EXPECT_FALSE(report.contains("type"));
    EXPECT_FALSE(report.contains("repeaters"));
    EXPECT_FALSE(report.contains("speed"));
}

// When the chip holds no route at all, the report says so without repeaters or a speed.
TEST_F(PriorityRoutingTest, SetRouteIsNotAppliedWhenChipHoldsNoRoute)
{
    answered_route_type = 0;
    answered_route      = route_of({}, 0);

    const json report = routing.set_route(set_payload());

    expect_failure(report, "route_not_applied");
    EXPECT_EQ(json("none"), report["type"]);
    EXPECT_FALSE(report.contains("repeaters"));
    EXPECT_FALSE(report.contains("speed"));
}

// If the chip refuses the Set, nothing is read back or cleared.
TEST_F(PriorityRoutingTest, SetRouteReportsOperationFailedWhenChipRefusesIt)
{
    set_status = SL_STATUS_FAIL;

    const json report = routing.set_route(set_payload());

    expect_failure(report, "operation_failed");
    EXPECT_EQ(NODE_ID, report["node_id"]);
    EXPECT_EQ(std::vector<zwave_node_id_t> {NODE_ID}, get_calls) << "Only the route before the Set is read";
    EXPECT_TRUE(clear_calls.empty());
}

// A chip that does not answer in time is a timeout.
TEST_F(PriorityRoutingTest, SetRouteReportsTimeoutWhenChipDoesNotAnswer)
{
    set_status = SL_STATUS_TIMEOUT;

    expect_failure(routing.set_route(set_payload()), "timeout");
}

// A controller in 16-bit node ID mode never tells the result of Set. The route read back decides,
// so a route the chip holds is a success. This is what happens on hardware.
TEST_F(PriorityRoutingTest, SetRouteSucceedsWhenChipTellsNoResultButHoldsTheRoute)
{
    set_status = SL_STATUS_NOT_AVAILABLE;

    const json report = routing.set_route(set_payload());

    EXPECT_EQ((json {{"status", "success"}, {"node_id", NODE_ID}, {"type", "application"}, {"repeaters", {REPEATER_A, REPEATER_B}}, {"speed", "100k"}}), report);
    // The route is read once before the Set and once after it.
    EXPECT_EQ((std::vector<zwave_node_id_t> {NODE_ID, NODE_ID}), get_calls);
}

// Without a result from the chip, a route that is not there after Set is still a refused one.
TEST_F(PriorityRoutingTest, SetRouteIsNotAppliedWhenChipTellsNoResultAndHoldsAnotherRoute)
{
    set_status          = SL_STATUS_NOT_AVAILABLE;
    answered_route_type = ZW_PRIORITY_ROUTE_ZW_LWR;

    expect_failure(routing.set_route(set_payload()), "route_not_applied");
    EXPECT_EQ(std::vector<zwave_node_id_t> {NODE_ID}, clear_calls);
}

// If the read back fails, the report does not claim the route was stored.
TEST_F(PriorityRoutingTest, SetRouteReportsFailureWhenReadBackFails)
{
    get_status = SL_STATUS_FAIL;

    expect_failure(routing.set_route(set_payload()), "operation_failed");
}

// Payloads that cannot be a route are refused before the chip is touched.
TEST_F(PriorityRoutingTest, SetRouteRefusesInvalidPayloads)
{
    const std::vector<std::string> payloads = {
      "not json",
      "[1, 2]",
      "{}",
      "{\"repeaters\": [], \"speed\": \"100k\"}",                         // no node_id
      "{\"node_id\": 5, \"speed\": \"100k\"}",                            // no repeaters
      "{\"node_id\": 5, \"repeaters\": []}",                              // no speed
      "{\"node_id\": \"five\", \"repeaters\": [], \"speed\": \"100k\"}",  // node_id is not a number
      set_payload("\"2\""),                                               // repeaters is not an array
      set_payload("[2, 3, 4, 5, 6]"),                                     // more than four repeaters
      set_payload("[0]"),                                                 // 0 is not a node
      set_payload("[2, \"x\"]"),                                          // repeater is not a number
      set_payload("[300]"),                                               // a Long Range node cannot repeat
      set_payload("[5]"),                                                 // the node cannot repeat to itself
      set_payload("[1]"),                                                 // ZPC is the other end of the route
      set_payload("[2, 3]", "\"fast\""),                                  // not a speed
      set_payload("[2, 3]", "100"),                                       // speed is not a string
      set_payload("[2, 3]", "\"100k\"", "0"),                             // node 0
      set_payload("[2, 3]", "\"100k\"", "1"),                             // ZPC itself
      set_payload("[2, 3]", "\"100k\"", "233"),                           // between the classic and Long Range ranges
    };

    for (const auto &payload: payloads) {
        expect_failure(routing.set_route(payload), "invalid_parameter");
    }
    expect_no_chip_call();
}

// The node ID is in the failure report once it was read, and not before.
TEST_F(PriorityRoutingTest, FailureReportHasNodeIdOnlyWhenPayloadHadOne)
{
    EXPECT_FALSE(routing.set_route("{\"repeaters\": [], \"speed\": \"100k\"}").contains("node_id"));
    EXPECT_EQ(NODE_ID, routing.set_route(set_payload("[2, 3, 4, 5, 6]"))["node_id"]);
}

// A node that is not in the network has no route to set.
TEST_F(PriorityRoutingTest, SetRouteRefusesUnknownNode)
{
    const json report = routing.set_route(set_payload("[2, 3]", "\"100k\"", std::to_string(UNKNOWN_NODE_ID)));

    expect_failure(report, "node_not_found");
    EXPECT_EQ(UNKNOWN_NODE_ID, report["node_id"]);
    expect_no_chip_call();
}

// Long Range nodes have no repeaters, so routes do not apply to them.
TEST_F(PriorityRoutingTest, SetRouteRefusesLongRangeNode)
{
    expect_failure(routing.set_route(set_payload("[]", "\"100k\"", std::to_string(LONG_RANGE_NODE_ID))), "not_supported");
    expect_no_chip_call();
}

// A chip without the priority route commands cannot do it.
TEST_F(PriorityRoutingTest, SetRouteRefusedWhenChipLacksPriorityRoute)
{
    chip_supports_priority_route = false;

    expect_failure(routing.set_route(set_payload()), "not_supported");
    expect_no_chip_call();
}

///////////////////////////////////////////////////////////////////////////////
// PriorityRoute/Get
///////////////////////////////////////////////////////////////////////////////

// Get tells which kind of route the chip holds.
TEST_F(PriorityRoutingTest, GetRouteReportsEveryRouteType)
{
    const std::vector<std::pair<uint8_t, std::string>> types = {
      {ZW_PRIORITY_ROUTE_APP_PR, "application"},
      {ZW_PRIORITY_ROUTE_ZW_LWR, "last_working"},
      {ZW_PRIORITY_ROUTE_ZW_NLWR, "next_to_last_working"},
    };

    for (const auto &[route_type, text]: types) {
        answered_route_type = route_type;
        answered_route      = route_of({REPEATER_A}, SPEED_40K);

        const json report = routing.get_route("{\"node_id\": 5}");

        EXPECT_EQ((json {{"status", "success"}, {"node_id", NODE_ID}, {"type", text}, {"repeaters", {REPEATER_A}}, {"speed", "40k"}}), report);
    }
}

// A node with no route has nothing else to report.
TEST_F(PriorityRoutingTest, GetRouteReportsNoneWithoutRoute)
{
    answered_route_type = 0;

    EXPECT_EQ((json {{"status", "success"}, {"node_id", NODE_ID}, {"type", "none"}}), routing.get_route("{\"node_id\": 5}"));
}

// Flags the chip adds to the speed are not part of the speed.
TEST_F(PriorityRoutingTest, GetRouteReportsOnlyTheSpeedWithoutFlags)
{
    answered_route = route_of({}, SPEED_40K | BEAM_FLAG);

    EXPECT_EQ(json("40k"), routing.get_route("{\"node_id\": 5}")["speed"]);
}

// A route type this API does not know is the chip misbehaving.
TEST_F(PriorityRoutingTest, GetRouteReportsFailureForUnknownRouteType)
{
    answered_route_type = 0x55;

    expect_failure(routing.get_route("{\"node_id\": 5}"), "operation_failed");
}

// A failing chip is reported with its reason.
TEST_F(PriorityRoutingTest, GetRouteReportsChipFailure)
{
    get_status = SL_STATUS_TIMEOUT;

    expect_failure(routing.get_route("{\"node_id\": 5}"), "timeout");
}

// Get refuses what Set refuses.
TEST_F(PriorityRoutingTest, GetRouteRefusesBadRequests)
{
    expect_failure(routing.get_route("{}"), "invalid_parameter");
    expect_failure(routing.get_route("{\"node_id\": 1}"), "invalid_parameter");
    expect_failure(routing.get_route("{\"node_id\": 99}"), "node_not_found");
    expect_failure(routing.get_route("{\"node_id\": 300}"), "not_supported");
    chip_supports_priority_route = false;
    expect_failure(routing.get_route("{\"node_id\": 5}"), "not_supported");
    expect_no_chip_call();
}

///////////////////////////////////////////////////////////////////////////////
// PriorityRoute/Clear
///////////////////////////////////////////////////////////////////////////////

// Clear releases the application route of the node.
TEST_F(PriorityRoutingTest, ClearRouteReleasesTheRoute)
{
    EXPECT_EQ((json {{"status", "success"}, {"node_id", NODE_ID}}), routing.clear_route("{\"node_id\": 5}"));
    EXPECT_EQ(std::vector<zwave_node_id_t> {NODE_ID}, clear_calls);
}

// A chip that fails to clear is reported.
TEST_F(PriorityRoutingTest, ClearRouteReportsChipFailure)
{
    clear_status = SL_STATUS_FAIL;

    expect_failure(routing.clear_route("{\"node_id\": 5}"), "operation_failed");
}

// A controller in 16-bit node ID mode never tells the result of Clear. The route is gone
// if the chip does not hold the application route afterwards.
TEST_F(PriorityRoutingTest, ClearRouteSucceedsWhenChipTellsNoResultAndRouteIsGone)
{
    clear_status        = SL_STATUS_NOT_AVAILABLE;
    answered_route_type = ZW_PRIORITY_ROUTE_ZW_LWR;

    EXPECT_EQ((json {{"status", "success"}, {"node_id", NODE_ID}}), routing.clear_route("{\"node_id\": 5}"));
    EXPECT_EQ(std::vector<zwave_node_id_t> {NODE_ID}, clear_calls);
    EXPECT_EQ(std::vector<zwave_node_id_t> {NODE_ID}, get_calls);
}

// If the chip still holds the application route after Clear, Clear did not work.
TEST_F(PriorityRoutingTest, ClearRouteFailsWhenChipTellsNoResultAndRouteIsStillThere)
{
    clear_status        = SL_STATUS_NOT_AVAILABLE;
    answered_route_type = ZW_PRIORITY_ROUTE_APP_PR;

    expect_failure(routing.clear_route("{\"node_id\": 5}"), "operation_failed");
}

// If the route cannot be read back either, the failure of that is reported.
TEST_F(PriorityRoutingTest, ClearRouteReportsReadBackFailureWhenChipTellsNoResult)
{
    clear_status = SL_STATUS_NOT_AVAILABLE;
    get_status   = SL_STATUS_FAIL;

    expect_failure(routing.clear_route("{\"node_id\": 5}"), "operation_failed");
}

// A chip that tells its result needs no read back.
TEST_F(PriorityRoutingTest, ClearRouteReadsNothingBackWhenChipTellsResult)
{
    routing.clear_route("{\"node_id\": 5}");

    EXPECT_TRUE(get_calls.empty());
}

// Clear refuses what Set refuses.
TEST_F(PriorityRoutingTest, ClearRouteRefusesBadRequests)
{
    expect_failure(routing.clear_route("{}"), "invalid_parameter");
    expect_failure(routing.clear_route("{\"node_id\": 99}"), "node_not_found");
    expect_failure(routing.clear_route("{\"node_id\": 300}"), "not_supported");
    chip_supports_priority_route = false;
    expect_failure(routing.clear_route("{\"node_id\": 5}"), "not_supported");
    expect_no_chip_call();
}

///////////////////////////////////////////////////////////////////////////////
// PriorityReturnRoute/Set
///////////////////////////////////////////////////////////////////////////////

// Without a destination, the route leads to ZPC, which is the SUC. An accepted request has no report yet.
TEST_F(PriorityRoutingTest, SetReturnRouteDefaultsToZpcAsDestination)
{
    const auto refusal = routing.set_return_route(return_route_payload());

    EXPECT_FALSE(refusal.has_value());
    ASSERT_EQ(1U, submitted.size());
    EXPECT_EQ(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY, submitted[0].operation);
    EXPECT_EQ(NODE_ID, submitted[0].node_id);
    EXPECT_EQ(ZPC_NODE_ID, submitted[0].destination_node_id);
    const route_t expected = route_of({4}, SPEED_40K);
    EXPECT_EQ(0, std::memcmp(expected.data(), submitted[0].priority_route, expected.size()));
}

// The destination can be another node of the network.
TEST_F(PriorityRoutingTest, SetReturnRouteAcceptsAnotherDestination)
{
    EXPECT_FALSE(routing.set_return_route(return_route_payload("[]", "\"9.6k\"", ", \"destination_node_id\": 6")).has_value());

    ASSERT_EQ(1U, submitted.size());
    EXPECT_EQ(OTHER_NODE_ID, submitted[0].destination_node_id);
    EXPECT_EQ(SPEED_9600, submitted[0].priority_route[ROUTECACHE_LINE_CONF_INDEX]);
}

// ZPC is a valid destination even when given by its node ID.
TEST_F(PriorityRoutingTest, SetReturnRouteAcceptsZpcAsExplicitDestination)
{
    EXPECT_FALSE(routing.set_return_route(return_route_payload("[4]", "\"40k\"", ", \"destination_node_id\": 1")).has_value());

    EXPECT_EQ(ZPC_NODE_ID, submitted.at(0).destination_node_id);
}

// Destinations that cannot be reached by a return route are refused.
TEST_F(PriorityRoutingTest, SetReturnRouteRefusesBadDestinations)
{
    // The node cannot send to itself.
    expect_failure(*routing.set_return_route(return_route_payload("[4]", "\"40k\"", ", \"destination_node_id\": 5")), "invalid_parameter");
    expect_failure(*routing.set_return_route(return_route_payload("[4]", "\"40k\"", ", \"destination_node_id\": 0")), "invalid_parameter");
    expect_failure(*routing.set_return_route(return_route_payload("[4]", "\"40k\"", ", \"destination_node_id\": \"x\"")), "invalid_parameter");
    expect_failure(*routing.set_return_route(return_route_payload("[4]", "\"40k\"", ", \"destination_node_id\": 300")), "not_supported");
    // A destination that is not in the network
    expect_failure(*routing.set_return_route(return_route_payload("[4]", "\"40k\"", ", \"destination_node_id\": 99")), "node_not_found");
    // The destination cannot be one of the repeaters
    expect_failure(*routing.set_return_route(return_route_payload("[6]", "\"40k\"", ", \"destination_node_id\": 6")), "invalid_parameter");
    expect_no_chip_call();
}

// Payloads that cannot be a return route are refused before anything is queued.
TEST_F(PriorityRoutingTest, SetReturnRouteRefusesInvalidPayloads)
{
    const std::vector<std::string> payloads = {
      "not json",
      "{}",
      "{\"repeaters\": [], \"speed\": \"40k\"}",
      return_route_payload("[2, 3, 4, 5, 6]"),
      return_route_payload("[5]"),  // the node cannot repeat to itself
      return_route_payload("[1]"),  // ZPC is the destination
      return_route_payload("[4]", "\"fast\""),
    };

    for (const auto &payload: payloads) {
        expect_failure(*routing.set_return_route(payload), "invalid_parameter");
    }
    EXPECT_TRUE(submitted.empty());
}

// Unknown nodes, the controller itself and Long Range nodes cannot get a return route.
TEST_F(PriorityRoutingTest, SetReturnRouteRefusesNodesThatCannotGetOne)
{
    expect_failure(*routing.set_return_route("{\"node_id\": 99, \"repeaters\": [], \"speed\": \"40k\"}"), "node_not_found");
    expect_failure(*routing.set_return_route("{\"node_id\": 1, \"repeaters\": [], \"speed\": \"40k\"}"), "invalid_parameter");
    expect_failure(*routing.set_return_route("{\"node_id\": 300, \"repeaters\": [], \"speed\": \"40k\"}"), "not_supported");
    EXPECT_TRUE(submitted.empty());
}

// A chip without the priority return route commands cannot do it.
TEST_F(PriorityRoutingTest, SetReturnRouteRefusedWhenChipLacksPriorityReturnRoute)
{
    chip_supports_priority_return_route = false;

    expect_failure(*routing.set_return_route(return_route_payload()), "not_supported");
    EXPECT_TRUE(submitted.empty());
}

// What the layer that queues the request says is what the client gets.
TEST_F(PriorityRoutingTest, SetReturnRouteReportsRefusalOfTheQueue)
{
    submit_status = SL_STATUS_NOT_FOUND;
    expect_failure(*routing.set_return_route(return_route_payload()), "node_not_found");

    submit_status   = SL_STATUS_BUSY;
    activity        = ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_INCLUSION_ONGOING;
    const json busy = *routing.set_return_route(return_route_payload());
    expect_failure(busy, "busy");
    EXPECT_EQ(json("inclusion"), busy["activity"]);
    EXPECT_EQ(NODE_ID, busy["node_id"]);

    submit_status = SL_STATUS_FULL;
    expect_failure(*routing.set_return_route(return_route_payload()), "operation_failed");
}

///////////////////////////////////////////////////////////////////////////////
// ReturnRoute/Delete and DeleteSuc
///////////////////////////////////////////////////////////////////////////////

// Delete queues the deletion of the return routes of the node, which has no report until it is done.
TEST_F(PriorityRoutingTest, DeleteReturnRoutesQueuesTheDeletion)
{
    EXPECT_FALSE(routing.delete_return_routes("{\"node_id\": 5}").has_value());

    ASSERT_EQ(1U, submitted.size());
    EXPECT_EQ(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE, submitted[0].operation);
    EXPECT_EQ(NODE_ID, submitted[0].node_id);
}

// DeleteSuc queues the deletion of the return route to the SUC.
TEST_F(PriorityRoutingTest, DeleteSucReturnRouteQueuesTheDeletion)
{
    EXPECT_FALSE(routing.delete_suc_return_route("{\"node_id\": 5}").has_value());

    ASSERT_EQ(1U, submitted.size());
    EXPECT_EQ(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE_SUC, submitted[0].operation);
    EXPECT_EQ(NODE_ID, submitted[0].node_id);
}

// Both deletions refuse what the others refuse.
TEST_F(PriorityRoutingTest, DeleteRefusesBadRequests)
{
    const auto delete_all_routes = [this](const std::string &message) {
        return routing.delete_return_routes(message);
    };
    const auto delete_suc_route = [this](const std::string &message) {
        return routing.delete_suc_return_route(message);
    };
    for (const auto &command: {std::function<std::optional<json>(const std::string &)>(delete_all_routes), std::function<std::optional<json>(const std::string &)>(delete_suc_route)}) {
        expect_failure(*command("not json"), "invalid_parameter");
        expect_failure(*command("{}"), "invalid_parameter");
        expect_failure(*command("{\"node_id\": 1}"), "invalid_parameter");
        expect_failure(*command("{\"node_id\": 99}"), "node_not_found");
        expect_failure(*command("{\"node_id\": 300}"), "not_supported");

        submit_status = SL_STATUS_BUSY;
        expect_failure(*command("{\"node_id\": 5}"), "busy");
        submit_status = SL_STATUS_OK;
    }
    // The only deletions queued are the two that were refused by the queue itself.
    EXPECT_EQ(2U, submitted.size());
}

///////////////////////////////////////////////////////////////////////////////
// PriorityReturnRoute/Get
///////////////////////////////////////////////////////////////////////////////

// Get tells what ZPC assigned, which is empty when it assigned nothing.
TEST_F(PriorityRoutingTest, GetReturnRouteReportsEmptyRoutesWithoutRecord)
{
    EXPECT_EQ((json {{"status", "success"}, {"node_id", NODE_ID}, {"source", "zpc_record"}, {"routes", json::array()}}), routing.get_return_route("{\"node_id\": 5}"));
}

// Every record of the node is a route of the report.
TEST_F(PriorityRoutingTest, GetReturnRouteReportsTheRecords)
{
    priority_return_route_record_t to_suc = {};
    to_suc.destination_node_id            = ZPC_NODE_ID;
    std::memcpy(to_suc.priority_route, route_of({4}, SPEED_40K).data(), ROUTECACHE_LINE_SIZE);
    priority_return_route_record_t to_other = {};
    to_other.destination_node_id            = OTHER_NODE_ID;
    std::memcpy(to_other.priority_route, route_of({}, SPEED_9600).data(), ROUTECACHE_LINE_SIZE);
    records = {to_suc, to_other};

    const json report = routing.get_return_route("{\"node_id\": 5}");

    EXPECT_EQ((json::array({{{"destination_node_id", ZPC_NODE_ID}, {"repeaters", {4}}, {"speed", "40k"}}, {{"destination_node_id", OTHER_NODE_ID}, {"repeaters", json::array()}, {"speed", "9.6k"}}})), report["routes"]);
}

// Get refuses what the others refuse.
TEST_F(PriorityRoutingTest, GetReturnRouteRefusesBadRequests)
{
    expect_failure(routing.get_return_route("{}"), "invalid_parameter");
    expect_failure(routing.get_return_route("{\"node_id\": 1}"), "invalid_parameter");
    expect_failure(routing.get_return_route("{\"node_id\": 99}"), "node_not_found");
    expect_failure(routing.get_return_route("{\"node_id\": 300}"), "not_supported");
}

///////////////////////////////////////////////////////////////////////////////
// Reports that come later
///////////////////////////////////////////////////////////////////////////////

static request_t request_for_report(zwave_network_management_return_route_operation_t operation)
{
    request_t request           = {};
    request.operation           = operation;
    request.node_id             = NODE_ID;
    request.destination_node_id = ZPC_NODE_ID;
    std::memcpy(request.priority_route, route_of({4}, SPEED_40K).data(), sizeof(request.priority_route));
    return request;
}

// A finished assignment reports the route that now is on the device.
TEST_F(PriorityRoutingTest, CompletedAssignReportsTheRoute)
{
    const json report = routing.return_route_completion_report(request_for_report(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY), SL_STATUS_OK);

    EXPECT_EQ((json {{"status", "success"}, {"node_id", NODE_ID}, {"destination_node_id", ZPC_NODE_ID}, {"repeaters", {4}}, {"speed", "40k"}}), report);
}

// A finished deletion only says that it is done.
TEST_F(PriorityRoutingTest, CompletedDeleteReportsSuccess)
{
    const json expected = {{"status", "success"}, {"node_id", NODE_ID}};

    EXPECT_EQ(expected, routing.return_route_completion_report(request_for_report(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE), SL_STATUS_OK));
    EXPECT_EQ(expected, routing.return_route_completion_report(request_for_report(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE_SUC), SL_STATUS_OK));
}

// A request that did not succeed, or was dropped, is an operation failure.
TEST_F(PriorityRoutingTest, UnsuccessfulCompletionReportsOperationFailed)
{
    for (const sl_status_t status: {SL_STATUS_FAIL, SL_STATUS_ABORT}) {
        const json report = routing.return_route_completion_report(request_for_report(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY), status);

        expect_failure(report, "operation_failed");
        EXPECT_EQ(NODE_ID, report["node_id"]);
        EXPECT_FALSE(report.contains("repeaters"));
    }
}

// Each way a held request is given up on has its own reason.
TEST_F(PriorityRoutingTest, HeldRequestFailuresHaveTheirOwnReason)
{
    const request_t request = request_for_report(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY);

    expect_failure(routing.return_route_failure_report(request, return_route_request_failure_t::superseded), "superseded");
    expect_failure(routing.return_route_failure_report(request, return_route_request_failure_t::timeout), "timeout");
    expect_failure(routing.return_route_failure_report(request, return_route_request_failure_t::node_removed), "node_not_found");
    expect_failure(routing.return_route_failure_report(request, return_route_request_failure_t::operation_failed), "operation_failed");

    activity        = ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_EXCLUSION_ONGOING;
    const json busy = routing.return_route_failure_report(request, return_route_request_failure_t::busy);
    expect_failure(busy, "busy");
    EXPECT_EQ(json("exclusion"), busy["activity"]);
    EXPECT_EQ(NODE_ID, busy["node_id"]);
}

///////////////////////////////////////////////////////////////////////////////
// Answers of the attribute store and of the record
///////////////////////////////////////////////////////////////////////////////

// A node that the attribute store does not know is refused before the chip is asked anything.
TEST_F(PriorityRoutingTest, NodeThatTheAttributeStoreDoesNotKnowIsRefusedBeforeTheChipIsAsked)
{
    EXPECT_CALL(store, node_id_node(NODE_ID)).WillOnce(Return(ATTRIBUTE_STORE_INVALID_NODE));
    EXPECT_CALL(network, set_priority_route(_, _)).Times(0);
    EXPECT_CALL(network, get_priority_route(_, _, _)).Times(0);

    const json report = routing.set_route(set_payload());

    expect_failure(report, "node_not_found");
    EXPECT_EQ(json(NODE_ID), report["node_id"]);
}

// The routes listed are the record of the node that was asked about.
TEST_F(PriorityRoutingTest, ReturnRouteGetAsksTheRecordOfTheRequestedNode)
{
    EXPECT_CALL(record_store, get(NODE_ID)).WillOnce(Return(std::vector<priority_return_route_record_t> {}));

    const json report = routing.get_return_route("{\"node_id\": 5}");

    EXPECT_EQ(json("success"), report["status"]);
    EXPECT_TRUE(report["routes"].empty());
}
