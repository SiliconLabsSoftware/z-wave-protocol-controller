/******************************************************************************
 * # License
 * <b>Copyright 2026 Silicon Laboratories Inc. www.silabs.com</b>
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of the Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and governed by the
 * sections of the MSLA applicable to Source Code.
 ******************************************************************************/
#include <gtest/gtest.h>
#include <gmock/gmock.h>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include "attribute.hpp"
#include "attribute_store_fixt.h"
#include "attribute_store_configuration.h"
#include "attribute_store_type_registration.h"
#include "command_class_indicator.hpp"
#include "command_class_indicator_attributes.hpp"
#include "command_class_indicator_constants.hpp"
#include "command_class_indicator_core.hpp"
#include "command_class_indicator_mqtt.hpp"
#include "command_class_indicator_types.hpp"
#include "component_connector.hpp"
#include "zwave_command_class_base.h"
#include "mock_agi_connector.hpp"
#include "zwave_frame_generator.hpp"
#include "zwave_frame_generator_standalone.hpp"
#include "zwave_frame_parser.hpp"
#include "zwave_network_management.h"
#include "ZW_classcmd.h"

using namespace zwave_command_class;
using namespace zwave_command_class::command_class_indicator_types;
using namespace zwave_command_class::command_class_indicator_constants;

extern "C" void zwave_network_management_publish_remove_failed_report(zwave_node_id_t, const char *) {}

class TestableIndicator : public command_class_indicator
{
    public:
        using command_class_indicator::interview;
};

namespace
{
    constexpr uint8_t INDICATOR_CC_ID              = COMMAND_CLASS_INDICATOR;
    constexpr uint8_t INDICATOR_SET_COMMAND        = static_cast<uint8_t>(command_class_indicator_commands_t::COMMAND_CLASS_INDICATOR_INDICATOR_SET);
    constexpr uint8_t INDICATOR_GET_COMMAND        = static_cast<uint8_t>(command_class_indicator_commands_t::COMMAND_CLASS_INDICATOR_INDICATOR_GET);
    constexpr uint8_t INDICATOR_REPORT_COMMAND     = static_cast<uint8_t>(command_class_indicator_commands_t::COMMAND_CLASS_INDICATOR_INDICATOR_REPORT);
    constexpr uint8_t INDICATOR_SUPPORTED_GET      = static_cast<uint8_t>(command_class_indicator_commands_t::COMMAND_CLASS_INDICATOR_INDICATOR_SUPPORTED_GET);
    constexpr uint8_t INDICATOR_SUPPORTED_REPORT   = static_cast<uint8_t>(command_class_indicator_commands_t::COMMAND_CLASS_INDICATOR_INDICATOR_SUPPORTED_REPORT);
    constexpr uint8_t INDICATOR_DESCRIPTION_GET    = static_cast<uint8_t>(command_class_indicator_commands_t::COMMAND_CLASS_INDICATOR_INDICATOR_DESCRIPTION_GET);
    constexpr uint8_t INDICATOR_DESCRIPTION_REPORT = static_cast<uint8_t>(command_class_indicator_commands_t::COMMAND_CLASS_INDICATOR_INDICATOR_DESCRIPTION_REPORT);

    constexpr uint8_t INDICATOR_VERSION_1 = 1;
    constexpr uint8_t INDICATOR_VERSION_2 = 2;
    constexpr uint8_t INDICATOR_VERSION_3 = 3;
    constexpr uint8_t INDICATOR_VERSION_4 = 4;

    constexpr uint8_t INDICATOR_ID_NA            = static_cast<uint8_t>(indicator_id::NA);
    constexpr uint8_t INDICATOR_ID_NODE_IDENTIFY = static_cast<uint8_t>(indicator_id::NODE_IDENTIFY);
    constexpr uint8_t PROPERTY_ON_OFF_PERIOD     = static_cast<uint8_t>(property_id::ON_OFF_PERIOD);
    constexpr uint8_t PROPERTY_ON_OFF_CYCLES     = static_cast<uint8_t>(property_id::ON_OFF_CYCLES);
    constexpr uint8_t PROPERTY_ONE_TIME_PERIOD   = static_cast<uint8_t>(property_id::ONE_TIME_ON_OFF_PERIOD);

    constexpr uint8_t V1_VALUE_OFF                 = 0x00;
    constexpr uint8_t V1_VALUE_ON                  = 0x2A;
    constexpr uint8_t V1_VALUE_ON_ALT              = 0xFF;
    constexpr uint8_t NODE_IDENTIFY_PROPERTY_COUNT = static_cast<uint8_t>(NODE_IDENTIFY_PROPERTIES.size());
    constexpr uint8_t TEST_PROPERTY_VALUE          = 0x0A;

    constexpr uint16_t PEER_NODE_ID             = 3;
    constexpr uint8_t PEER_ENDPOINT_ID          = 0;
    constexpr uint8_t ZPC_ROOT_ENDPOINT         = 0;
    constexpr size_t FRAME_CAPACITY             = 64;
    constexpr uint16_t EMPTY_FRAME_LENGTH       = 0;
    constexpr uint8_t MANUFACTURER_INDICATOR_ID = 0x85;

    const auto GET_GROUP                = static_cast<attribute_store_type_t>(indicator_get_group_attributes_t::INDICATOR_GET_GROUP);
    const auto GET_INDICATOR_ID         = static_cast<attribute_store_type_t>(indicator_get_group_attributes_t::indicator_id);
    const auto REPORT_GROUP             = static_cast<attribute_store_type_t>(indicator_report_group_attributes_t::INDICATOR_REPORT_GROUP);
    const auto REPORT_INDICATOR_0       = static_cast<attribute_store_type_t>(indicator_report_group_attributes_t::indicator_0_value);
    const auto REPORT_OBJECT_COUNT      = static_cast<attribute_store_type_t>(indicator_report_group_attributes_t::indicator_object_count);
    const auto REPORT_VG1               = static_cast<attribute_store_type_t>(indicator_report_group_attributes_t::vg1);
    const auto SET_GROUP                = static_cast<attribute_store_type_t>(indicator_set_group_attributes_t::INDICATOR_SET_GROUP);
    const auto SET_INDICATOR_0          = static_cast<attribute_store_type_t>(indicator_set_group_attributes_t::indicator_0_value);
    const auto SET_OBJECT_COUNT         = static_cast<attribute_store_type_t>(indicator_set_group_attributes_t::indicator_object_count);
    const auto SET_VG1                  = static_cast<attribute_store_type_t>(indicator_set_group_attributes_t::vg1);
    const auto SUPPORTED_GET_GROUP      = static_cast<attribute_store_type_t>(indicator_supported_get_group_attributes_t::INDICATOR_SUPPORTED_GET_GROUP);
    const auto SUPPORTED_GET_ID         = static_cast<attribute_store_type_t>(indicator_supported_get_group_attributes_t::indicator_id);
    const auto SUPPORTED_REPORT_GROUP   = static_cast<attribute_store_type_t>(indicator_supported_report_group_attributes_t::INDICATOR_SUPPORTED_REPORT_GROUP);
    const auto DESCRIPTION_GET_GROUP    = static_cast<attribute_store_type_t>(indicator_description_get_group_attributes_t::INDICATOR_DESCRIPTION_GET_GROUP);
    const auto DESCRIPTION_GET_ID       = static_cast<attribute_store_type_t>(indicator_description_get_group_attributes_t::indicator_id);
    const auto DESCRIPTION_REPORT_GROUP = static_cast<attribute_store_type_t>(indicator_description_report_group_attributes_t::INDICATOR_DESCRIPTION_REPORT_GROUP);
    const auto DESCRIPTION_REPORT_ID    = static_cast<attribute_store_type_t>(indicator_description_report_group_attributes_t::indicator_id);
    const auto DESCRIPTION_LENGTH       = static_cast<attribute_store_type_t>(indicator_description_report_group_attributes_t::description_length);
    const auto DESCRIPTION_BYTES        = static_cast<attribute_store_type_t>(indicator_description_report_group_attributes_t::description);
    const auto SUPPORTED_LIST_GROUP     = static_cast<attribute_store_type_t>(indicator_supported_indicator_store_attributes_t::SUPPORTED_INDICATORS_GROUP);
    const auto SUPPORTED_LIST           = static_cast<attribute_store_type_t>(indicator_supported_indicator_store_attributes_t::supported_indicators);

