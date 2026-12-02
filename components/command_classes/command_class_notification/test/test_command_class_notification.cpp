/******************************************************************************
 * # License
 * <b>Copyright 2026 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and governed by the
 * sections of the MSLA applicable to Source Code.
 *
 ******************************************************************************/
#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <future>
#include <string>
#include <vector>

#include "attribute.hpp"
#include "attribute_store.h"
#include "attribute_store_fixt.h"
#include "command_class_notification.hpp"
#include "command_class_notification_attribute_store.hpp"
#include "command_class_notification_constants.hpp"
#include "command_class_notification_core.hpp"
#include "command_class_notification_generated_types.hpp"
#include "command_class_notification_mqtt.hpp"
#include "command_class_association_grp_info_constants.hpp"
#include "command_class_association_grp_info_events.hpp"
#include "command_class_association_grp_info_types.hpp"
#include "component_connector.hpp"
#include "component_connector_common_events.hpp"
#include "component_connector_types.hpp"
#include "mock_notification_connectors.hpp"
#include "zwave_command_class_base.h"
#include "zwave_frame_generator.hpp"
using namespace zwave_command_class;
using namespace zwave_command_class::command_class_notification_constants;
using namespace zwave_command_class::command_class_notification_types;
using namespace zwave_command_class::test;

// Requirement IDs cite Z-Wave Specification draft-2026B (Notification / Alarm CC 0x71).

extern "C" void zwave_network_management_publish_remove_failed_report(zwave_node_id_t, const char *) {}

namespace
{
    constexpr uint8_t NOTIFICATION_CC_ID     = 0x71;
    constexpr uint8_t NOTIFICATION_GET_CMD   = 4;
    constexpr uint8_t NOTIFICATION_SET_CMD   = 6;
    constexpr uint8_t NOTIFICATION_VERSION_1 = 1;
    constexpr uint8_t NOTIFICATION_VERSION_2 = 2;
    constexpr uint8_t NOTIFICATION_VERSION_3 = 3;
    constexpr uint8_t NOTIFICATION_VERSION_4 = 4;
    constexpr uint8_t NOTIFICATION_VERSION_8 = 8;
    constexpr uint16_t TEST_NODE_ID          = 2;
    constexpr uint8_t TEST_ENDPOINT_ID       = 0;
    constexpr std::array<uint8_t, 4> TEST_HOME_ID {{0x12, 0x34, 0x56, 0x78}};
    constexpr uint8_t NOTIFICATION_TYPE_ONE                = 1;
    constexpr uint8_t NOTIFICATION_TYPE_TWO                = 2;
    constexpr uint8_t SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO = 0x06;
    constexpr uint8_t TEST_V1_ALARM_TYPE                   = 0x07;
    constexpr uint8_t TEST_V1_ALARM_LEVEL                  = 0x03;
    constexpr uint8_t TEST_NOTIFICATION_STATUS             = 0xFF;
    constexpr uint8_t TEST_NOTIFICATION_EVENT              = 0x2A;
    constexpr uint8_t TEST_SET_NOTIFICATION_STATUS         = 0xFE;
    constexpr uint8_t TEST_V8_SEQUENCE_NUMBER              = 0x42;
    constexpr uint8_t EVENT_PARAM_LENGTH_ZERO              = 0;
    constexpr uint8_t SEQUENCE_PRESENT_IN_PROPERTIES1      = 0x80;
    constexpr int CONNECTOR_DRAIN_ATTEMPTS                 = 16;
    constexpr size_t FRAME_BUFFER_SIZE                     = 32;

    const auto CC_GROUP_ATTR     = static_cast<attribute_store_type_t>(notification_cc_attributes_t::NOTIFICATION_CC_GROUP);
    const auto MODE_ATTR         = static_cast<attribute_store_type_t>(notification_cc_attributes_t::notification_mode);
    const auto GET_GROUP         = static_cast<attribute_store_type_t>(notification_get_group_attributes_t::NOTIFICATION_GET_GROUP);
    const auto SET_GROUP         = static_cast<attribute_store_type_t>(notification_set_group_attributes_t::NOTIFICATION_SET_GROUP);
    const auto REPORT_GROUP      = static_cast<attribute_store_type_t>(notification_report_group_attributes_t::NOTIFICATION_REPORT_GROUP);
    const auto SUPP_GET_GROUP    = static_cast<attribute_store_type_t>(notification_supported_get_group_attributes_t::NOTIFICATION_SUPPORTED_GET_GROUP);
    const auto SUPP_REPORT_GROUP = static_cast<attribute_store_type_t>(notification_supported_report_group_attributes_t::NOTIFICATION_SUPPORTED_REPORT_GROUP);
    const auto EVT_GET_GROUP     = static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::EVENT_SUPPORTED_GET_GROUP);
}  // namespace

class NotificationCommandClassTest : public ::testing::Test
{
    protected:
        static component_connector &async_connector()
        {
            static component_connector instance;
            return instance;
        }
        static MockNotificationAgiConnector &agi_mock()
        {
            static MockNotificationAgiConnector instance;
            return instance;
        }

        static MockNotificationAssociationConnector &association_mock()
        {
            static MockNotificationAssociationConnector instance;
            return instance;
        }

        static command_class_notification &component()
        {
            static command_class_notification instance;
            return instance;
        }

        static void ensure_connector_ready()
        {
            static const bool ready = [] {
                agi_mock().connect_events(async_connector());
                association_mock().connect_events(async_connector());
                return true;
            }();
            (void)ready;
        }

        void SetUp() override
        {
            ASSERT_EQ(SL_STATUS_OK, attribute_store_init());
            ensure_connector_ready();
            agi_mock().reset_defaults();
            association_mock().reset_defaults();
            auto root = attribute_store::attribute::root();
            auto home = root.emplace_node(ATTRIBUTE_HOME_ID, std::vector<uint8_t>(TEST_HOME_ID.begin(), TEST_HOME_ID.end()));
            auto node = home.emplace_node(ATTRIBUTE_NODE_ID, TEST_NODE_ID);
            endpoint  = node.emplace_node(ATTRIBUTE_ENDPOINT_ID, TEST_ENDPOINT_ID);
            (void)component();
        }

        void cancel_open_interview()
        {
            if (!endpoint.is_valid()) {
                return;
            }
            const component_connector_cc_interview_action_payload_t payload {static_cast<attribute_store_node_t>(endpoint), component_connector_cc_interview_action_t::cancel, nullptr};
            async_connector().fire_event(static_cast<uint32_t>(component_connector_common_events_t::COMPONENT_CONNECTOR_CC_INTERVIEW_ACTION_REQUESTED), payload);
            drain_connector();
        }

