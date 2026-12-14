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

// Serial API wrappers for priority routes (0x92, 0x93) and for assigning or
// deleting return routes (0x46, 0x47, 0x4F, 0x51, 0x55, 0x58).

#include "zwapi_protocol_controller.h"
#include "zwapi_protocol_basis.h"
#include "zwapi_internal.h"
#include "zwapi_func_ids.h"
#include "zwapi_session.h"
#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <set>
#include <vector>

namespace
{
    // What the wrapper under test sent to the (faked) Serial API session.
    uint8_t sent_command = 0;
    std::vector<uint8_t> sent_payload;
    unsigned sent_count = 0;

    // What the fake session answers. Session responses carry the LEN/TYPE/FUNC_ID
    // header before the data, see IDX_DATA.
    std::vector<uint8_t> response;
    sl_status_t transport_status              = SL_STATUS_OK;
    zwave_node_id_basetype_t node_id_basetype = NODEID_8BITS;

    // Serial API functions the fake chip advertises.
    std::set<uint8_t> supported_functions;

    // Route bytes: four repeaters followed by the speed, see ROUTECACHE_LINE_SIZE.
    using Route                       = std::array<uint8_t, ROUTECACHE_LINE_SIZE>;
    constexpr Route ROUTE_VIA_2_AND_3 = {2, 3, 0, 0, ZW_PRIORITY_ROUTE_SPEED_40K};
    // A direct route starts with repeater 0, as the Serial API documents.
    constexpr Route ROUTE_DIRECT = {0, 0, 0, 0, ZW_PRIORITY_ROUTE_SPEED_100K};

    constexpr uint8_t RETURN_VALUE_TRUE  = ZW_COMMAND_RETURN_VALUE_TRUE;
    constexpr uint8_t RETURN_VALUE_FALSE = 0;
    constexpr uint8_t COMPLETION_FUNC_ID = 0x03;  // funcID the wrappers send when a callback is given.
    constexpr uint8_t NO_COMPLETION      = 0;     // funcID the wrappers send without a callback.
    constexpr uint8_t SENTINEL           = 0x7f;  // Output that must stay untouched on failure.
    constexpr uint8_t TX_STATUS_OK       = 0x00;
    constexpr uint8_t TX_STATUS_NO_ACK   = 0x01;

    // 8-bit node ID, and a 16-bit one with a non-zero MSB so byte order shows.
    constexpr zwave_node_id_t NODE_8BIT  = 5;
    constexpr zwave_node_id_t DEST_8BIT  = 1;
    constexpr zwave_node_id_t NODE_16BIT = 0x0105;
    constexpr zwave_node_id_t DEST_16BIT = 0x0102;
    constexpr uint8_t NODE_16BIT_MSB     = 0x01;
    constexpr uint8_t NODE_16BIT_LSB     = 0x05;
    constexpr uint8_t DEST_16BIT_LSB     = 0x02;

    // Records the status passed to a return route completion handler.
    int callback_status;
    unsigned callback_count;

    void completion_handler(uint8_t status)
    {
        callback_status = status;
        callback_count++;
    }

    class ReturnRoutesTest : public ::testing::Test
    {
        protected:
            void SetUp() override
            {
                sent_command = 0;
                sent_payload.clear();
                sent_count = 0;
                response.clear();
                transport_status = SL_STATUS_OK;
                node_id_basetype = NODEID_8BITS;
                supported_functions.clear();
                callback_status = -1;
                callback_count  = 0;
                zwave_api_protocol_init_callbacks();
            }

            static void answer(std::initializer_list<uint8_t> data)
            {
                response.assign(IDX_DATA, 0);
                response.insert(response.end(), data);
            }

            // Frames the chip sends when a return route operation completes:
            // funcID of the request, then the transmit status.
            static void dispatch_completion(uint8_t function, uint8_t status)
            {
                std::array<uint8_t, IDX_DATA + 2> frame {0};
                frame[IDX_LEN]      = frame.size();
                frame[IDX_TYPE]     = FRAME_TYPE_REQUEST;
                frame[IDX_CMD]      = function;
                frame[IDX_DATA]     = COMPLETION_FUNC_ID;
                frame[IDX_DATA + 1] = status;
                zwave_api_protocol_rx_dispatch(frame.data(), frame.size());
            }
    };
}  // namespace