    std::vector<uint8_t> make_v1_report_frame(uint8_t indicator_0_value)
    {
        return {INDICATOR_CC_ID, INDICATOR_REPORT_COMMAND, indicator_0_value};
    }

    std::vector<uint8_t> make_v2_report_frame(uint8_t indicator_0, const indicator_report_vg1_t &vg1)
    {
        std::vector<uint8_t> frame {INDICATOR_CC_ID, INDICATOR_REPORT_COMMAND, indicator_0, static_cast<uint8_t>(vg1.size())};
        for (const auto &item: vg1) {
            frame.push_back(item.indicator_id);
            frame.push_back(item.property_id);
            frame.push_back(item.value);
        }
        return frame;
    }

    std::vector<uint8_t> make_description_report_frame(uint8_t id, uint8_t length, const std::vector<uint8_t> &description)
    {
        std::vector<uint8_t> frame {INDICATOR_CC_ID, INDICATOR_DESCRIPTION_REPORT, id, length};
        frame.insert(frame.end(), description.begin(), description.end());
        return frame;
    }

    std::vector<uint8_t> make_indicator_set_frame(uint8_t indicator_0, uint8_t object_count, const indicator_set_vg1_t &vg1)
    {
        std::vector<uint8_t> frame {INDICATOR_CC_ID, INDICATOR_SET_COMMAND, indicator_0, object_count};
        for (const auto &item: vg1) {
            frame.push_back(item.indicator_id);
            frame.push_back(item.property_id);
            frame.push_back(item.value);
        }
        return frame;
    }

    std::vector<uint8_t> make_supported_report_wire_frame(uint8_t indicator_id, uint8_t next_id, uint8_t mask_length, const std::vector<uint8_t> &mask)
    {
        std::vector<uint8_t> frame {INDICATOR_CC_ID, INDICATOR_SUPPORTED_REPORT, indicator_id, next_id, mask_length};
        frame.insert(frame.end(), mask.begin(), mask.end());
        return frame;
    }
}  // namespace

class IndicatorCommandClassTest : public ::testing::Test
{
    protected:
        static TestableIndicator &component()
        {
            static TestableIndicator instance;
            return instance;
        }

        static command_class_indicator_core &core()
        {
            return static_cast<command_class_indicator_core &>(component());
        }

        static command_class_indicator_attribute_store &store()
        {
            return static_cast<command_class_indicator_attribute_store &>(component());
        }

        static testing::NiceMock<test::MockIndicatorAgiConnector> &agi()
        {
            static testing::NiceMock<test::MockIndicatorAgiConnector> instance;
            return instance;
        }

        static void wire_agi()
        {
            static const bool connected = [] {
                component_connector registry;
                agi().connect_events(registry);
                agi().reset_defaults();
                return true;
            }();
            (void)connected;
        }

        void SetUp() override
        {
            ASSERT_EQ(SL_STATUS_OK, attribute_store_init());
            attribute_store_configuration_set_auto_save_cooldown_interval(0);
            attribute_store_configuration_set_auto_save_safety_interval(0);
            async_connector.start();
            wire_agi();
            agi().reset_defaults();

            auto root     = attribute_store::attribute::root();
            auto home     = root.emplace_node(ATTRIBUTE_HOME_ID, zwave_network_management_get_home_id());
            zpc_endpoint  = home.emplace_node(ATTRIBUTE_NODE_ID, zwave_network_management_get_node_id()).emplace_node(ATTRIBUTE_ENDPOINT_ID, ZPC_ROOT_ENDPOINT);
            peer_endpoint = home.emplace_node(ATTRIBUTE_NODE_ID, PEER_NODE_ID).emplace_node(ATTRIBUTE_ENDPOINT_ID, PEER_ENDPOINT_ID);
            peer_node_id  = static_cast<attribute_store_node_t>(peer_endpoint);

            peer_connection.remote.node_id     = PEER_NODE_ID;
            peer_connection.remote.endpoint_id = PEER_ENDPOINT_ID;
            zpc_connection.local.endpoint_id   = ZPC_ROOT_ENDPOINT;
            zpc_connection.remote              = peer_connection.remote;

            (void)component();
            // TearDown clears the type map; the CC singleton does not re-register. VG1 must be
            // BYTE_ARRAY so add_value() emits Indicator ID, Property ID, Value (not MSB-reversed).
            if (!attribute_store_is_type_registered(SET_VG1)) {
                ASSERT_EQ(SL_STATUS_OK, attribute_store_register_type(SET_VG1, "vg1", SET_GROUP, BYTE_ARRAY_STORAGE_TYPE));
            }
        }

        void TearDown() override
        {
            async_connector.stop();
            attribute_store_teardown();
        }

        void set_peer_version(uint8_t version)
        {
            peer_endpoint.emplace_node(ZWAVE_CC_VERSION_ATTRIBUTE(INDICATOR_CC_ID)).set_reported(version);
            peer_endpoint.emplace_node(ATTRIBUTE_ZWAVE_NIF, std::vector<uint8_t> {INDICATOR_CC_ID});
        }

        void open_interview_window(uint8_t version)
        {
            peer_endpoint.emplace_node(ATTRIBUTE_ZWAVE_NIF, std::vector<uint8_t> {INDICATOR_CC_ID});
            set_peer_version(version);
            ASSERT_EQ(SL_STATUS_OK, component().interview(peer_node_id));
            ASSERT_TRUE(zwave_command_class_base::cc_interview_is_open(peer_endpoint));
        }

        sl_status_t control_frame(const std::vector<uint8_t> &frame)
        {
            return component().control_handler(&peer_connection, frame.data(), static_cast<uint16_t>(frame.size()));
        }

        sl_status_t support_frame(const std::vector<uint8_t> &frame)
        {
            return component().support_handler(&zpc_connection, frame.data(), static_cast<uint16_t>(frame.size()));
        }

        attribute_store::attribute zpc_endpoint;
        attribute_store::attribute peer_endpoint;
        attribute_store_node_t peer_node_id = ATTRIBUTE_STORE_INVALID_NODE;
        zwave_controller_connection_info_t peer_connection {};
        zwave_controller_connection_info_t zpc_connection {};
        component_connector async_connector;
};

// Spec 2026B Indicator CC v1 interview (CL:0087.01.21.01.1).
// v1 starts Indicator Get for Indicator ID 0x00 and requires indicator_0_value on the report group.
TEST_F(IndicatorCommandClassTest, InterviewV1StartsGetAndRequiresIndicator0Value)
{
    component().on_interview(peer_endpoint, INDICATOR_VERSION_1);
    auto get_group = peer_endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(INDICATOR_ID_NA, get_group.child_by_type(GET_INDICATOR_ID).desired<uint8_t>());

    auto report_group = peer_endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(report_group.is_valid());
    EXPECT_TRUE(report_group.child_by_type(REPORT_INDICATOR_0).is_valid());
}

// Spec 2026B Indicator CC v2 interview.
// v2+ starts Supported Get and requires the supported-indicators list attribute.
TEST_F(IndicatorCommandClassTest, InterviewV2StartsSupportedGetAndRequiresIndicatorList)
{
    component().on_interview(peer_endpoint, INDICATOR_VERSION_2);
    auto supported_get = peer_endpoint.child_by_type(SUPPORTED_GET_GROUP);
    ASSERT_TRUE(supported_get.is_valid());
    EXPECT_EQ(INDICATOR_ID_NA, supported_get.child_by_type(SUPPORTED_GET_ID).desired<uint8_t>());

    auto list_group = peer_endpoint.child_by_type(SUPPORTED_LIST_GROUP);
    ASSERT_TRUE(list_group.is_valid());
    EXPECT_TRUE(list_group.child_by_type(SUPPORTED_LIST).is_valid());
}