        void TearDown() override
        {
            cancel_open_interview();
            attribute_store_teardown();
        }

        // Process the shared connector queue on this thread only. Do not start() a
        // worker; that would race with drain, the attribute store, and the mock counters.
        void drain_connector(int attempts = CONNECTOR_DRAIN_ATTEMPTS)
        {
            for (int attempt = 0; attempt < attempts; ++attempt) {
                async_connector().run();
            }
        }

        void set_peer_version(uint8_t version)
        {
            endpoint.emplace_node(static_cast<attribute_store_type_t>(command_class_notification_attributes_t::supported_version)).set_reported(version);
        }

        void start_interview(uint8_t peer_version)
        {
            set_peer_version(peer_version);
            component().on_interview(endpoint, peer_version);
            drain_connector();
        }

        void finish_interview(uint8_t peer_version)
        {
            endpoint.emplace_node(ATTRIBUTE_ZWAVE_NIF, std::vector<uint8_t> {NOTIFICATION_CC_ID});
            set_peer_version(peer_version);
            const component_connector_interview_done_payload_t payload {static_cast<attribute_store_node_t>(endpoint), SL_STATUS_OK};
            auto status = async_connector().fire_event_async(static_cast<uint32_t>(component_connector_common_events_t::COMPONENT_CONNECTOR_INTERVIEW_DONE), payload);
            drain_connector();
            ASSERT_EQ(SL_STATUS_OK, status.get());
            drain_connector();
        }

        attribute_store::attribute notification_mode_node() const
        {
            auto cc_group = endpoint.child_by_type(CC_GROUP_ATTR);
            EXPECT_TRUE(cc_group.is_valid());
            return cc_group.child_by_type(MODE_ATTR);
        }

        command_class_notification_attribute_map_t supported_report_map(const std::vector<uint8_t> &bit_mask) const
        {
            command_class_notification_attribute_map_t map;
            map["number_of_bit_masks"] = static_cast<uint8_t>(bit_mask.size());
            map["bit_mask"]            = bit_mask;
            return map;
        }

        void store_supported_report(const std::vector<uint8_t> &bit_mask)
        {
            ASSERT_EQ(SL_STATUS_OK, component().on_notification_supported_report_received_store(endpoint, supported_report_map(bit_mask)));
        }

        void apply_supported_report_parsed(const std::vector<uint8_t> &bit_mask)
        {
            ASSERT_EQ(SL_STATUS_OK, component().on_notification_supported_report_parsed(nullptr, endpoint, supported_report_map(bit_mask)));
        }

        void store_and_parse_supported_report(const std::vector<uint8_t> &bit_mask)
        {
            store_supported_report(bit_mask);
            apply_supported_report_parsed(bit_mask);
        }

        command_class_notification_attribute_map_t event_supported_report_map(uint8_t notification_type, const std::vector<uint8_t> &bit_mask) const
        {
            command_class_notification_attribute_map_t map;
            map["notification_type"]   = notification_type;
            map["number_of_bit_masks"] = static_cast<uint8_t>(bit_mask.size());
            map["bit_mask"]            = bit_mask;
            return map;
        }

        void store_and_parse_event_supported_report(uint8_t notification_type, const std::vector<uint8_t> &bit_mask)
        {
            const auto map = event_supported_report_map(notification_type, bit_mask);
            ASSERT_EQ(SL_STATUS_OK, component().on_event_supported_report_received_store(endpoint, map));
            ASSERT_EQ(SL_STATUS_OK, component().on_event_supported_report_parsed(nullptr, endpoint, map));
        }

        command_class_notification_attribute_map_t notification_report_map(uint8_t notification_type, uint8_t properties1 = EVENT_PARAM_LENGTH_ZERO, uint8_t sequence_number = 0) const
        {
            command_class_notification_attribute_map_t map;
            map["v1_alarm_type"]           = TEST_V1_ALARM_TYPE;
            map["v1_alarm_level"]          = TEST_V1_ALARM_LEVEL;
            map["notification_status"]     = TEST_NOTIFICATION_STATUS;
            map["notification_type"]       = notification_type;
            map["event"]                   = TEST_NOTIFICATION_EVENT;
            map["event_parameters_length"] = static_cast<uint8_t>(properties1 & 0x1F);
            map["sequence"]                = static_cast<uint8_t>((properties1 & SEQUENCE_PRESENT_IN_PROPERTIES1) != 0);
            map["sequence_number"]         = sequence_number;
            return map;
        }

        void store_and_parse_notification_report(uint8_t notification_type, uint8_t properties1 = EVENT_PARAM_LENGTH_ZERO, uint8_t sequence_number = 0)
        {
            const auto map = notification_report_map(notification_type, properties1, sequence_number);
            ASSERT_EQ(SL_STATUS_OK, component().on_notification_report_received_store(endpoint, map));
            ASSERT_EQ(SL_STATUS_OK, component().on_notification_report_parsed(nullptr, endpoint, map));
        }

        attribute_store::attribute endpoint;
};

// Spec 2026B Notification CC mandatory interview v1 starts with Alarm Get (CL:0071.02.21.01.2, CL:0071.01.52.09.1, CC:0071.01.04.11.001).
TEST_F(NotificationCommandClassTest, InterviewVersionOneSchedulesAlarmGet)
{
    agi_mock().command_in_group_list = false;
    start_interview(NOTIFICATION_VERSION_1);

    EXPECT_TRUE(endpoint.child_by_type(REPORT_GROUP).is_valid());
    EXPECT_TRUE(endpoint.child_by_type(REPORT_GROUP).child_by_type(static_cast<attribute_store_type_t>(notification_report_group_attributes_t::v1_alarm_type)).is_valid());
    EXPECT_FALSE(endpoint.child_by_type(SUPP_GET_GROUP).is_valid());
    EXPECT_TRUE(endpoint.child_by_type(GET_GROUP).is_valid());
}