// The RX dispatcher needs initialized callbacks and a node-ID mode. Other
// initialization behavior is outside this feature's transport boundary.
extern "C" zwapi_callbacks_t *zwave_api_get_callbacks()
{
    static zwapi_callbacks_t callbacks {};
    return &callbacks;
}

extern "C" void zwapi_set_awaiting_zwave_api_started(bool)
{
    ADD_FAILURE() << "Return route frames must not change startup state";
}

// Neither the fire-and-forget send nor the jamming notifications are used by
// return route handling. They only satisfy the linker.
extern "C" sl_status_t zwapi_send_command(uint8_t, const uint8_t *, uint8_t)
{
    ADD_FAILURE() << "Return route wrappers wait for the chip's response";
    return SL_STATUS_FAIL;
}

extern "C" void zwapi_jamming_handle_notification(const uint8_t *, uint16_t)
{
    ADD_FAILURE() << "Return route frames are not jamming notifications";
}

extern "C" bool zwapi_support_command_func(uint8_t func_id)
{
    return supported_functions.contains(func_id);
}

extern "C" zwave_node_id_basetype_t zwapi_get_node_id_basetype()
{
    return node_id_basetype;
}

extern "C" sl_status_t zwapi_send_command_with_response(uint8_t command, const uint8_t *payload, uint8_t length, uint8_t *buffer, uint8_t *response_length)
{
    sent_command = command;
    sent_payload.assign(payload, payload + length);
    sent_count++;
    if (transport_status == SL_STATUS_OK) {
        // Match the session contract: response_length is output-only, not capacity.
        std::copy(response.begin(), response.end(), buffer);
        *response_length = static_cast<uint8_t>(response.size());
    }
    return transport_status;
}

// ---------------------------------------------------------------------------
// zwapi_get_priority_route (0x92)
// ---------------------------------------------------------------------------

// Request is the node ID. Response is node ID | route type | repeaters and speed.
TEST_F(ReturnRoutesTest, GetPriorityRouteParsesRouteWith8BitNodeId)
{
    answer({NODE_8BIT, ZW_PRIORITY_ROUTE_APP_PR, 2, 3, 0, 0, ZW_PRIORITY_ROUTE_SPEED_40K});
    Route route {};
    uint8_t route_type = 0;
    EXPECT_EQ(zwapi_get_priority_route(NODE_8BIT, &route_type, route.data()), SL_STATUS_OK);
    EXPECT_EQ(route_type, ZW_PRIORITY_ROUTE_APP_PR);
    EXPECT_EQ(sent_command, FUNC_ID_ZW_GET_PRIORITY_ROUTE);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_8BIT}));
    EXPECT_EQ(route, ROUTE_VIA_2_AND_3);
}

// With 16-bit node IDs the route starts one byte later. Reading it from the
// 8-bit offsets would return the LSB of the node ID as the route type.
TEST_F(ReturnRoutesTest, GetPriorityRouteParsesRouteWith16BitNodeId)
{
    node_id_basetype = NODEID_16BITS;
    answer({NODE_16BIT_MSB, NODE_16BIT_LSB, ZW_PRIORITY_ROUTE_ZW_LWR, 2, 3, 0, 0, ZW_PRIORITY_ROUTE_SPEED_40K});
    Route route {};
    uint8_t route_type = 0;
    EXPECT_EQ(zwapi_get_priority_route(NODE_16BIT, &route_type, route.data()), SL_STATUS_OK);
    EXPECT_EQ(route_type, ZW_PRIORITY_ROUTE_ZW_LWR);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_16BIT_MSB, NODE_16BIT_LSB}));
    EXPECT_EQ(route, ROUTE_VIA_2_AND_3);
}