// Spec 2026B Indicator CC v1, Indicator Report Value (CC:0087.01.04.11.002).
// A v1 report with only Indicator 0 Value stores that byte on the peer endpoint.
TEST_F(IndicatorCommandClassTest, ReportV1StoresIndicator0Value)
{
    set_peer_version(INDICATOR_VERSION_1);
    ASSERT_EQ(SL_STATUS_OK, control_frame(make_v1_report_frame(V1_VALUE_ON)));

    auto group = peer_endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(V1_VALUE_ON, group.child_by_type(REPORT_INDICATOR_0).reported<uint8_t>());
}

// Spec 2026B Indicator CC v1, Indicator 0 off/disable semantics.
// Value 0x00 is stored as disabled.
TEST_F(IndicatorCommandClassTest, ReportV1StoresIndicator0Off)
{
    set_peer_version(INDICATOR_VERSION_1);
    ASSERT_EQ(SL_STATUS_OK, control_frame(make_v1_report_frame(V1_VALUE_OFF)));
    EXPECT_EQ(V1_VALUE_OFF, peer_endpoint.child_by_type(REPORT_GROUP).child_by_type(REPORT_INDICATOR_0).reported<uint8_t>());
}

// Spec 2026B Indicator CC v1, on/enabled value 0xFF.
TEST_F(IndicatorCommandClassTest, ReportV1StoresIndicator0OnAlt)
{
    set_peer_version(INDICATOR_VERSION_1);
    ASSERT_EQ(SL_STATUS_OK, control_frame(make_v1_report_frame(V1_VALUE_ON_ALT)));
    EXPECT_EQ(V1_VALUE_ON_ALT, peer_endpoint.child_by_type(REPORT_GROUP).child_by_type(REPORT_INDICATOR_0).reported<uint8_t>());
}

// Spec 2026B Indicator CC v2+, Indicator Report with objects.
// v2 object list and Indicator 0 Value are stored on the report group.
TEST_F(IndicatorCommandClassTest, ReportV2StoresObjectList)
{
    set_peer_version(INDICATOR_VERSION_2);
    indicator_report_vg1_t objects {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_PERIOD, TEST_PROPERTY_VALUE}};
    ASSERT_EQ(SL_STATUS_OK, control_frame(make_v2_report_frame(INDICATOR_0_VALUE_V2_PLUS, objects)));

    auto group = peer_endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(INDICATOR_0_VALUE_V2_PLUS, group.child_by_type(REPORT_INDICATOR_0).reported<uint8_t>());
    EXPECT_EQ(static_cast<uint8_t>(objects.size()), group.child_by_type(REPORT_OBJECT_COUNT).reported<uint8_t>());
    const auto stored = group.child_by_type(REPORT_VG1).reported<indicator_report_vg1_t>();
    ASSERT_EQ(1u, stored.size());
    EXPECT_EQ(TEST_PROPERTY_VALUE, stored.front().value);
}

// CC:0000.00.00.11.002 — longer v2 report on a v1 peer still stores the v1 prefix.
TEST_F(IndicatorCommandClassTest, ReportV2PrefixStoredForV1Peer)
{
    set_peer_version(INDICATOR_VERSION_1);
    indicator_report_vg1_t objects {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_CYCLES, TEST_PROPERTY_VALUE}};
    ASSERT_EQ(SL_STATUS_OK, control_frame(make_v2_report_frame(V1_VALUE_ON, objects)));
    EXPECT_EQ(V1_VALUE_ON, peer_endpoint.child_by_type(REPORT_GROUP).child_by_type(REPORT_INDICATOR_0).reported<uint8_t>());
}

// Spec 2026B Indicator CC v4, Description Report storage.
TEST_F(IndicatorCommandClassTest, DescriptionReportStoresFields)
{
    set_peer_version(INDICATOR_VERSION_4);
    const std::vector<uint8_t> description {0x4C, 0x45, 0x44};
    ASSERT_EQ(SL_STATUS_OK, control_frame(make_description_report_frame(MANUFACTURER_INDICATOR_ID, static_cast<uint8_t>(description.size()), description)));

    auto group = peer_endpoint.child_by_type(DESCRIPTION_REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(MANUFACTURER_INDICATOR_ID, group.child_by_type(DESCRIPTION_REPORT_ID).reported<uint8_t>());
    EXPECT_EQ(static_cast<uint8_t>(description.size()), group.child_by_type(DESCRIPTION_LENGTH).reported<uint8_t>());
    EXPECT_EQ(description, group.child_by_type(DESCRIPTION_BYTES).reported<std::vector<uint8_t>>());
}

// Spec 2026B Indicator CC v2 Supported Report during interview.
// One supported ID is accumulated and reported list is finalized when Next Indicator ID is 0x00.
TEST_F(IndicatorCommandClassTest, SupportedReportInterviewFinalizesList)
{
    open_interview_window(INDICATOR_VERSION_2);

    const std::vector<uint8_t> mask {NODE_IDENTIFY_SUPPORTED_PROPERTIES_MASK};
    const command_class_indicator_attribute_map_t payload {{"indicator_id", INDICATOR_ID_NODE_IDENTIFY}, {"next_indicator_id", INDICATOR_ID_NA}, {"property_supported_bit_mask_length", NODE_IDENTIFY_BITMASK_LENGTH}, {"property_supported_bit_mask", mask}};
    ASSERT_EQ(SL_STATUS_OK, store().on_indicator_supported_report_received_store(peer_endpoint, payload));
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_supported_report_parsed(nullptr, peer_endpoint, payload));

    auto list = peer_endpoint.child_by_type(SUPPORTED_LIST_GROUP).child_by_type(SUPPORTED_LIST);
    ASSERT_TRUE(list.reported_exists());
    const auto ids = list.reported<std::vector<uint8_t>>();
    ASSERT_EQ(1u, ids.size());
    EXPECT_EQ(INDICATOR_ID_NODE_IDENTIFY, ids.front());

    auto get_group = peer_endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(INDICATOR_ID_NODE_IDENTIFY, get_group.child_by_type(GET_INDICATOR_ID).desired<uint8_t>());
}

// Spec 2026B Indicator CC v2 Supported Report chain.
// A non-zero Next Indicator ID schedules another Supported Get without finalizing the list.
TEST_F(IndicatorCommandClassTest, SupportedReportChainsNextIndicatorId)
{
    open_interview_window(INDICATOR_VERSION_2);

    peer_endpoint.child_by_type(SUPPORTED_LIST_GROUP).child_by_type(SUPPORTED_LIST).set_desired<std::vector<uint8_t>>({});
    const command_class_indicator_attribute_map_t payload {{"indicator_id", INDICATOR_ID_NODE_IDENTIFY},
                                                           {"next_indicator_id", INDICATOR_ID_NODE_IDENTIFY},
                                                           {"property_supported_bit_mask_length", NODE_IDENTIFY_BITMASK_LENGTH},
                                                           {"property_supported_bit_mask", std::vector<uint8_t> {NODE_IDENTIFY_SUPPORTED_PROPERTIES_MASK}}};
    ASSERT_EQ(SL_STATUS_OK, store().on_indicator_supported_report_received_store(peer_endpoint, payload));
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_supported_report_parsed(nullptr, peer_endpoint, payload));

    auto list = peer_endpoint.child_by_type(SUPPORTED_LIST_GROUP).child_by_type(SUPPORTED_LIST);
    EXPECT_TRUE(list.desired_exists());
    EXPECT_FALSE(list.reported_exists());
    EXPECT_EQ(INDICATOR_ID_NODE_IDENTIFY, peer_endpoint.child_by_type(SUPPORTED_GET_GROUP).child_by_type(SUPPORTED_GET_ID).desired<uint8_t>());
}