// Spec 2026B Notification CC interview v2+ starts with Supported Get (CL:0071.02.21.01.2, CC:0071.02.07.11.001, CC:0071.02.08.11.002).
TEST_F(NotificationCommandClassTest, InterviewVersionTwoSchedulesSupportedGet)
{
    agi_mock().command_in_group_list = false;
    start_interview(NOTIFICATION_VERSION_2);

    EXPECT_TRUE(endpoint.child_by_type(SUPP_GET_GROUP).is_valid());
    EXPECT_TRUE(endpoint.child_by_type(SUPP_REPORT_GROUP).is_valid());
    EXPECT_TRUE(endpoint.child_by_type(SUPP_REPORT_GROUP).child_by_type(static_cast<attribute_store_type_t>(notification_supported_report_group_attributes_t::bit_mask)).is_valid());
}

// Spec 2026B Notification CC interview v3+ still opens with Supported Get (CL:0071.02.21.01.2, CC:0071.03.07.11.001).
TEST_F(NotificationCommandClassTest, InterviewVersionThreeSchedulesSupportedGet)
{
    agi_mock().command_in_group_list = false;
    start_interview(NOTIFICATION_VERSION_3);
    EXPECT_TRUE(endpoint.child_by_type(SUPP_GET_GROUP).is_valid());
}

// Spec 2026B Push mode discovery and lifeline association before interview (CL:0071.01.52.04.1, CL:0071.01.51.03.1).
TEST_F(NotificationCommandClassTest, PushModeFiresAssociationSetOnce)
{
    agi_mock().command_in_group_list = true;
    start_interview(NOTIFICATION_VERSION_2);

    auto mode = notification_mode_node();
    ASSERT_TRUE(mode.is_valid());
    EXPECT_EQ(NOTIFICATION_MODE_PUSH, mode.reported<uint8_t>());
    EXPECT_EQ(1U, association_mock().association_set_count);
}

// Spec 2026B AGI probing without Notification Report in group list implies Pull mode (CL:0071.01.52.04.1, CL:0071.01.51.06.1).
TEST_F(NotificationCommandClassTest, PullModeDoesNotFireAssociationSet)
{
    agi_mock().command_in_group_list = false;
    start_interview(NOTIFICATION_VERSION_2);

    auto mode = notification_mode_node();
    ASSERT_TRUE(mode.is_valid());
    EXPECT_EQ(NOTIFICATION_MODE_PULL, mode.reported<uint8_t>());
    EXPECT_EQ(0U, association_mock().association_set_count);
}

// Spec 2026B Push/Pull discovery conclusion must not flip after mode is set (CL:0071.01.52.04.1).
TEST_F(NotificationCommandClassTest, PushModeIsNotDowngradedToPull)
{
    agi_mock().command_in_group_list = true;
    start_interview(NOTIFICATION_VERSION_2);

    agi_mock().command_in_group_list = false;
    command_class_association_grp_info_types::component_connector_agi_check_command_list_result_t result {endpoint, false};
    async_connector().fire_event(static_cast<uint32_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_CHECK_COMMAND_IN_GROUP_LIST_RESULT), result);
    drain_connector();

    EXPECT_EQ(NOTIFICATION_MODE_PUSH, notification_mode_node().reported<uint8_t>());
}

// Spec 2026B — ZPC attribute-store guard when Notification CC group is missing (no CC/CL ID).
TEST_F(NotificationCommandClassTest, CheckResultWithoutCcGroupReturnsFail)
{
    command_class_association_grp_info_types::component_connector_agi_check_command_list_result_t result {endpoint, false};
    auto status_future = async_connector().fire_event_async(static_cast<uint32_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_CHECK_COMMAND_IN_GROUP_LIST_RESULT), result);
    drain_connector();
    EXPECT_EQ(SL_STATUS_FAIL, status_future.get());
}

// Spec 2026B Push/Pull AGI re-probe when mode is not yet Push (CL:0071.01.52.04.1).
TEST_F(NotificationCommandClassTest, GroupCommandListReportRefiresAgiCheckWhenNotPush)
{
    agi_mock().command_in_group_list = false;
    start_interview(NOTIFICATION_VERSION_2);
    const size_t requests_after_interview = agi_mock().check_command_requests;

    command_class_association_grp_info_types::component_connector_agi_groupings_payload_t payload {endpoint};
    async_connector().fire_event(static_cast<uint32_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_GROUP_COMMAND_LIST_REPORT), payload);
    drain_connector();

    EXPECT_GT(agi_mock().check_command_requests, requests_after_interview);
}

// Spec 2026B AGI group command list report ignored after Push mode is known (CL:0071.01.52.04.1).
TEST_F(NotificationCommandClassTest, GroupCommandListReportSkippedWhenAlreadyPush)
{
    agi_mock().command_in_group_list = true;
    start_interview(NOTIFICATION_VERSION_2);
    const size_t requests_after_interview = agi_mock().check_command_requests;

    command_class_association_grp_info_types::component_connector_agi_groupings_payload_t payload {endpoint};
    async_connector().fire_event(static_cast<uint32_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_GROUP_COMMAND_LIST_REPORT), payload);
    drain_connector();

    EXPECT_EQ(requests_after_interview, agi_mock().check_command_requests);
}

// Spec 2026B Alarm CC v1 Report stores Alarm Type and Level (CC:0071.01.00.11.001).
TEST_F(NotificationCommandClassTest, ReportV1StoresAlarmPrefix)
{
    set_peer_version(NOTIFICATION_VERSION_1);
    command_class_notification_attribute_map_t map;
    map["v1_alarm_type"]  = TEST_V1_ALARM_TYPE;
    map["v1_alarm_level"] = TEST_V1_ALARM_LEVEL;
    ASSERT_EQ(SL_STATUS_OK, component().on_notification_report_received_store(endpoint, map));

    auto group = endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(TEST_V1_ALARM_TYPE, group.child_by_type(static_cast<attribute_store_type_t>(notification_report_group_attributes_t::v1_alarm_type)).reported<uint8_t>());
    EXPECT_EQ(TEST_V1_ALARM_LEVEL, group.child_by_type(static_cast<attribute_store_type_t>(notification_report_group_attributes_t::v1_alarm_level)).reported<uint8_t>());
}

// Spec 2026B incoming longer Notification Report on v1 peer (CC:0000.00.00.11.002, CC:0071.03.05.11.001).
TEST_F(NotificationCommandClassTest, ReportLongerFrameOnV1PeerStoresNotificationType)
{
    set_peer_version(NOTIFICATION_VERSION_1);
    store_and_parse_notification_report(NOTIFICATION_TYPE_ONE);

    auto group = endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_ONE, group.child_by_type(static_cast<attribute_store_type_t>(notification_report_group_attributes_t::notification_type)).reported<uint8_t>());
}