// A node without any route is answered with route type 0, which is a success.
TEST_F(ReturnRoutesTest, GetPriorityRouteReportsRouteTypeZeroWhenChipHoldsNoRoute)
{
    answer({NODE_8BIT, 0, 0, 0, 0, 0, 0});
    Route route;
    route.fill(SENTINEL);
    uint8_t route_type = ZW_PRIORITY_ROUTE_APP_PR;
    EXPECT_EQ(zwapi_get_priority_route(NODE_8BIT, &route_type, route.data()), SL_STATUS_OK);
    EXPECT_EQ(route_type, 0);
}

// A 16-bit response is one byte longer. A response sized for 8-bit IDs is truncated.
TEST_F(ReturnRoutesTest, GetPriorityRouteRejectsTruncated16BitResponse)
{
    node_id_basetype = NODEID_16BITS;
    answer({NODE_16BIT_MSB, NODE_16BIT_LSB, ZW_PRIORITY_ROUTE_APP_PR, 2, 3, 0, 0});  // Speed byte missing.
    Route route;
    route.fill(SENTINEL);
    uint8_t route_type = SENTINEL;
    EXPECT_EQ(zwapi_get_priority_route(NODE_16BIT, &route_type, route.data()), SL_STATUS_FAIL);
    EXPECT_EQ(route_type, SENTINEL);
    EXPECT_EQ(route, (Route {SENTINEL, SENTINEL, SENTINEL, SENTINEL, SENTINEL}));
}

// A response about another node must not be reported as the requested node's route.
TEST_F(ReturnRoutesTest, GetPriorityRouteRejectsResponseForOtherNode)
{
    answer({NODE_8BIT + 1, ZW_PRIORITY_ROUTE_APP_PR, 2, 3, 0, 0, ZW_PRIORITY_ROUTE_SPEED_40K});
    Route route;
    route.fill(SENTINEL);
    uint8_t route_type = SENTINEL;
    EXPECT_EQ(zwapi_get_priority_route(NODE_8BIT, &route_type, route.data()), SL_STATUS_FAIL);
    EXPECT_EQ(route_type, SENTINEL);
    EXPECT_EQ(route, (Route {SENTINEL, SENTINEL, SENTINEL, SENTINEL, SENTINEL}));
}

// Transport errors are returned as they are, so that a caller can tell them
// from "no route", and the outputs are left untouched.
TEST_F(ReturnRoutesTest, GetPriorityRouteReturnsTransportError)
{
    transport_status = SL_STATUS_TIMEOUT;
    Route route;
    route.fill(SENTINEL);
    uint8_t route_type = SENTINEL;
    EXPECT_EQ(zwapi_get_priority_route(NODE_8BIT, &route_type, route.data()), SL_STATUS_TIMEOUT);
    EXPECT_EQ(route_type, SENTINEL);
    EXPECT_EQ(route, (Route {SENTINEL, SENTINEL, SENTINEL, SENTINEL, SENTINEL}));
}

// ---------------------------------------------------------------------------
// Support of the commands
// ---------------------------------------------------------------------------

// The chip's bitmask of Serial API functions, as zwapi_support_command_func answers it.
TEST_F(ReturnRoutesTest, PriorityRouteIsSupportedOnlyWithBothGetAndSetCommands)
{
    supported_functions = {FUNC_ID_ZW_GET_PRIORITY_ROUTE, FUNC_ID_ZW_SET_PRIORITY_ROUTE};
    EXPECT_TRUE(zwapi_supports_priority_route());
    supported_functions = {FUNC_ID_ZW_GET_PRIORITY_ROUTE};
    EXPECT_FALSE(zwapi_supports_priority_route());
    supported_functions = {FUNC_ID_ZW_SET_PRIORITY_ROUTE};
    EXPECT_FALSE(zwapi_supports_priority_route());
}

TEST_F(ReturnRoutesTest, PriorityReturnRouteIsSupportedOnlyWithBothAssignCommands)
{
    supported_functions = {FUNC_ID_ZW_ASSIGN_PRIORITY_RETURN_ROUTE, FUNC_ID_ZW_ASSIGN_PRIORITY_SUC_RETURN_ROUTE};
    EXPECT_TRUE(zwapi_supports_priority_return_route());
    supported_functions = {FUNC_ID_ZW_ASSIGN_PRIORITY_RETURN_ROUTE};
    EXPECT_FALSE(zwapi_supports_priority_return_route());
    supported_functions = {FUNC_ID_ZW_ASSIGN_PRIORITY_SUC_RETURN_ROUTE};
    EXPECT_FALSE(zwapi_supports_priority_return_route());
}