// Interview Indicator Report parsed: matching Indicator ID advances to the next supported ID.
TEST_F(IndicatorCommandClassTest, ReportInterviewAdvancesSupportedList)
{
    component().on_interview(peer_endpoint, INDICATOR_VERSION_2);
    open_interview_window(INDICATOR_VERSION_2);

    auto list_node = peer_endpoint.child_by_type(SUPPORTED_LIST_GROUP).child_by_type(SUPPORTED_LIST);
    list_node.set_reported<std::vector<uint8_t>>({INDICATOR_ID_NODE_IDENTIFY, INDICATOR_ID_NODE_IDENTIFY + 1});
    auto get_group = peer_endpoint.emplace_node(GET_GROUP);
    get_group.emplace_node(GET_INDICATOR_ID).set_desired(INDICATOR_ID_NODE_IDENTIFY);

    indicator_report_vg1_t objects {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_PERIOD, TEST_PROPERTY_VALUE}};
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_report_parsed(nullptr, peer_endpoint, {{"indicator_0_value", INDICATOR_0_VALUE_V2_PLUS}, {"indicator_object_count", static_cast<uint8_t>(1)}, {"vg1", objects}}));

    EXPECT_EQ(static_cast<uint8_t>(INDICATOR_ID_NODE_IDENTIFY + 1), get_group.child_by_type(GET_INDICATOR_ID).desired<uint8_t>());
}

// Interview Indicator Report: mismatched Indicator ID leaves the outstanding Get unchanged.
TEST_F(IndicatorCommandClassTest, ReportInterviewIgnoresMismatchedIndicatorId)
{
    open_interview_window(INDICATOR_VERSION_2);
    auto get_group = peer_endpoint.emplace_node(GET_GROUP);
    get_group.emplace_node(GET_INDICATOR_ID).set_desired(INDICATOR_ID_NODE_IDENTIFY);

    indicator_report_vg1_t objects {{INDICATOR_ID_NODE_IDENTIFY + 2, PROPERTY_ON_OFF_PERIOD, TEST_PROPERTY_VALUE}};
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_report_parsed(nullptr, peer_endpoint, {{"vg1", objects}}));
    EXPECT_EQ(INDICATOR_ID_NODE_IDENTIFY, get_group.child_by_type(GET_INDICATOR_ID).desired<uint8_t>());
}

// Interview Indicator Report: empty VG1 with expected ID NA is accepted.
TEST_F(IndicatorCommandClassTest, ReportInterviewAcceptsEmptyVg1ForNaExpectedId)
{
    open_interview_window(INDICATOR_VERSION_2);
    auto get_group = peer_endpoint.emplace_node(GET_GROUP);
    get_group.emplace_node(GET_INDICATOR_ID).set_desired(INDICATOR_ID_NA);
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_report_parsed(nullptr, peer_endpoint, {{"vg1", indicator_report_vg1_t {}}}));
}

// Interview Indicator Report: empty VG1 with non-zero expected ID returns SL_STATUS_EMPTY.
TEST_F(IndicatorCommandClassTest, ReportInterviewEmptyVg1FailsForNonZeroExpectedId)
{
    open_interview_window(INDICATOR_VERSION_2);
    auto get_group = peer_endpoint.emplace_node(GET_GROUP);
    get_group.emplace_node(GET_INDICATOR_ID).set_desired(INDICATOR_ID_NODE_IDENTIFY);
    EXPECT_EQ(SL_STATUS_EMPTY, core().on_indicator_report_parsed(nullptr, peer_endpoint, {{"vg1", indicator_report_vg1_t {}}}));
}

// Outgoing Indicator Get encodes the desired Indicator ID after the command header.
TEST_F(IndicatorCommandClassTest, GetRequestedEncodesIndicatorId)
{
    set_peer_version(INDICATOR_VERSION_2);
    auto group = peer_endpoint.emplace_node(GET_GROUP);
    group.emplace_node(GET_INDICATOR_ID).set_desired(INDICATOR_ID_NODE_IDENTIFY);

    uint8_t data[FRAME_CAPACITY] {};
    uint16_t length = EMPTY_FRAME_LENGTH;
    zwave_frame_generator generator {INDICATOR_CC_ID};
    generator.initialize_frame(INDICATOR_GET_COMMAND, data, &length);
    command_class_indicator_core::get_requested_args args {group, &generator};
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_get_requested(args, data, &length));

    const std::vector<uint8_t> expected {INDICATOR_CC_ID, INDICATOR_GET_COMMAND, INDICATOR_ID_NODE_IDENTIFY};
    EXPECT_EQ(expected, std::vector<uint8_t>(data, data + length));
}

// Outgoing Indicator Get without desired Indicator ID is not ready.
TEST_F(IndicatorCommandClassTest, GetRequestedNotReadyWithoutDesiredId)
{
    set_peer_version(INDICATOR_VERSION_2);
    auto group = peer_endpoint.emplace_node(GET_GROUP);
    uint8_t data[FRAME_CAPACITY] {};
    uint16_t length = EMPTY_FRAME_LENGTH;
    zwave_frame_generator generator {INDICATOR_CC_ID};
    generator.initialize_frame(INDICATOR_GET_COMMAND, data, &length);
    command_class_indicator_core::get_requested_args args {group, &generator};
    EXPECT_EQ(SL_STATUS_NOT_READY, core().on_indicator_get_requested(args, data, &length));
}

// Outgoing Indicator Set with object count zero omits the VG1 field.
TEST_F(IndicatorCommandClassTest, SetRequestedObjectCountZeroOmitsVg1)
{
    set_peer_version(INDICATOR_VERSION_2);
    auto group = peer_endpoint.emplace_node(SET_GROUP);
    group.emplace_node(SET_INDICATOR_0).set_desired(V1_VALUE_OFF);
    group.emplace_node(SET_OBJECT_COUNT).set_desired(static_cast<uint8_t>(0));

    uint8_t data[FRAME_CAPACITY] {};
    uint16_t length = EMPTY_FRAME_LENGTH;
    zwave_frame_generator generator {INDICATOR_CC_ID};
    generator.initialize_frame(INDICATOR_SET_COMMAND, data, &length);
    command_class_indicator_core::set_requested_args args {group, &generator};
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_set_requested(args, data, &length));

    const std::vector<uint8_t> expected {INDICATOR_CC_ID, INDICATOR_SET_COMMAND, V1_VALUE_OFF, static_cast<uint8_t>(0)};
    EXPECT_EQ(expected, std::vector<uint8_t>(data, data + length));
}

// Outgoing Indicator Set with objects appends the VG1 triplets.
TEST_F(IndicatorCommandClassTest, SetRequestedEncodesVg1Objects)
{
    set_peer_version(INDICATOR_VERSION_2);
    auto group = peer_endpoint.emplace_node(SET_GROUP);
    group.emplace_node(SET_INDICATOR_0).set_desired(V1_VALUE_OFF);
    group.emplace_node(SET_OBJECT_COUNT).set_desired(NODE_IDENTIFY_PROPERTY_COUNT);
    const indicator_set_vg1_t items {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_PERIOD, TEST_PROPERTY_VALUE}};
    group.emplace_node(SET_VG1).set_desired(items);

    uint8_t data[FRAME_CAPACITY] {};
    uint16_t length = EMPTY_FRAME_LENGTH;
    zwave_frame_generator generator {INDICATOR_CC_ID};
    generator.initialize_frame(INDICATOR_SET_COMMAND, data, &length);
    command_class_indicator_core::set_requested_args args {group, &generator};
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_set_requested(args, data, &length));

    // Spec 2026B Indicator Set VG1 object order is Indicator ID, Property ID, Value.
    const std::vector<uint8_t> expected {INDICATOR_CC_ID, INDICATOR_SET_COMMAND, V1_VALUE_OFF, NODE_IDENTIFY_PROPERTY_COUNT, INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_PERIOD, TEST_PROPERTY_VALUE};
    EXPECT_EQ(expected, std::vector<uint8_t>(data, data + length));
}