// Spec 2026B Alarm Type Supported Report bit mask storage (CC:0071.02.08.11.002, CC:0071.02.08.11.003).
TEST_F(NotificationCommandClassTest, SupportedReportStoresBitMask)
{
    const std::vector<uint8_t> mask {SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO};
    store_supported_report(mask);

    auto group = endpoint.child_by_type(SUPP_REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(mask, group.child_by_type(static_cast<attribute_store_type_t>(notification_supported_report_group_attributes_t::bit_mask)).reported<std::vector<uint8_t>>());
}

// Spec 2026B interview chains Event Supported Get after Supported Report (CL:0071.02.21.01.2, CC:0071.03.01.11.001).
TEST_F(NotificationCommandClassTest, SupportedReportV3ChainsEventSupportedGet)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});

    auto event_get = endpoint.child_by_type(EVT_GET_GROUP);
    ASSERT_TRUE(event_get.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_ONE, event_get.child_by_type(static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B interview v2 chains Notification Get after supported types (CL:0071.02.21.01.2, CC:0071.03.04.11.001).
TEST_F(NotificationCommandClassTest, SupportedReportV2ChainsNotificationGet)
{
    finish_interview(NOTIFICATION_VERSION_2);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});

    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_ONE, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B empty Supported Report bitmask yields no follow-up Get (CC:0071.03.08.11.006, CL:0071.02.21.01.2).
TEST_F(NotificationCommandClassTest, SupportedReportEmptyMaskDoesNotChain)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({});

    EXPECT_FALSE(endpoint.child_by_type(EVT_GET_GROUP).is_valid());
}

// Spec 2026B interview advances Event Supported Get to next Notification Type (CL:0071.02.21.01.2, CC:0071.03.01.11.001).
TEST_F(NotificationCommandClassTest, EventSupportedReportAdvancesTypeChain)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});

    store_and_parse_event_supported_report(NOTIFICATION_TYPE_ONE, {0x01});

    auto event_get = endpoint.child_by_type(EVT_GET_GROUP);
    ASSERT_TRUE(event_get.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_TWO, event_get.child_by_type(static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B Event Supported Report with unexpected type does not advance chain (CC:0071.03.01.11.004).
TEST_F(NotificationCommandClassTest, EventSupportedReportMismatchDoesNotAdvance)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});

    store_and_parse_event_supported_report(NOTIFICATION_TYPE_TWO, {0x01});

    auto event_get = endpoint.child_by_type(EVT_GET_GROUP);
    ASSERT_TRUE(event_get.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_ONE, event_get.child_by_type(static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B after last Event Supported Report interview schedules Notification Get (CL:0071.02.21.01.2, CC:0071.03.04.11.001).
TEST_F(NotificationCommandClassTest, EventSupportedReportLastTypeSchedulesNotificationGet)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});

    store_and_parse_event_supported_report(NOTIFICATION_TYPE_ONE, {0x01});
    store_and_parse_event_supported_report(NOTIFICATION_TYPE_TWO, {0x01});

    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_ONE, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B matching Notification Report advances interview Get chain (CL:0071.02.21.01.2, CC:0071.03.05.11.001).
TEST_F(NotificationCommandClassTest, NotificationReportAdvancesGetChain)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});
    store_and_parse_event_supported_report(NOTIFICATION_TYPE_ONE, {0x01});
    store_and_parse_event_supported_report(NOTIFICATION_TYPE_TWO, {0x01});

    store_and_parse_notification_report(NOTIFICATION_TYPE_ONE);

    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_TWO, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B Push Notification Get uses type-specific event query (CC:0071.03.04.11.006, CC:0071.03.04.11.009, CL:0071.01.52.04.1).
TEST_F(NotificationCommandClassTest, NotificationGetPushUsesTypeStatusEvent)
{
    agi_mock().command_in_group_list = true;
    set_peer_version(NOTIFICATION_VERSION_1);
    component().on_interview(endpoint, NOTIFICATION_VERSION_1);
    drain_connector();
    component().on_interview(endpoint, NOTIFICATION_VERSION_1);
    drain_connector();

    ASSERT_EQ(NOTIFICATION_MODE_PUSH, notification_mode_node().reported<uint8_t>());
    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(NOTIFICATION_GET_EVENT_TYPE_STATUS, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::event)).desired<uint8_t>());
}

// Spec 2026B Pull Notification Get event field SHOULD be 0x00 (CL:0071.01.52.0A.1, CL:0071.01.52.09.1).
TEST_F(NotificationCommandClassTest, NotificationGetPullUsesZeroEvent)
{
    agi_mock().command_in_group_list = false;
    start_interview(NOTIFICATION_VERSION_1);

    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(NOTIFICATION_GET_EVENT_PULL, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::event)).desired<uint8_t>());
}

// Spec 2026B — ZPC frame assembly waits for desired Notification Get attributes (no CC ID).
TEST_F(NotificationCommandClassTest, NotificationGetNotReadyWithoutDesired)
{
    set_peer_version(NOTIFICATION_VERSION_3);
    auto get_group = endpoint.emplace_node(GET_GROUP);
    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(NOTIFICATION_GET_CMD, frame, &length);
    command_class_notification_core::get_requested_args args {get_group, &generator};
    EXPECT_EQ(SL_STATUS_NOT_READY, component().on_notification_get_requested_assemble_frame(args, frame, &length));
}

// Spec 2026B — ZPC frame assembly waits for desired Notification Set attributes (no CC ID).
TEST_F(NotificationCommandClassTest, NotificationSetNotReadyWithoutDesired)
{
    set_peer_version(NOTIFICATION_VERSION_2);
    auto set_group = endpoint.emplace_node(SET_GROUP);
    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(NOTIFICATION_SET_CMD, frame, &length);
    command_class_notification_core::set_requested_args args {set_group, &generator};
    EXPECT_EQ(SL_STATUS_NOT_READY, component().on_notification_set_requested_assemble_frame(args, frame, &length));
}

// Spec 2026B Notification Set requires supported Notification Type (CC:0071.03.06.11.001); ZPC NOT_READY without type desired.
TEST_F(NotificationCommandClassTest, NotificationSetNotReadyWithoutType)
{
    set_peer_version(NOTIFICATION_VERSION_2);
    auto set_group = endpoint.emplace_node(SET_GROUP);
    set_group.emplace_node(static_cast<attribute_store_type_t>(notification_set_group_attributes_t::notification_status)).set_desired(TEST_SET_NOTIFICATION_STATUS);

    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(NOTIFICATION_SET_CMD, frame, &length);
    command_class_notification_core::set_requested_args args {set_group, &generator};
    EXPECT_EQ(SL_STATUS_NOT_READY, component().on_notification_set_requested_assemble_frame(args, frame, &length));
}