// ---------------------------------------------------------------------------
// zwapi_set_priority_route and zwapi_clear_priority_route (0x93)
// ---------------------------------------------------------------------------

// Request is node ID | repeaters | speed. Response is node ID | routeUpdated.
TEST_F(ReturnRoutesTest, SetPriorityRouteSendsRouteWith8BitNodeId)
{
    answer({NODE_8BIT, RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_set_priority_route(NODE_8BIT, ROUTE_VIA_2_AND_3.data()), SL_STATUS_OK);
    EXPECT_EQ(sent_command, FUNC_ID_ZW_SET_PRIORITY_ROUTE);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_8BIT, 2, 3, 0, 0, ZW_PRIORITY_ROUTE_SPEED_40K}));
}

// A direct route is sent with repeater 0, with no substitute marker.
TEST_F(ReturnRoutesTest, SetPriorityRouteSendsDirectRouteAsZeroRepeater)
{
    answer({NODE_8BIT, RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_set_priority_route(NODE_8BIT, ROUTE_DIRECT.data()), SL_STATUS_OK);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_8BIT, 0, 0, 0, 0, ZW_PRIORITY_ROUTE_SPEED_100K}));
}

TEST_F(ReturnRoutesTest, SetPriorityRouteSendsRouteWith16BitNodeId)
{
    node_id_basetype = NODEID_16BITS;
    answer({NODE_16BIT_MSB, NODE_16BIT_LSB, RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_set_priority_route(NODE_16BIT, ROUTE_VIA_2_AND_3.data()), SL_STATUS_OK);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_16BIT_MSB, NODE_16BIT_LSB, 2, 3, 0, 0, ZW_PRIORITY_ROUTE_SPEED_40K}));
}

// The result is the routeUpdated byte. The node ID byte is also 1 for node 1, so
// that node's rejected route would pass if the node ID byte were checked.
TEST_F(ReturnRoutesTest, SetPriorityRouteFailsWhenChipDoesNotUpdateRoute)
{
    constexpr zwave_node_id_t node_with_id_equal_to_true = RETURN_VALUE_TRUE;
    answer({RETURN_VALUE_TRUE, RETURN_VALUE_FALSE});  // Node ID 1, routeUpdated false.
    EXPECT_EQ(zwapi_set_priority_route(node_with_id_equal_to_true, ROUTE_VIA_2_AND_3.data()), SL_STATUS_FAIL);
}

// In 16-bit mode the chip answers with the node ID only, which is seen on hardware.
// There is no routeUpdated byte, so the result is not known. It is not a failure either.
TEST_F(ReturnRoutesTest, SetPriorityRouteResultIsNotAvailableWhen16BitResponseStopsAfterNodeId)
{
    node_id_basetype = NODEID_16BITS;
    answer({NODE_16BIT_MSB, NODE_16BIT_LSB});
    EXPECT_EQ(zwapi_set_priority_route(NODE_16BIT, ROUTE_VIA_2_AND_3.data()), SL_STATUS_NOT_AVAILABLE);
}

// In 8-bit mode the chip answers with the routeUpdated byte, so a response without it is broken.
TEST_F(ReturnRoutesTest, SetPriorityRouteFailsWhenRouteUpdatedByteIsMissingWith8BitNodeId)
{
    answer({NODE_8BIT});
    EXPECT_EQ(zwapi_set_priority_route(NODE_8BIT, ROUTE_VIA_2_AND_3.data()), SL_STATUS_FAIL);
}

// A response that has the byte in 16-bit mode is still read, in case a chip answers in full.
TEST_F(ReturnRoutesTest, SetPriorityRouteFailsWhen16BitResponseSaysRouteWasNotUpdated)
{
    node_id_basetype = NODEID_16BITS;
    answer({NODE_16BIT_MSB, NODE_16BIT_LSB, RETURN_VALUE_FALSE});
    EXPECT_EQ(zwapi_set_priority_route(NODE_16BIT, ROUTE_VIA_2_AND_3.data()), SL_STATUS_FAIL);
}