// Outgoing Supported Get and Description Get encode the desired Indicator ID (v2 / v4).
TEST_F(IndicatorCommandClassTest, SupportedAndDescriptionGetEncodeIndicatorId)
{
    set_peer_version(INDICATOR_VERSION_4);
    auto supported_group = peer_endpoint.emplace_node(SUPPORTED_GET_GROUP);
    supported_group.emplace_node(SUPPORTED_GET_ID).set_desired(INDICATOR_ID_NA);
    auto description_group = peer_endpoint.emplace_node(DESCRIPTION_GET_GROUP);
    description_group.emplace_node(DESCRIPTION_GET_ID).set_desired(MANUFACTURER_INDICATOR_ID);

    uint8_t data[FRAME_CAPACITY] {};
    uint16_t length = EMPTY_FRAME_LENGTH;
    zwave_frame_generator generator {INDICATOR_CC_ID};
    generator.initialize_frame(INDICATOR_SUPPORTED_GET, data, &length);
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_supported_get_requested({supported_group, &generator}, data, &length));
    EXPECT_EQ((std::vector<uint8_t> {INDICATOR_CC_ID, INDICATOR_SUPPORTED_GET, INDICATOR_ID_NA}), std::vector<uint8_t>(data, data + length));

    length = EMPTY_FRAME_LENGTH;
    generator.initialize_frame(INDICATOR_DESCRIPTION_GET, data, &length);
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_description_get_requested({description_group, &generator}, data, &length));
    EXPECT_EQ((std::vector<uint8_t> {INDICATOR_CC_ID, INDICATOR_DESCRIPTION_GET, MANUFACTURER_INDICATOR_ID}), std::vector<uint8_t>(data, data + length));
}

// Support role: Supported Report for Indicator ID 0x00 advertises Node Identify 0x50 and property mask 0x38.
TEST_F(IndicatorCommandClassTest, SupportSupportedReportAdvertisesNodeIdentify)
{
    zwave_frame_generator_standalone report_frame;
    report_frame.add_header(INDICATOR_CC_ID, INDICATOR_SUPPORTED_REPORT);
    std::vector<uint8_t> frame;
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_supported_get_support_requested(nullptr, {{"indicator_id", INDICATOR_ID_NA}}, report_frame, frame));

    const std::vector<uint8_t> expected {INDICATOR_CC_ID, INDICATOR_SUPPORTED_REPORT, INDICATOR_ID_NODE_IDENTIFY, INDICATOR_ID_NA, NODE_IDENTIFY_BITMASK_LENGTH, NODE_IDENTIFY_SUPPORTED_PROPERTIES_MASK};
    EXPECT_EQ(expected, frame);
}

// Support role: unsupported Indicator ID returns all-zero Supported Report fields per v2 fallback.
TEST_F(IndicatorCommandClassTest, SupportSupportedReportUnsupportedIdAllZero)
{
    constexpr uint8_t UNSUPPORTED_ID = 0x42;
    zwave_frame_generator_standalone report_frame;
    report_frame.add_header(INDICATOR_CC_ID, INDICATOR_SUPPORTED_REPORT);
    std::vector<uint8_t> frame;
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_supported_get_support_requested(nullptr, {{"indicator_id", UNSUPPORTED_ID}}, report_frame, frame));
    const std::vector<uint8_t> expected {INDICATOR_CC_ID, INDICATOR_SUPPORTED_REPORT, INDICATOR_ID_NA, INDICATOR_ID_NA, PROPERTY_SUPPORTED_BITMASK_LENGTH_NONE};
    EXPECT_EQ(expected, frame);
}

// Support role: Indicator Report for Node Identify echoes stored property values with defaults for missing props.
TEST_F(IndicatorCommandClassTest, SupportIndicatorReportEchoesStoredValues)
{
    auto report_group = zpc_endpoint.emplace_node(REPORT_GROUP);
    indicator_report_vg1_t stored {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_PERIOD, TEST_PROPERTY_VALUE}};
    report_group.emplace_node(REPORT_VG1).set_reported(stored);

    zwave_frame_generator_standalone report_frame;
    report_frame.add_header(INDICATOR_CC_ID, INDICATOR_REPORT_COMMAND);
    std::vector<uint8_t> frame;
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_get_support_requested(&zpc_connection, {{"indicator_id", INDICATOR_ID_NODE_IDENTIFY}}, report_frame, frame));

    std::vector<uint8_t> expected {INDICATOR_CC_ID,
                                   INDICATOR_REPORT_COMMAND,
                                   INDICATOR_0_VALUE_V2_PLUS,
                                   NODE_IDENTIFY_PROPERTY_COUNT,
                                   INDICATOR_ID_NODE_IDENTIFY,
                                   PROPERTY_ON_OFF_PERIOD,
                                   TEST_PROPERTY_VALUE,
                                   INDICATOR_ID_NODE_IDENTIFY,
                                   PROPERTY_ON_OFF_CYCLES,
                                   PROPERTY_VALUE_DEFAULT,
                                   INDICATOR_ID_NODE_IDENTIFY,
                                   PROPERTY_ONE_TIME_PERIOD,
                                   PROPERTY_VALUE_DEFAULT};
    EXPECT_EQ(expected, frame);
}

// Support role: unsupported Indicator Get returns one object with Property ID and Value 0x00.
TEST_F(IndicatorCommandClassTest, SupportIndicatorReportUnsupportedIdFallbackObject)
{
    constexpr uint8_t UNSUPPORTED_ID = 0x42;
    zwave_frame_generator_standalone report_frame;
    report_frame.add_header(INDICATOR_CC_ID, INDICATOR_REPORT_COMMAND);
    std::vector<uint8_t> frame;
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_get_support_requested(&zpc_connection, {{"indicator_id", UNSUPPORTED_ID}}, report_frame, frame));

    const std::vector<uint8_t> expected {INDICATOR_CC_ID, INDICATOR_REPORT_COMMAND, INDICATOR_0_VALUE_V2_PLUS, UNSUPPORTED_INDICATOR_OBJECT_COUNT, UNSUPPORTED_ID, UNSUPPORTED_INDICATOR_PROPERTY_ID, UNSUPPORTED_INDICATOR_VALUE};
    EXPECT_EQ(expected, frame);
}

// Support role: Description Report returns requested ID and Description Length 0 for non-manufacturer IDs.
TEST_F(IndicatorCommandClassTest, SupportDescriptionReportLengthZero)
{
    zwave_frame_generator_standalone report_frame;
    report_frame.add_header(INDICATOR_CC_ID, INDICATOR_DESCRIPTION_REPORT);
    std::vector<uint8_t> frame;
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_description_get_support_requested(nullptr, {{"indicator_id", INDICATOR_ID_NODE_IDENTIFY}}, report_frame, frame));
    const std::vector<uint8_t> expected {INDICATOR_CC_ID, INDICATOR_DESCRIPTION_REPORT, INDICATOR_ID_NODE_IDENTIFY, INDICATOR_DESCRIPTION_LENGTH_NONE};
    EXPECT_EQ(expected, frame);
}

// Support role: Indicator Set with invalid ZPC endpoint mapping fails without storing state.
TEST_F(IndicatorCommandClassTest, SupportSetReceivedFailsWithoutZpcEndpoint)
{
    zwave_controller_connection_info_t bad {};
    bad.local.endpoint_id = 0x7F;
    EXPECT_EQ(SL_STATUS_FAIL, core().on_indicator_set_support_received(&bad, {{"vg1", indicator_set_vg1_t {}}}));
}