// Spec 2026B Notification Set Status field (CC:0071.03.06.11.004); ZPC NOT_READY without status desired.
TEST_F(NotificationCommandClassTest, NotificationSetNotReadyWithoutStatus)
{
    set_peer_version(NOTIFICATION_VERSION_2);
    auto set_group = endpoint.emplace_node(SET_GROUP);
    set_group.emplace_node(static_cast<attribute_store_type_t>(notification_set_group_attributes_t::notification_type)).set_desired(NOTIFICATION_TYPE_ONE);

    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(NOTIFICATION_SET_CMD, frame, &length);
    command_class_notification_core::set_requested_args args {set_group, &generator};
    EXPECT_EQ(SL_STATUS_NOT_READY, component().on_notification_set_requested_assemble_frame(args, frame, &length));
}

// Spec 2026B Event Supported Get Notification Type (CC:0071.03.01.11.004); ZPC NOT_READY without type desired.
TEST_F(NotificationCommandClassTest, EventSupportedGetNotReadyWithoutDesired)
{
    auto event_get = endpoint.emplace_node(EVT_GET_GROUP);
    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(static_cast<uint8_t>(command_class_notification_commands_t::COMMAND_CLASS_NOTIFICATION_EVENT_SUPPORTED_GET), frame, &length);
    command_class_notification_core::get_requested_args args {event_get, &generator};
    EXPECT_EQ(SL_STATUS_NOT_READY, component().on_event_supported_get_requested_assemble_frame(args, frame, &length));
}

// Spec 2026B Notification Get Notification Type 0xFF semantics (CC:0071.03.04.11.004); ZPC MQTT default mapping.
TEST_F(NotificationCommandClassTest, MqttNotificationGetEmptyPayloadUsesDefaults)
{
    ASSERT_EQ(SL_STATUS_OK, command_class_notification_mqtt::mqtt_on_notification_get_command(endpoint, ""));
    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(0xFF, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B Notification Get fields (CC:0071.03.04.11.004, CC:0071.03.04.11.008); ZPC MQTT desired store.
TEST_F(NotificationCommandClassTest, MqttNotificationGetStoresDesiredFields)
{
    const std::string payload = R"({"v1_alarm_type":7,"notification_type":2,"event":254})";
    ASSERT_EQ(SL_STATUS_OK, command_class_notification_mqtt::mqtt_on_notification_get_command(endpoint, payload));
    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(7, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::v1_alarm_type)).desired<uint8_t>());
    EXPECT_EQ(2, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).desired<uint8_t>());
    EXPECT_EQ(254, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::event)).desired<uint8_t>());
}

// Spec 2026B Notification Set type and status (CC:0071.03.06.11.001, CC:0071.03.06.11.004); ZPC MQTT mapping.
TEST_F(NotificationCommandClassTest, MqttNotificationSetStoresDesiredFields)
{
    const std::string payload = R"({"notification_type":1,"notification_status":254})";
    ASSERT_EQ(SL_STATUS_OK, command_class_notification_mqtt::mqtt_on_notification_set_command(endpoint, payload));
    auto set_group = endpoint.child_by_type(SET_GROUP);
    ASSERT_TRUE(set_group.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_ONE, set_group.child_by_type(static_cast<attribute_store_type_t>(notification_set_group_attributes_t::notification_type)).desired<uint8_t>());
    EXPECT_EQ(TEST_SET_NOTIFICATION_STATUS, set_group.child_by_type(static_cast<attribute_store_type_t>(notification_set_group_attributes_t::notification_status)).desired<uint8_t>());
}

// Spec 2026B — ZPC MQTT rejects incomplete Notification Set JSON (no CC ID).
TEST_F(NotificationCommandClassTest, MqttNotificationSetParseErrorCreatesNoDesired)
{
    EXPECT_NE(SL_STATUS_OK, command_class_notification_mqtt::mqtt_on_notification_set_command(endpoint, R"({"notification_type":1})"));
    EXPECT_FALSE(endpoint.child_by_type(SET_GROUP).is_valid());
}

// Spec 2026B Notification Supported Get (CC:0071.03.07.11.001); ZPC MQTT supported-get arm.
TEST_F(NotificationCommandClassTest, MqttNotificationSupportedGetCreatesGroup)
{
    ASSERT_EQ(SL_STATUS_OK, command_class_notification_mqtt::mqtt_on_notification_supported_get_command(endpoint, ""));
    EXPECT_TRUE(endpoint.child_by_type(SUPP_GET_GROUP).is_valid());
}

// Spec 2026B Event Supported Get Notification Type (CC:0071.03.01.11.004); ZPC MQTT mapping.
TEST_F(NotificationCommandClassTest, MqttEventSupportedGetStoresType)
{
    const std::string payload = R"({"notification_type":2})";
    ASSERT_EQ(SL_STATUS_OK, command_class_notification_mqtt::mqtt_on_event_supported_get_command(endpoint, payload));
    auto group = endpoint.child_by_type(EVT_GET_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_TWO, group.child_by_type(static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B Notification CC v8 Report sequence number field (CC:0071.08.00.21.001).
TEST_F(NotificationCommandClassTest, ReportV8StoresSequenceNumber)
{
    set_peer_version(NOTIFICATION_VERSION_8);
    store_and_parse_notification_report(NOTIFICATION_TYPE_ONE, SEQUENCE_PRESENT_IN_PROPERTIES1, TEST_V8_SEQUENCE_NUMBER);

    auto group = endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(TEST_V8_SEQUENCE_NUMBER, group.child_by_type(static_cast<attribute_store_type_t>(notification_report_group_attributes_t::sequence_number)).reported<uint8_t>());
}

// Spec 2026B v4 peer accepts longer Notification Report prefix (CC:0000.00.00.11.002, CC:0071.08.00.21.002).
TEST_F(NotificationCommandClassTest, ReportV8PrefixStoredOnV4Peer)
{
    set_peer_version(NOTIFICATION_VERSION_4);
    store_and_parse_notification_report(NOTIFICATION_TYPE_TWO);

    auto group = endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_TWO, group.child_by_type(static_cast<attribute_store_type_t>(notification_report_group_attributes_t::notification_type)).reported<uint8_t>());
}

// Spec 2026B Supported Report after interview completes does not chain Gets (CL:0071.02.21.01.2).
TEST_F(NotificationCommandClassTest, SupportedReportClosedInterviewDoesNotChain)
{
    set_peer_version(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});
    EXPECT_FALSE(endpoint.child_by_type(EVT_GET_GROUP).is_valid());
}

// Spec 2026B outgoing Notification Get wire on v3 peer (CC:0000.00.00.11.002, CC:0071.03.04.11.004, CC:0071.03.04.11.008).
TEST_F(NotificationCommandClassTest, NotificationGetAssembleV3Succeeds)
{
    set_peer_version(NOTIFICATION_VERSION_3);
    auto get_group = endpoint.emplace_node(GET_GROUP);
    get_group.emplace_node(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::v1_alarm_type)).set_desired<uint8_t>(0);
    get_group.emplace_node(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).set_desired(NOTIFICATION_TYPE_ONE);
    get_group.emplace_node(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::event)).set_desired(NOTIFICATION_GET_EVENT_TYPE_STATUS);

    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(NOTIFICATION_GET_CMD, frame, &length);
    command_class_notification_core::get_requested_args args {get_group, &generator};
    EXPECT_EQ(SL_STATUS_OK, component().on_notification_get_requested_assemble_frame(args, frame, &length));
    EXPECT_GE(length, 5U);
}