TEST_F(ReturnRoutesTest, SetPriorityRouteFailsOnTransportFailure)
{
    transport_status = SL_STATUS_TIMEOUT;
    EXPECT_EQ(zwapi_set_priority_route(NODE_8BIT, ROUTE_VIA_2_AND_3.data()), SL_STATUS_FAIL);
}

// A NULL route would make the chip clear the route. Set must not do that.
TEST_F(ReturnRoutesTest, SetPriorityRouteRejectsNullRouteWithoutSending)
{
    EXPECT_EQ(zwapi_set_priority_route(NODE_8BIT, nullptr), SL_STATUS_NULL_POINTER);
    EXPECT_EQ(sent_count, 0U);
}

// Clear is the Set command with only the node ID. The chip tells them apart by
// the request length.
TEST_F(ReturnRoutesTest, ClearPriorityRouteSendsOnlyNodeId)
{
    answer({NODE_8BIT, RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_clear_priority_route(NODE_8BIT), SL_STATUS_OK);
    EXPECT_EQ(sent_command, FUNC_ID_ZW_SET_PRIORITY_ROUTE);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_8BIT}));
}

TEST_F(ReturnRoutesTest, ClearPriorityRouteSendsOnlyNodeIdWith16BitNodeId)
{
    node_id_basetype = NODEID_16BITS;
    answer({NODE_16BIT_MSB, NODE_16BIT_LSB, RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_clear_priority_route(NODE_16BIT), SL_STATUS_OK);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_16BIT_MSB, NODE_16BIT_LSB}));
}

TEST_F(ReturnRoutesTest, ClearPriorityRouteFailsWhenChipRefuses)
{
    answer({NODE_8BIT, RETURN_VALUE_FALSE});
    EXPECT_EQ(zwapi_clear_priority_route(NODE_8BIT), SL_STATUS_FAIL);
}

// Clear gets the same node ID only answer as Set in 16-bit mode.
TEST_F(ReturnRoutesTest, ClearPriorityRouteResultIsNotAvailableWhen16BitResponseStopsAfterNodeId)
{
    node_id_basetype = NODEID_16BITS;
    answer({NODE_16BIT_MSB, NODE_16BIT_LSB});
    EXPECT_EQ(zwapi_clear_priority_route(NODE_16BIT), SL_STATUS_NOT_AVAILABLE);
}

// ---------------------------------------------------------------------------
// zwapi_assign_priority_return_route (0x4F)
// ---------------------------------------------------------------------------

// Request is source | destination | repeaters | speed | funcID. Response is retVal.
TEST_F(ReturnRoutesTest, AssignPriorityReturnRouteSendsRouteWith8BitNodeIds)
{
    answer({RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_assign_priority_return_route(NODE_8BIT, DEST_8BIT, ROUTE_VIA_2_AND_3.data(), completion_handler), SL_STATUS_OK);
    EXPECT_EQ(sent_command, FUNC_ID_ZW_ASSIGN_PRIORITY_RETURN_ROUTE);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_8BIT, DEST_8BIT, 2, 3, 0, 0, ZW_PRIORITY_ROUTE_SPEED_40K, COMPLETION_FUNC_ID}));
}

TEST_F(ReturnRoutesTest, AssignPriorityReturnRouteSendsRouteWith16BitNodeIds)
{
    node_id_basetype = NODEID_16BITS;
    answer({RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_assign_priority_return_route(NODE_16BIT, DEST_16BIT, ROUTE_DIRECT.data(), completion_handler), SL_STATUS_OK);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_16BIT_MSB, NODE_16BIT_LSB, NODE_16BIT_MSB, DEST_16BIT_LSB, 0, 0, 0, 0, ZW_PRIORITY_ROUTE_SPEED_100K, COMPLETION_FUNC_ID}));
}