// Spec 2026B Indicator CC v3 compatibility: wire format unchanged from v2 for Indicator Report.
TEST_F(IndicatorCommandClassTest, ReportV3UsesV2WireFormat)
{
    set_peer_version(INDICATOR_VERSION_3);
    indicator_report_vg1_t objects {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ONE_TIME_PERIOD, TEST_PROPERTY_VALUE}};
    ASSERT_EQ(SL_STATUS_OK, control_frame(make_v2_report_frame(INDICATOR_0_VALUE_V2_PLUS, objects)));
    const auto stored = peer_endpoint.child_by_type(REPORT_GROUP).child_by_type(REPORT_VG1).reported<indicator_report_vg1_t>();
    ASSERT_EQ(1u, stored.size());
    EXPECT_EQ(TEST_PROPERTY_VALUE, stored.front().value);
}

// MQTT IndicatorGet writes the desired Indicator ID and starts resolution on the Get group.
TEST_F(IndicatorCommandClassTest, MqttIndicatorGetSetsDesiredId)
{
    const std::string payload = R"({"indicator_id":"0x50"})";
    ASSERT_EQ(SL_STATUS_OK, command_class_indicator_mqtt::mqtt_on_indicator_get_command(peer_endpoint, payload));
    auto get_group = peer_endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(INDICATOR_ID_NODE_IDENTIFY, get_group.child_by_type(GET_INDICATOR_ID).desired<uint8_t>());
}

// MQTT IndicatorSet with object count greater than zero stores VG1 desired values.
TEST_F(IndicatorCommandClassTest, MqttIndicatorSetStoresDesiredValues)
{
    const std::string payload = R"({"indicator_0_value":"0x00","properties1":{"indicator_object_count":"0x01"},"vg1":[{"indicator_id":"0x50","property_id":"0x03","value":"0x0A"}]})";
    ASSERT_EQ(SL_STATUS_OK, command_class_indicator_mqtt::mqtt_on_indicator_set_command(peer_endpoint, payload));
    auto set_group = peer_endpoint.child_by_type(SET_GROUP);
    ASSERT_TRUE(set_group.is_valid());
    EXPECT_EQ(V1_VALUE_OFF, set_group.child_by_type(SET_INDICATOR_0).desired<uint8_t>());
    EXPECT_EQ(static_cast<uint8_t>(1), set_group.child_by_type(SET_OBJECT_COUNT).desired<uint8_t>());
    const auto vg1 = set_group.child_by_type(SET_VG1).desired<indicator_set_vg1_t>();
    ASSERT_EQ(1u, vg1.size());
    EXPECT_EQ(TEST_PROPERTY_VALUE, vg1.front().value);
}

// MQTT parse errors do not create desired attributes.
TEST_F(IndicatorCommandClassTest, MqttIndicatorGetRejectsInvalidPayload)
{
    EXPECT_NE(SL_STATUS_OK, command_class_indicator_mqtt::mqtt_on_indicator_get_command(peer_endpoint, R"({"not_indicator_id":1})"));
    EXPECT_FALSE(peer_endpoint.child_by_type(GET_GROUP).is_valid());
}

// Outgoing Indicator Set without indicator_0_value desired returns NOT_READY.
TEST_F(IndicatorCommandClassTest, SetRequestedNotReadyWithoutIndicator0Value)
{
    set_peer_version(INDICATOR_VERSION_2);
    auto group = peer_endpoint.emplace_node(SET_GROUP);
    group.emplace_node(SET_OBJECT_COUNT).set_desired(static_cast<uint8_t>(0));
    uint8_t data[FRAME_CAPACITY] {};
    uint16_t length = EMPTY_FRAME_LENGTH;
    zwave_frame_generator generator {INDICATOR_CC_ID};
    generator.initialize_frame(INDICATOR_SET_COMMAND, data, &length);
    EXPECT_EQ(SL_STATUS_NOT_READY, core().on_indicator_set_requested({group, &generator}, data, &length));
}

// Outgoing Supported Get without desired indicator ID returns NOT_READY.
TEST_F(IndicatorCommandClassTest, SupportedGetRequestedNotReadyWithoutDesiredId)
{
    set_peer_version(INDICATOR_VERSION_2);
    auto group = peer_endpoint.emplace_node(SUPPORTED_GET_GROUP);
    uint8_t data[FRAME_CAPACITY] {};
    uint16_t length = EMPTY_FRAME_LENGTH;
    zwave_frame_generator generator {INDICATOR_CC_ID};
    generator.initialize_frame(INDICATOR_SUPPORTED_GET, data, &length);
    EXPECT_EQ(SL_STATUS_NOT_READY, core().on_indicator_supported_get_requested({group, &generator}, data, &length));
}

// Supported Report store persists bitmask bytes on the peer endpoint.
TEST_F(IndicatorCommandClassTest, SupportedReportStorePersistsBitmask)
{
    const std::vector<uint8_t> mask {NODE_IDENTIFY_SUPPORTED_PROPERTIES_MASK};
    ASSERT_EQ(SL_STATUS_OK, store().on_indicator_supported_report_received_store(peer_endpoint, {{"indicator_id", INDICATOR_ID_NODE_IDENTIFY}, {"next_indicator_id", INDICATOR_ID_NA}, {"property_supported_bit_mask_length", NODE_IDENTIFY_BITMASK_LENGTH}, {"property_supported_bit_mask", mask}}));
    const auto stored = peer_endpoint.child_by_type(SUPPORTED_REPORT_GROUP).child_by_type(static_cast<attribute_store_type_t>(indicator_supported_report_group_attributes_t::property_supported_bit_mask)).reported<std::vector<uint8_t>>();
    EXPECT_EQ(mask, stored);
}

// Parsed Supported Report while interview is closed is a no-op on the indicator list.
TEST_F(IndicatorCommandClassTest, SupportedReportParsedIgnoresWhenInterviewClosed)
{
    const command_class_indicator_attribute_map_t payload {{"indicator_id", INDICATOR_ID_NODE_IDENTIFY}, {"next_indicator_id", INDICATOR_ID_NA}};
    EXPECT_EQ(SL_STATUS_OK, core().on_indicator_supported_report_parsed(nullptr, peer_endpoint, payload));
    EXPECT_FALSE(peer_endpoint.child_by_type(SUPPORTED_LIST_GROUP).is_valid());
}

// MQTT Supported Get and Description Get commands set desired indicator IDs.
TEST_F(IndicatorCommandClassTest, MqttSupportedAndDescriptionGetSetDesiredId)
{
    ASSERT_EQ(SL_STATUS_OK, command_class_indicator_mqtt::mqtt_on_indicator_supported_get_command(peer_endpoint, R"({"indicator_id":"0x00"})"));
    EXPECT_EQ(INDICATOR_ID_NA, peer_endpoint.child_by_type(SUPPORTED_GET_GROUP).child_by_type(SUPPORTED_GET_ID).desired<uint8_t>());

    ASSERT_EQ(SL_STATUS_OK, command_class_indicator_mqtt::mqtt_on_indicator_description_get_command(peer_endpoint, R"({"indicator_id":"0x85"})"));
    EXPECT_EQ(MANUFACTURER_INDICATOR_ID, peer_endpoint.child_by_type(DESCRIPTION_GET_GROUP).child_by_type(DESCRIPTION_GET_ID).desired<uint8_t>());
}

// Parsed Supported Report: list already reported → no further interview scheduling.
TEST_F(IndicatorCommandClassTest, SupportedReportParsedSkipsWhenListAlreadyReported)
{
    open_interview_window(INDICATOR_VERSION_2);
    auto list = peer_endpoint.child_by_type(SUPPORTED_LIST_GROUP).child_by_type(SUPPORTED_LIST);
    list.set_reported<std::vector<uint8_t>>({INDICATOR_ID_NODE_IDENTIFY});
    const command_class_indicator_attribute_map_t payload {{"indicator_id", INDICATOR_ID_NODE_IDENTIFY}, {"next_indicator_id", INDICATOR_ID_NA}};
    EXPECT_EQ(SL_STATUS_OK, core().on_indicator_supported_report_parsed(nullptr, peer_endpoint, payload));
    EXPECT_FALSE(peer_endpoint.child_by_type(GET_GROUP).is_valid());
}