// Spec 2026B outgoing Notification Set wire (CC:0000.00.00.11.002, CC:0071.03.06.11.001, CC:0071.03.06.11.004).
TEST_F(NotificationCommandClassTest, NotificationSetAssembleV2Succeeds)
{
    set_peer_version(NOTIFICATION_VERSION_2);
    auto set_group = endpoint.emplace_node(SET_GROUP);
    set_group.emplace_node(static_cast<attribute_store_type_t>(notification_set_group_attributes_t::notification_type)).set_desired(NOTIFICATION_TYPE_ONE);
    set_group.emplace_node(static_cast<attribute_store_type_t>(notification_set_group_attributes_t::notification_status)).set_desired(TEST_SET_NOTIFICATION_STATUS);

    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(NOTIFICATION_SET_CMD, frame, &length);
    command_class_notification_core::set_requested_args args {set_group, &generator};
    EXPECT_EQ(SL_STATUS_OK, component().on_notification_set_requested_assemble_frame(args, frame, &length));
    EXPECT_EQ(4U, length);
}

// Spec 2026B outgoing Event Supported Get wire (CC:0000.00.00.11.002, CC:0071.03.01.11.004).
TEST_F(NotificationCommandClassTest, EventSupportedGetAssembleV3Succeeds)
{
    set_peer_version(NOTIFICATION_VERSION_3);
    auto event_get = endpoint.emplace_node(EVT_GET_GROUP);
    event_get.emplace_node(static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::notification_type)).set_desired(NOTIFICATION_TYPE_TWO);

    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(static_cast<uint8_t>(command_class_notification_commands_t::COMMAND_CLASS_NOTIFICATION_EVENT_SUPPORTED_GET), frame, &length);
    command_class_notification_core::get_requested_args args {event_get, &generator};
    EXPECT_EQ(SL_STATUS_OK, component().on_event_supported_get_requested_assemble_frame(args, frame, &length));
    EXPECT_EQ(3U, length);
}

// Spec 2026B non-matching Notification Report during interview does not advance Get (CC:0071.03.04.11.005, CL:0071.02.21.01.2).
TEST_F(NotificationCommandClassTest, NotificationReportParsedMismatchDoesNotAdvance)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});
    store_and_parse_event_supported_report(NOTIFICATION_TYPE_ONE, {0x01});
    store_and_parse_event_supported_report(NOTIFICATION_TYPE_TWO, {0x01});

    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_ONE, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).desired<uint8_t>());

    store_and_parse_notification_report(NOTIFICATION_TYPE_TWO);
    EXPECT_EQ(NOTIFICATION_TYPE_ONE, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B — ZPC ignores stray Event Supported Report when no pending Get (CL:0071.02.21.01.2).
TEST_F(NotificationCommandClassTest, EventSupportedReportParsedWithoutGetGroupIsNoOp)
{
    finish_interview(NOTIFICATION_VERSION_3);
    const auto map = event_supported_report_map(NOTIFICATION_TYPE_ONE, {0x01});
    EXPECT_EQ(SL_STATUS_OK, component().on_event_supported_report_parsed(nullptr, endpoint, map));
}

// Spec 2026B — ZPC ignores Notification Report parse without outstanding Get group (CL:0071.02.21.01.2).
TEST_F(NotificationCommandClassTest, NotificationReportParsedWithoutGetGroupIsNoOp)
{
    finish_interview(NOTIFICATION_VERSION_3);
    const auto map = notification_report_map(NOTIFICATION_TYPE_ONE);
    EXPECT_EQ(SL_STATUS_OK, component().on_notification_report_parsed(nullptr, endpoint, map));
}

// Spec 2026B — ZPC MQTT rejects invalid Notification Get JSON (no CC ID).
TEST_F(NotificationCommandClassTest, MqttNotificationGetParseErrorCreatesNoDesired)
{
    EXPECT_NE(SL_STATUS_OK, command_class_notification_mqtt::mqtt_on_notification_get_command(endpoint, R"({"notification_type":"bad"})"));
    EXPECT_FALSE(endpoint.child_by_type(GET_GROUP).is_valid());
}

// Spec 2026B — ZPC MQTT rejects invalid Event Supported Get JSON (no CC ID).
TEST_F(NotificationCommandClassTest, MqttEventSupportedGetParseErrorCreatesNoDesired)
{
    EXPECT_NE(SL_STATUS_OK, command_class_notification_mqtt::mqtt_on_event_supported_get_command(endpoint, R"({})"));
    EXPECT_FALSE(endpoint.child_by_type(EVT_GET_GROUP).is_valid());
}

// Spec 2026B outgoing Alarm Get-length frame on v1 peer (CC:0000.00.00.11.002, CC:0071.01.04.11.001).
TEST_F(NotificationCommandClassTest, NotificationGetAssembleV1Succeeds)
{
    set_peer_version(NOTIFICATION_VERSION_1);
    auto get_group = endpoint.emplace_node(GET_GROUP);
    get_group.emplace_node(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::v1_alarm_type)).set_desired(TEST_V1_ALARM_TYPE);

    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(NOTIFICATION_GET_CMD, frame, &length);
    command_class_notification_core::get_requested_args args {get_group, &generator};
    EXPECT_EQ(SL_STATUS_OK, component().on_notification_get_requested_assemble_frame(args, frame, &length));
    EXPECT_EQ(3U, length);
}