// Without a completion handler the chip is told not to send a completion callback.
TEST_F(ReturnRoutesTest, AssignPriorityReturnRouteWithoutHandlerSendsNoFuncId)
{
    answer({RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_assign_priority_return_route(NODE_8BIT, DEST_8BIT, ROUTE_VIA_2_AND_3.data(), nullptr), SL_STATUS_OK);
    EXPECT_EQ(sent_payload.back(), NO_COMPLETION);
}

// The chip refuses while another return route assign or delete is running.
TEST_F(ReturnRoutesTest, AssignPriorityReturnRouteFailsWhenChipRefuses)
{
    answer({RETURN_VALUE_FALSE});
    EXPECT_EQ(zwapi_assign_priority_return_route(NODE_8BIT, DEST_8BIT, ROUTE_VIA_2_AND_3.data(), completion_handler), SL_STATUS_FAIL);
}

TEST_F(ReturnRoutesTest, AssignPriorityReturnRouteFailsOnTransportFailure)
{
    transport_status = SL_STATUS_TIMEOUT;
    EXPECT_EQ(zwapi_assign_priority_return_route(NODE_8BIT, DEST_8BIT, ROUTE_VIA_2_AND_3.data(), completion_handler), SL_STATUS_FAIL);
}

// The completion REQUEST of 0x4F reaches the handler with the transmit status.
TEST_F(ReturnRoutesTest, AssignPriorityReturnRouteCompletionReachesHandler)
{
    answer({RETURN_VALUE_TRUE});
    ASSERT_EQ(zwapi_assign_priority_return_route(NODE_8BIT, DEST_8BIT, ROUTE_VIA_2_AND_3.data(), completion_handler), SL_STATUS_OK);
    dispatch_completion(FUNC_ID_ZW_ASSIGN_PRIORITY_RETURN_ROUTE, TX_STATUS_NO_ACK);
    EXPECT_EQ(callback_count, 1U);
    EXPECT_EQ(callback_status, TX_STATUS_NO_ACK);
}

// ---------------------------------------------------------------------------
// zwapi_assign_priority_suc_return_route (0x58)
// ---------------------------------------------------------------------------

// Request is source | repeaters | speed | funcID. The chip adds its own SUC ID.
TEST_F(ReturnRoutesTest, AssignPrioritySucReturnRouteSendsRouteWith8BitNodeId)
{
    answer({RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_assign_priority_suc_return_route(NODE_8BIT, ROUTE_VIA_2_AND_3.data(), completion_handler), SL_STATUS_OK);
    EXPECT_EQ(sent_command, FUNC_ID_ZW_ASSIGN_PRIORITY_SUC_RETURN_ROUTE);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_8BIT, 2, 3, 0, 0, ZW_PRIORITY_ROUTE_SPEED_40K, COMPLETION_FUNC_ID}));
}

TEST_F(ReturnRoutesTest, AssignPrioritySucReturnRouteSendsRouteWith16BitNodeId)
{
    node_id_basetype = NODEID_16BITS;
    answer({RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_assign_priority_suc_return_route(NODE_16BIT, ROUTE_DIRECT.data(), completion_handler), SL_STATUS_OK);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_16BIT_MSB, NODE_16BIT_LSB, 0, 0, 0, 0, ZW_PRIORITY_ROUTE_SPEED_100K, COMPLETION_FUNC_ID}));
}