// Parsed Indicator Report with no outstanding Get group is a no-op.
TEST_F(IndicatorCommandClassTest, ReportInterviewNoOpWithoutGetGroup)
{
    open_interview_window(INDICATOR_VERSION_2);
    EXPECT_EQ(SL_STATUS_OK, core().on_indicator_report_parsed(nullptr, peer_endpoint, {{"vg1", indicator_report_vg1_t {}}}));
}

// Outgoing Indicator Set without object_count desired returns NOT_READY.
TEST_F(IndicatorCommandClassTest, SetRequestedNotReadyWithoutObjectCount)
{
    set_peer_version(INDICATOR_VERSION_2);
    auto group = peer_endpoint.emplace_node(SET_GROUP);
    group.emplace_node(SET_INDICATOR_0).set_desired(V1_VALUE_OFF);
    uint8_t data[FRAME_CAPACITY] {};
    uint16_t length = EMPTY_FRAME_LENGTH;
    zwave_frame_generator generator {INDICATOR_CC_ID};
    generator.initialize_frame(INDICATOR_SET_COMMAND, data, &length);
    EXPECT_EQ(SL_STATUS_NOT_READY, core().on_indicator_set_requested({group, &generator}, data, &length));
}

// Outgoing Indicator Set with count > 0 but missing VG1 desired returns NOT_READY.
TEST_F(IndicatorCommandClassTest, SetRequestedNotReadyWithoutVg1WhenObjectsExpected)
{
    set_peer_version(INDICATOR_VERSION_2);
    auto group = peer_endpoint.emplace_node(SET_GROUP);
    group.emplace_node(SET_INDICATOR_0).set_desired(V1_VALUE_OFF);
    group.emplace_node(SET_OBJECT_COUNT).set_desired(static_cast<uint8_t>(1));
    uint8_t data[FRAME_CAPACITY] {};
    uint16_t length = EMPTY_FRAME_LENGTH;
    zwave_frame_generator generator {INDICATOR_CC_ID};
    generator.initialize_frame(INDICATOR_SET_COMMAND, data, &length);
    EXPECT_EQ(SL_STATUS_NOT_READY, core().on_indicator_set_requested({group, &generator}, data, &length));
}

// Outgoing Description Get without desired indicator ID returns NOT_READY.
TEST_F(IndicatorCommandClassTest, DescriptionGetRequestedNotReadyWithoutDesiredId)
{
    set_peer_version(INDICATOR_VERSION_4);
    auto group = peer_endpoint.emplace_node(DESCRIPTION_GET_GROUP);
    uint8_t data[FRAME_CAPACITY] {};
    uint16_t length = EMPTY_FRAME_LENGTH;
    zwave_frame_generator generator {INDICATOR_CC_ID};
    generator.initialize_frame(INDICATOR_DESCRIPTION_GET, data, &length);
    EXPECT_EQ(SL_STATUS_NOT_READY, core().on_indicator_description_get_requested({group, &generator}, data, &length));
}

// Support role: Indicator Get with invalid ZPC endpoint mapping fails before assembling the report.
TEST_F(IndicatorCommandClassTest, SupportIndicatorGetFailsWithoutZpcEndpoint)
{
    zwave_controller_connection_info_t bad {};
    bad.local.endpoint_id = 0x7F;
    zwave_frame_generator_standalone report_frame;
    report_frame.add_header(INDICATOR_CC_ID, INDICATOR_REPORT_COMMAND);
    std::vector<uint8_t> frame;
    EXPECT_EQ(SL_STATUS_FAIL, core().on_indicator_get_support_requested(&bad, {{"indicator_id", INDICATOR_ID_NODE_IDENTIFY}}, report_frame, frame));
}

// Support role: incoming Indicator Set merges VG1, applies default property values, and stores reported state.
TEST_F(IndicatorCommandClassTest, SupportSetReceivedMergesVg1AndStoresReported)
{
    indicator_set_vg1_t incoming {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_PERIOD, TEST_PROPERTY_VALUE}};
    const auto frame = make_indicator_set_frame(V1_VALUE_OFF, static_cast<uint8_t>(incoming.size()), incoming);
    ASSERT_EQ(SL_STATUS_OK, support_frame(frame));

    auto report_group = zpc_endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(report_group.is_valid());
    const auto stored = report_group.child_by_type(REPORT_VG1).reported<indicator_report_vg1_t>();
    ASSERT_GE(stored.size(), NODE_IDENTIFY_PROPERTY_COUNT);
    bool found_period = false;
    for (const auto &item: stored) {
        if (item.property_id == PROPERTY_ON_OFF_PERIOD) {
            EXPECT_EQ(TEST_PROPERTY_VALUE, item.value);
            found_period = true;
        }
    }
    EXPECT_TRUE(found_period);
}

// Support role: Indicator Set with AGI lifeline destinations queries AGI (node + endpoint associations).
TEST_F(IndicatorCommandClassTest, SupportSetReceivedSendsLifelineWhenAgiReturnsDestinations)
{
    constexpr zwave_node_id_t LIFELINE_NODE  = 5;
    constexpr uint8_t LIFELINE_ENDPOINT_BYTE = 0x81;

    EXPECT_CALL(agi(), get_lifeline_destinations(testing::_, testing::_)).WillOnce([LIFELINE_NODE, LIFELINE_ENDPOINT_BYTE](const auto &, auto &result) {
        result.node_ids.push_back(LIFELINE_NODE);
        result.endpoint_associations.push_back({LIFELINE_NODE, LIFELINE_ENDPOINT_BYTE});
        return SL_STATUS_OK;
    });

    indicator_set_vg1_t incoming {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_CYCLES, TEST_PROPERTY_VALUE}};
    ASSERT_EQ(SL_STATUS_OK, support_frame(make_indicator_set_frame(V1_VALUE_OFF, static_cast<uint8_t>(1), incoming)));
}

// Lifeline query failure still accepts the Set, and AGI is queried once.
TEST_F(IndicatorCommandClassTest, SupportSetReceivedSkipsLifelineWhenAgiFails)
{
    EXPECT_CALL(agi(), get_lifeline_destinations(testing::_, testing::_)).WillOnce(testing::Return(SL_STATUS_FAIL));

    indicator_set_vg1_t incoming {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ONE_TIME_PERIOD, TEST_PROPERTY_VALUE}};
    EXPECT_EQ(SL_STATUS_OK, support_frame(make_indicator_set_frame(V1_VALUE_OFF, static_cast<uint8_t>(1), incoming)));
}

// MQTT handlers reject malformed JSON for Set / Supported Get / Description Get.
TEST_F(IndicatorCommandClassTest, MqttRejectsInvalidSetSupportedAndDescriptionPayloads)
{
    EXPECT_NE(SL_STATUS_OK, command_class_indicator_mqtt::mqtt_on_indicator_set_command(peer_endpoint, R"({"indicator_0_value":"0x00"})"));
    EXPECT_NE(SL_STATUS_OK, command_class_indicator_mqtt::mqtt_on_indicator_supported_get_command(peer_endpoint, R"({})"));
    EXPECT_NE(SL_STATUS_OK, command_class_indicator_mqtt::mqtt_on_indicator_description_get_command(peer_endpoint, R"({"indicator_id":true})"));
}

// Incoming Supported Report via control_handler stores fields and publishes MQTT report path.
TEST_F(IndicatorCommandClassTest, ControlHandlerSupportedReportStoresAndParses)
{
    set_peer_version(INDICATOR_VERSION_2);
    const std::vector<uint8_t> mask {NODE_IDENTIFY_SUPPORTED_PROPERTIES_MASK};
    ASSERT_EQ(SL_STATUS_OK, control_frame(make_supported_report_wire_frame(INDICATOR_ID_NODE_IDENTIFY, INDICATOR_ID_NA, NODE_IDENTIFY_BITMASK_LENGTH, mask)));
    EXPECT_EQ(INDICATOR_ID_NODE_IDENTIFY, peer_endpoint.child_by_type(SUPPORTED_REPORT_GROUP).child_by_type(static_cast<attribute_store_type_t>(indicator_supported_report_group_attributes_t::indicator_id)).reported<uint8_t>());
}