// Spec 2026B outgoing Notification Get on v2 peer without Event byte (CC:0000.00.00.11.002, CC:0071.03.04.11.004).
TEST_F(NotificationCommandClassTest, NotificationGetAssembleV2Succeeds)
{
    set_peer_version(NOTIFICATION_VERSION_2);
    auto get_group = endpoint.emplace_node(GET_GROUP);
    get_group.emplace_node(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::v1_alarm_type)).set_desired<uint8_t>(0);
    get_group.emplace_node(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).set_desired(NOTIFICATION_TYPE_ONE);

    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(NOTIFICATION_GET_CMD, frame, &length);
    command_class_notification_core::get_requested_args args {get_group, &generator};
    EXPECT_EQ(SL_STATUS_OK, component().on_notification_get_requested_assemble_frame(args, frame, &length));
    EXPECT_EQ(4U, length);
}

// Spec 2026B Notification Report parse without desired type does not advance Get (CC:0071.03.04.11.005).
TEST_F(NotificationCommandClassTest, NotificationReportParsedWithoutDesiredTypeIsNoOp)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});
    store_and_parse_event_supported_report(NOTIFICATION_TYPE_ONE, {0x01});
    store_and_parse_event_supported_report(NOTIFICATION_TYPE_TWO, {0x01});

    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).clear_desired();

    store_and_parse_notification_report(NOTIFICATION_TYPE_ONE);
    EXPECT_FALSE(get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).desired_exists());
}

// Spec 2026B — ZPC ignores AGI report when Notification CC group is absent (CL:0071.01.52.04.1).
TEST_F(NotificationCommandClassTest, GroupCommandListReportWithoutCcGroupIsIgnored)
{
    command_class_association_grp_info_types::component_connector_agi_groupings_payload_t payload {endpoint};
    async_connector().fire_event(static_cast<uint32_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_GROUP_COMMAND_LIST_REPORT), payload);
    drain_connector();
    EXPECT_EQ(0U, agi_mock().check_command_requests);
}

// Spec 2026B Notification Get Notification Type on v2+ (CC:0071.03.04.11.004); ZPC NOT_READY without type.
TEST_F(NotificationCommandClassTest, NotificationGetNotReadyWithoutTypeOnV2)
{
    set_peer_version(NOTIFICATION_VERSION_2);
    auto get_group = endpoint.emplace_node(GET_GROUP);
    get_group.emplace_node(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::v1_alarm_type)).set_desired<uint8_t>(0);

    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(NOTIFICATION_GET_CMD, frame, &length);
    command_class_notification_core::get_requested_args args {get_group, &generator};
    EXPECT_EQ(SL_STATUS_NOT_READY, component().on_notification_get_requested_assemble_frame(args, frame, &length));
}

// Spec 2026B Notification Get Event field on v3+ (CC:0071.03.04.11.008); ZPC NOT_READY without event.
TEST_F(NotificationCommandClassTest, NotificationGetNotReadyWithoutEventOnV3)
{
    set_peer_version(NOTIFICATION_VERSION_3);
    auto get_group = endpoint.emplace_node(GET_GROUP);
    get_group.emplace_node(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::v1_alarm_type)).set_desired<uint8_t>(0);
    get_group.emplace_node(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type)).set_desired(NOTIFICATION_TYPE_ONE);

    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t length = 0;
    zwave_frame_generator generator {NOTIFICATION_CC_ID};
    generator.initialize_frame(NOTIFICATION_GET_CMD, frame, &length);
    command_class_notification_core::get_requested_args args {get_group, &generator};
    EXPECT_EQ(SL_STATUS_NOT_READY, component().on_notification_get_requested_assemble_frame(args, frame, &length));
}

// Spec 2026B Notification CC interview v4+ opens with Supported Get (CL:0071.02.21.01.2, CC:0071.03.07.11.001).
TEST_F(NotificationCommandClassTest, InterviewVersionFourSchedulesSupportedGet)
{
    agi_mock().command_in_group_list = false;
    start_interview(NOTIFICATION_VERSION_4);
    EXPECT_TRUE(endpoint.child_by_type(SUPP_GET_GROUP).is_valid());
}

// Spec 2026B bitmask maps bit 1 to Notification Type 1; type 0x00 chains Event Supported Get (CC:0071.03.08.11.004).
TEST_F(NotificationCommandClassTest, SupportedReportSingleTypeZeroChainsEventGet)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({0x01});

    auto event_get = endpoint.child_by_type(EVT_GET_GROUP);
    ASSERT_TRUE(event_get.is_valid());
    EXPECT_EQ(static_cast<uint8_t>(0), event_get.child_by_type(static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B lifeline association before interview is issued once on Push transition (CL:0071.01.51.03.1).
TEST_F(NotificationCommandClassTest, PushAssociationSetFiresOnlyOnTransition)
{
    agi_mock().command_in_group_list = true;
    start_interview(NOTIFICATION_VERSION_2);
    EXPECT_EQ(1U, association_mock().association_set_count);

    command_class_association_grp_info_types::component_connector_agi_check_command_list_result_t result {endpoint, true};
    async_connector().fire_event(static_cast<uint32_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_CHECK_COMMAND_IN_GROUP_LIST_RESULT), result);
    drain_connector();
    EXPECT_EQ(1U, association_mock().association_set_count);
}

// Spec 2026B Pull Get event 0x00 until Push/Pull is discovered (CL:0071.01.51.06.1, CL:0071.01.52.0A.1).
TEST_F(NotificationCommandClassTest, NotificationGetUsesPullWhenModeUnreported)
{
    endpoint.emplace_node(CC_GROUP_ATTR).emplace_node(MODE_ATTR);
    set_peer_version(NOTIFICATION_VERSION_1);
    component().on_interview(endpoint, NOTIFICATION_VERSION_1);
    drain_connector();

    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    EXPECT_EQ(NOTIFICATION_GET_EVENT_PULL, get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::event)).desired<uint8_t>());
}