TEST_F(ReturnRoutesTest, AssignPrioritySucReturnRouteWithoutHandlerSendsNoFuncId)
{
    answer({RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_assign_priority_suc_return_route(NODE_8BIT, ROUTE_VIA_2_AND_3.data(), nullptr), SL_STATUS_OK);
    EXPECT_EQ(sent_payload.back(), NO_COMPLETION);
}

// The chip answers false when it knows no SUC or when an assign is running.
TEST_F(ReturnRoutesTest, AssignPrioritySucReturnRouteFailsWhenChipRefuses)
{
    answer({RETURN_VALUE_FALSE});
    EXPECT_EQ(zwapi_assign_priority_suc_return_route(NODE_8BIT, ROUTE_VIA_2_AND_3.data(), completion_handler), SL_STATUS_FAIL);
}

TEST_F(ReturnRoutesTest, AssignPrioritySucReturnRouteFailsOnTransportFailure)
{
    transport_status = SL_STATUS_TIMEOUT;
    EXPECT_EQ(zwapi_assign_priority_suc_return_route(NODE_8BIT, ROUTE_VIA_2_AND_3.data(), completion_handler), SL_STATUS_FAIL);
}

TEST_F(ReturnRoutesTest, AssignPrioritySucReturnRouteCompletionReachesHandler)
{
    answer({RETURN_VALUE_TRUE});
    ASSERT_EQ(zwapi_assign_priority_suc_return_route(NODE_8BIT, ROUTE_VIA_2_AND_3.data(), completion_handler), SL_STATUS_OK);
    dispatch_completion(FUNC_ID_ZW_ASSIGN_PRIORITY_SUC_RETURN_ROUTE, TX_STATUS_OK);
    EXPECT_EQ(callback_count, 1U);
    EXPECT_EQ(callback_status, TX_STATUS_OK);
}

// ---------------------------------------------------------------------------
// Delete return routes (0x47 and 0x55)
// ---------------------------------------------------------------------------

// Request is node ID | funcID. Response is retVal.
TEST_F(ReturnRoutesTest, DeleteReturnRouteSendsNodeIdAndCompletionReachesHandler)
{
    answer({RETURN_VALUE_TRUE});
    ASSERT_EQ(zwapi_delete_return_route(NODE_8BIT, completion_handler), SL_STATUS_OK);
    EXPECT_EQ(sent_command, FUNC_ID_ZW_DELETE_RETURN_ROUTE);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_8BIT, COMPLETION_FUNC_ID}));
    dispatch_completion(FUNC_ID_ZW_DELETE_RETURN_ROUTE, TX_STATUS_OK);
    EXPECT_EQ(callback_count, 1U);
    EXPECT_EQ(callback_status, TX_STATUS_OK);
}

TEST_F(ReturnRoutesTest, DeleteReturnRouteSendsNodeIdWith16BitNodeId)
{
    node_id_basetype = NODEID_16BITS;
    answer({RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_delete_return_route(NODE_16BIT, completion_handler), SL_STATUS_OK);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_16BIT_MSB, NODE_16BIT_LSB, COMPLETION_FUNC_ID}));
}

TEST_F(ReturnRoutesTest, DeleteReturnRouteFailsWhenChipRefuses)
{
    answer({RETURN_VALUE_FALSE});
    EXPECT_EQ(zwapi_delete_return_route(NODE_8BIT, completion_handler), SL_STATUS_FAIL);
}

TEST_F(ReturnRoutesTest, DeleteSucReturnRouteSendsNodeIdAndCompletionReachesHandler)
{
    answer({RETURN_VALUE_TRUE});
    ASSERT_EQ(zwapi_delete_suc_return_route(NODE_8BIT, completion_handler), SL_STATUS_OK);
    EXPECT_EQ(sent_command, FUNC_ID_ZW_DELETE_SUC_RETURN_ROUTE);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_8BIT, COMPLETION_FUNC_ID}));
    dispatch_completion(FUNC_ID_ZW_DELETE_SUC_RETURN_ROUTE, TX_STATUS_NO_ACK);
    EXPECT_EQ(callback_count, 1U);
    EXPECT_EQ(callback_status, TX_STATUS_NO_ACK);
}

TEST_F(ReturnRoutesTest, DeleteSucReturnRouteSendsNodeIdWith16BitNodeId)
{
    node_id_basetype = NODEID_16BITS;
    answer({RETURN_VALUE_TRUE});
    EXPECT_EQ(zwapi_delete_suc_return_route(NODE_16BIT, completion_handler), SL_STATUS_OK);
    EXPECT_EQ(sent_payload, (std::vector<uint8_t> {NODE_16BIT_MSB, NODE_16BIT_LSB, COMPLETION_FUNC_ID}));
}

TEST_F(ReturnRoutesTest, DeleteSucReturnRouteFailsWhenChipRefuses)
{
    answer({RETURN_VALUE_FALSE});
    EXPECT_EQ(zwapi_delete_suc_return_route(NODE_8BIT, completion_handler), SL_STATUS_FAIL);
}