// Support handler wires Get / Supported Get / Description Get to assemble frames.
TEST_F(IndicatorCommandClassTest, SupportHandlerGetCommandsReturnOk)
{
    EXPECT_EQ(SL_STATUS_OK, support_frame(std::vector<uint8_t> {INDICATOR_CC_ID, INDICATOR_GET_COMMAND, INDICATOR_ID_NODE_IDENTIFY}));
    EXPECT_EQ(SL_STATUS_OK, support_frame(std::vector<uint8_t> {INDICATOR_CC_ID, INDICATOR_SUPPORTED_GET, INDICATOR_ID_NA}));
    EXPECT_EQ(SL_STATUS_OK, support_frame(std::vector<uint8_t> {INDICATOR_CC_ID, INDICATOR_DESCRIPTION_GET, INDICATOR_ID_NODE_IDENTIFY}));
}

// Unknown command in control handler returns NOT_SUPPORTED.
TEST_F(IndicatorCommandClassTest, ControlHandlerRejectsUnknownCommand)
{
    EXPECT_EQ(SL_STATUS_NOT_SUPPORTED, control_frame(std::vector<uint8_t> {INDICATOR_CC_ID, 0xFE}));
}

// Parsed Supported Report: duplicate Indicator ID in the chain does not append twice.
TEST_F(IndicatorCommandClassTest, SupportedReportParsedSkipsDuplicateIndicatorId)
{
    open_interview_window(INDICATOR_VERSION_2);
    auto list = peer_endpoint.child_by_type(SUPPORTED_LIST_GROUP).child_by_type(SUPPORTED_LIST);
    list.set_desired<std::vector<uint8_t>>({INDICATOR_ID_NODE_IDENTIFY});
    const command_class_indicator_attribute_map_t payload {{"indicator_id", INDICATOR_ID_NODE_IDENTIFY}, {"next_indicator_id", INDICATOR_ID_NA}};
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_supported_report_parsed(nullptr, peer_endpoint, payload));
    EXPECT_EQ(std::vector<uint8_t>({INDICATOR_ID_NODE_IDENTIFY}), list.desired<std::vector<uint8_t>>());
}

// Parsed Supported Report: empty supported ID list finalizes without scheduling Indicator Get.
TEST_F(IndicatorCommandClassTest, SupportedReportFinalizesWithEmptySupportedList)
{
    open_interview_window(INDICATOR_VERSION_2);
    const command_class_indicator_attribute_map_t payload {{"indicator_id", INDICATOR_ID_NA}, {"next_indicator_id", INDICATOR_ID_NA}};
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_supported_report_parsed(nullptr, peer_endpoint, payload));
    EXPECT_FALSE(peer_endpoint.child_by_type(GET_GROUP).is_valid());
}

// Support role: Indicator Set updates an existing stored property value instead of appending a duplicate.
TEST_F(IndicatorCommandClassTest, SupportSetReceivedUpdatesExistingVg1Property)
{
    constexpr uint8_t UPDATED_VALUE = 0x1B;
    auto report_group               = zpc_endpoint.emplace_node(REPORT_GROUP);
    report_group.emplace_node(REPORT_VG1).set_reported(indicator_report_vg1_t {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_PERIOD, PROPERTY_VALUE_DEFAULT}});

    indicator_set_vg1_t incoming {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_PERIOD, UPDATED_VALUE}};
    ASSERT_EQ(SL_STATUS_OK, support_frame(make_indicator_set_frame(V1_VALUE_OFF, static_cast<uint8_t>(1), incoming)));

    const auto stored = zpc_endpoint.child_by_type(REPORT_GROUP).child_by_type(REPORT_VG1).reported<indicator_report_vg1_t>();
    auto period       = std::find_if(stored.begin(), stored.end(), [](const auto &item) { return item.property_id == PROPERTY_ON_OFF_PERIOD; });
    ASSERT_NE(stored.end(), period);
    EXPECT_EQ(UPDATED_VALUE, period->value);
}

// Support role: VG1 objects for non–Node Identify Indicator IDs are ignored.
TEST_F(IndicatorCommandClassTest, SupportSetReceivedIgnoresNonNodeIdentifyVg1)
{
    constexpr uint8_t IGNORED_INDICATOR = 0x42;
    indicator_set_vg1_t incoming {{IGNORED_INDICATOR, PROPERTY_ON_OFF_PERIOD, TEST_PROPERTY_VALUE}};
    ASSERT_EQ(SL_STATUS_OK, support_frame(make_indicator_set_frame(V1_VALUE_OFF, static_cast<uint8_t>(1), incoming)));
    EXPECT_FALSE(zpc_endpoint.child_by_type(REPORT_GROUP).child_by_type(REPORT_VG1).reported_exists());
}

// Support role: object count zero skips default Node Identify property fill.
TEST_F(IndicatorCommandClassTest, SupportSetObjectCountZeroSkipsVg1Defaults)
{
    ASSERT_EQ(SL_STATUS_OK, support_frame(make_indicator_set_frame(V1_VALUE_OFF, static_cast<uint8_t>(0), {})));
    EXPECT_FALSE(zpc_endpoint.child_by_type(REPORT_GROUP).child_by_type(REPORT_VG1).reported_exists());
}

// Support role: Indicator Report with no stored VG1 uses default property values.
TEST_F(IndicatorCommandClassTest, SupportIndicatorReportDefaultsWhenNothingStored)
{
    zwave_frame_generator_standalone report_frame;
    report_frame.add_header(INDICATOR_CC_ID, INDICATOR_REPORT_COMMAND);
    std::vector<uint8_t> frame;
    ASSERT_EQ(SL_STATUS_OK, core().on_indicator_get_support_requested(&zpc_connection, {{"indicator_id", INDICATOR_ID_NA}}, report_frame, frame));
    EXPECT_EQ(PROPERTY_VALUE_DEFAULT, frame[6]);
}

// Interview Indicator Report with no supported list still accepts a matching VG1.
TEST_F(IndicatorCommandClassTest, ReportInterviewCompletesWithoutSupportedList)
{
    open_interview_window(INDICATOR_VERSION_1);
    auto get_group = peer_endpoint.emplace_node(GET_GROUP);
    get_group.emplace_node(GET_INDICATOR_ID).set_desired(INDICATOR_ID_NODE_IDENTIFY);
    indicator_report_vg1_t objects {{INDICATOR_ID_NODE_IDENTIFY, PROPERTY_ON_OFF_PERIOD, TEST_PROPERTY_VALUE}};
    EXPECT_EQ(SL_STATUS_OK, core().on_indicator_report_parsed(nullptr, peer_endpoint, {{"vg1", objects}}));
}

// MQTT IndicatorSet with object count zero does not create a VG1 desired attribute.
TEST_F(IndicatorCommandClassTest, MqttIndicatorSetObjectCountZeroOmitsVg1)
{
    ASSERT_EQ(SL_STATUS_OK, command_class_indicator_mqtt::mqtt_on_indicator_set_command(peer_endpoint, R"({"indicator_0_value":"0x00","properties1":{"indicator_object_count":"0x00"},"vg1":[]})"));
    auto set_group = peer_endpoint.child_by_type(SET_GROUP);
    ASSERT_TRUE(set_group.is_valid());
    EXPECT_EQ(static_cast<uint8_t>(0), set_group.child_by_type(SET_OBJECT_COUNT).desired<uint8_t>());
    EXPECT_FALSE(set_group.child_by_type(SET_VG1).is_valid());
}