// Spec 2026B interview walks supported Notification Types in bitmask order (CL:0071.02.21.01.2, CC:0071.03.08.11.004).
TEST_F(NotificationCommandClassTest, SupportedReportThreeTypesChainsEventGets)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({0x07});

    auto event_get = endpoint.child_by_type(EVT_GET_GROUP);
    ASSERT_TRUE(event_get.is_valid());
    EXPECT_EQ(static_cast<uint8_t>(0), event_get.child_by_type(static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::notification_type)).desired<uint8_t>());

    store_and_parse_event_supported_report(static_cast<uint8_t>(0), {0x01});
    EXPECT_EQ(static_cast<uint8_t>(1), event_get.child_by_type(static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B AGI re-probe when Push/Pull mode is not yet stored (CL:0071.01.52.04.1, CL:0071.01.51.06.1).
TEST_F(NotificationCommandClassTest, GroupCommandListReportRefiresWhenModeUnreported)
{
    endpoint.emplace_node(CC_GROUP_ATTR).emplace_node(MODE_ATTR);
    const command_class_association_grp_info_types::component_connector_agi_groupings_payload_t payload {endpoint};
    async_connector().fire_event(static_cast<uint32_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_GROUP_COMMAND_LIST_REPORT), payload);
    drain_connector();
    EXPECT_GE(agi_mock().check_command_requests, 1U);
}

// Spec 2026B interview ends Get chain after last supported Notification Type (CL:0071.02.21.01.2).
TEST_F(NotificationCommandClassTest, NotificationReportAtLastTypeDoesNotAdvanceFurther)
{
    finish_interview(NOTIFICATION_VERSION_3);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});
    store_and_parse_event_supported_report(NOTIFICATION_TYPE_ONE, {0x01});
    store_and_parse_event_supported_report(NOTIFICATION_TYPE_TWO, {0x01});

    auto get_group = endpoint.child_by_type(GET_GROUP);
    ASSERT_TRUE(get_group.is_valid());
    auto desired_type = get_group.child_by_type(static_cast<attribute_store_type_t>(notification_get_group_attributes_t::notification_type));
    ASSERT_TRUE(desired_type.is_valid());
    EXPECT_EQ(NOTIFICATION_TYPE_ONE, desired_type.desired<uint8_t>());

    store_and_parse_notification_report(NOTIFICATION_TYPE_ONE);
    EXPECT_EQ(NOTIFICATION_TYPE_TWO, desired_type.desired<uint8_t>());

    store_and_parse_notification_report(NOTIFICATION_TYPE_TWO);
    EXPECT_EQ(NOTIFICATION_TYPE_TWO, desired_type.desired<uint8_t>());
}

// Spec 2026B interview v2 skips Event Supported Get (CL:0071.02.21.01.2, CC:0071.03.04.11.001).
TEST_F(NotificationCommandClassTest, SupportedReportV2OpenInterviewChainsNotificationGet)
{
    finish_interview(NOTIFICATION_VERSION_2);
    store_and_parse_supported_report({SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO});

    EXPECT_TRUE(endpoint.child_by_type(GET_GROUP).is_valid());
    EXPECT_FALSE(endpoint.child_by_type(EVT_GET_GROUP).is_valid());
}

// Spec 2026B Supported Report V1 Alarm bit (CC:0071.03.08.11.002, CC:0071.02.08.11.001).
TEST_F(NotificationCommandClassTest, SupportedReportStorePersistsV1AlarmFlag)
{
    command_class_notification_attribute_map_t map;
    map["number_of_bit_masks"] = static_cast<uint8_t>(1);
    map["v1_alarm"]            = static_cast<uint8_t>(1);
    map["bit_mask"]            = std::vector<uint8_t> {SUPPORTED_MASK_FOR_TYPES_ONE_AND_TWO};
    ASSERT_EQ(SL_STATUS_OK, component().on_notification_supported_report_received_store(endpoint, map));

    auto group = endpoint.child_by_type(SUPP_REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(static_cast<uint8_t>(1), group.child_by_type(static_cast<attribute_store_type_t>(notification_supported_report_group_attributes_t::v1_alarm)).reported<uint8_t>());
}

// Spec 2026B Event Supported Report after interview closed is a no-op (CL:0071.02.21.01.2).
TEST_F(NotificationCommandClassTest, EventSupportedReportParsedClosedInterviewReturns)
{
    set_peer_version(NOTIFICATION_VERSION_3);
    const auto map = event_supported_report_map(NOTIFICATION_TYPE_ONE, {0x01});
    EXPECT_EQ(SL_STATUS_OK, component().on_event_supported_report_parsed(nullptr, endpoint, map));
}

// Spec 2026B Notification Report after interview closed is a no-op (CL:0071.02.21.01.2).
TEST_F(NotificationCommandClassTest, NotificationReportParsedClosedInterviewReturns)
{
    set_peer_version(NOTIFICATION_VERSION_3);
    const auto map = notification_report_map(NOTIFICATION_TYPE_ONE);
    EXPECT_EQ(SL_STATUS_OK, component().on_notification_report_parsed(nullptr, endpoint, map));
}

// Spec 2026B Event Supported Report without stored Supported bitmask does not chain (CC:0071.03.01.11.004).
TEST_F(NotificationCommandClassTest, EventSupportedReportParsedWithoutStoredTypesDoesNotChain)
{
    finish_interview(NOTIFICATION_VERSION_3);
    auto event_get = endpoint.emplace_node(EVT_GET_GROUP);
    event_get.emplace_node(static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::notification_type)).set_desired(NOTIFICATION_TYPE_ONE);

    store_and_parse_event_supported_report(NOTIFICATION_TYPE_ONE, {0x01});
    EXPECT_EQ(NOTIFICATION_TYPE_ONE, event_get.child_by_type(static_cast<attribute_store_type_t>(event_supported_get_group_attributes_t::notification_type)).desired<uint8_t>());
}

// Spec 2026B mandatory Notification CC interview on device interview completion (CL:0071.02.21.01.2).
TEST_F(NotificationCommandClassTest, InterviewDoneEventRunsNotificationInterview)
{
    endpoint.emplace_node(ATTRIBUTE_ZWAVE_NIF, std::vector<uint8_t> {NOTIFICATION_CC_ID});
    set_peer_version(NOTIFICATION_VERSION_2);
    const component_connector_interview_done_payload_t payload {static_cast<attribute_store_node_t>(endpoint), SL_STATUS_OK};
    auto status = async_connector().fire_event_async(static_cast<uint32_t>(component_connector_common_events_t::COMPONENT_CONNECTOR_INTERVIEW_DONE), payload);
    drain_connector();
    ASSERT_EQ(SL_STATUS_OK, status.get());
    EXPECT_TRUE(endpoint.child_by_type(SUPP_GET_GROUP).is_valid());
}