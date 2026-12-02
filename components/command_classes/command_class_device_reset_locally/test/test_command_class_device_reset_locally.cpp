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
 *
 ******************************************************************************/
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "attribute.hpp"
#include "attribute_store_fixt.h"
#include "command_class_device_reset_locally.hpp"
#include "command_class_device_reset_locally_core.hpp"
#include "command_class_device_reset_locally_types.hpp"
#include "mock_agi_connector.hpp"
#include "test_collaborators.hpp"
#include "zwave_controller_callbacks.h"
#include "zwave_network_management.h"
#include "zwave_tx.h"

using namespace zwave_command_class;
using namespace zwave_command_class::command_class_device_reset_locally_types;
using zwave_command_class::test_drl::collaborators;
using zwave_command_class::test_drl::TEST_HOME_ID;

namespace
{
    constexpr uint8_t DEVICE_RESET_LOCALLY_CC_ID             = 0x5A;  // COMMAND_CLASS_DEVICE_RESET_LOCALLY
    constexpr uint8_t DEVICE_RESET_LOCALLY_NOTIFICATION_CMD  = 0x01;  // Command ID 0x01
    constexpr uint8_t UNKNOWN_COMMAND_ID                     = 0xFF;  // Not defined for this command class
    constexpr uint8_t NOTIFICATION_FRAME_LENGTH              = 2;
    constexpr uint8_t NOTIFICATION_PREFIX_EXTRA_BYTE         = 0x00;  // Unused trailing byte on a longer incoming frame
    constexpr uint16_t REMOVE_TRIGGER_TIMEOUT_MS             = 1000;
    constexpr uint16_t REMOVE_RETRY_TIMEOUT_MS               = 5 * REMOVE_TRIGGER_TIMEOUT_MS;
    constexpr uint8_t REMOVE_RETRIES_MAX                     = 3;
    constexpr uint32_t RESET_NOTIFICATION_DISCARD_TIMEOUT_MS = 30000;
    constexpr uint8_t ENDPOINT_ID_MASK                       = 0x7F;
    constexpr uint8_t ENDPOINT_BIT_ADDRESS_FLAG              = 0x80;
    constexpr uint8_t ROOT_ENDPOINT_ID                       = 0;
    constexpr uint8_t LIFELINE_ENDPOINT_ID                   = 1;
    constexpr uint8_t LIFELINE_ENDPOINT_BYTE                 = static_cast<uint8_t>(ENDPOINT_BIT_ADDRESS_FLAG | LIFELINE_ENDPOINT_ID);
    constexpr uint8_t GROUP_RESOLUTION_DONE                  = 0;
    constexpr zwave_node_id_t TEST_NODE_ID                   = 2;
    constexpr zwave_node_id_t SECOND_NODE_ID                 = 3;
    constexpr zwave_node_id_t LIFELINE_NODE_ID               = 7;
    constexpr zwave_node_id_t LIFELINE_ENDPOINT_NODE_ID      = 9;
    constexpr size_t EXPECTED_ONE_SEND                       = 1;
    constexpr size_t EXPECTED_TWO_SENDS                      = 2;
    constexpr size_t NO_SENDS                                = 0;
    constexpr int32_t RESET_STEP_PRIORITY                    = ZWAVE_CONTROLLER_DEVICE_RESET_LOCALLY_STEP_PRIORITY;

    const auto NOTIFICATION_GROUP = static_cast<attribute_store_type_t>(device_reset_locally_notification_group_attributes_t::DEVICE_RESET_LOCALLY_NOTIFICATION_GROUP);
}  // namespace

class DeviceResetLocallyCommandClassTest : public ::testing::Test
{
    protected:
        static testing::NiceMock<test::MockAgiConnector> &agi()
        {
            static testing::NiceMock<test::MockAgiConnector> instance;
            return instance;
        }

        static void connect_agi()
        {
            static const bool registered = [] {
                component_connector registry;
                agi().connect_events(registry);
                return true;
            }();
            (void)registered;
        }

        void SetUp() override
        {
            collaborators().reset();
            ASSERT_EQ(SL_STATUS_OK, attribute_store_init());
            connector.start();
            auto root = attribute_store::attribute::root();
            auto home = root.emplace_node(ATTRIBUTE_HOME_ID, TEST_HOME_ID);
            endpoint  = home.emplace_node(ATTRIBUTE_NODE_ID, TEST_NODE_ID).emplace_node(ATTRIBUTE_ENDPOINT_ID, ROOT_ENDPOINT_ID);
            connect_agi();
            agi().reset_defaults();
            component = std::make_unique<command_class_device_reset_locally>();
            ASSERT_TRUE(agi().wait_for_notification());
            ASSERT_NE(nullptr, collaborators().reset_step);
            ASSERT_NE(nullptr, collaborators().on_node_deleted);
        }

        void TearDown() override
        {
            agi().destinations        = {};
            agi().destinations_status = SL_STATUS_OK;
            if (collaborators().reset_step != nullptr) {
                (void)collaborators().reset_step();
            }
            component.reset();
            connector.stop();
            attribute_store_teardown();
        }

        const zwave_controller_connection_info_t *connection_for(zwave_node_id_t node_id)
        {
            peer                    = {};
            peer.remote.node_id     = node_id;
            peer.remote.endpoint_id = ROOT_ENDPOINT_ID;
            return &peer;
        }

        void fire_timer()
        {
            ASSERT_NE(nullptr, collaborators().timer.callback);
            collaborators().timer.callback(collaborators().timer.user);
        }

        void complete_send(size_t index)
        {
            ASSERT_LT(index, collaborators().sends.size());
            const auto &send = collaborators().sends[index];
            ASSERT_NE(nullptr, send.on_send_complete);
            send.on_send_complete(0, nullptr, send.user);
        }

        std::array<uint8_t, NOTIFICATION_FRAME_LENGTH> v1_notification() const
        {
            return {DEVICE_RESET_LOCALLY_CC_ID, DEVICE_RESET_LOCALLY_NOTIFICATION_CMD};
        }

        mutable zwave_controller_connection_info_t peer {};
        attribute_store::attribute endpoint;
        component_connector connector;
        std::unique_ptr<command_class_device_reset_locally> component;
};

// Spec 2026B Device Reset Locally CC v1 Notification (CL:005A.01.52.01.1, CL:005A.01.51.01.1).
// A two-byte v1 Notification is accepted, the report group is completed, and removal is armed after 1000 ms.
TEST_F(DeviceResetLocallyCommandClassTest, NotificationV1StoresGroupAndArmsRemovalTimer)
{
    const auto frame = v1_notification();

    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));

    const auto group = endpoint.child_by_type(NOTIFICATION_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(GROUP_RESOLUTION_DONE, group.reported<uint8_t>());
    EXPECT_TRUE(collaborators().timer.running);
    EXPECT_EQ(REMOVE_TRIGGER_TIMEOUT_MS, collaborators().timer.interval_ms);
}

// Spec 2026B command class version compatibility (CC:0000.00.00.11.002).
// A longer incoming Notification still parses the two-byte v1 prefix.
TEST_F(DeviceResetLocallyCommandClassTest, NotificationV1PrefixAcceptedOnLongerFrame)
{
    const std::array<uint8_t, 3> frame {DEVICE_RESET_LOCALLY_CC_ID, DEVICE_RESET_LOCALLY_NOTIFICATION_CMD, NOTIFICATION_PREFIX_EXTRA_BYTE};

    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));

    EXPECT_TRUE(endpoint.child_by_type(NOTIFICATION_GROUP).is_valid());
}

// Unknown command IDs are rejected by the control handler.
TEST_F(DeviceResetLocallyCommandClassTest, ControlHandlerRejectsUnknownCommand)
{
    const std::array<uint8_t, NOTIFICATION_FRAME_LENGTH> frame {DEVICE_RESET_LOCALLY_CC_ID, UNKNOWN_COMMAND_ID};

    EXPECT_EQ(SL_STATUS_NOT_SUPPORTED, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));
}

// This command class has no supported incoming commands.
TEST_F(DeviceResetLocallyCommandClassTest, SupportHandlerRejectsNotification)
{
    const auto frame = v1_notification();

    EXPECT_EQ(SL_STATUS_NOT_SUPPORTED, component->support_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));
}

// Construction advertises Device Reset Locally Notification on the Lifeline command list.
TEST_F(DeviceResetLocallyCommandClassTest, ConstructorRegistersLifelineNotificationCommand)
{
    ASSERT_FALSE(agi().recorded_lifeline_commands.empty());
    EXPECT_EQ(DEVICE_RESET_LOCALLY_CC_ID, agi().recorded_lifeline_commands.back().command_class_id);
    EXPECT_EQ(DEVICE_RESET_LOCALLY_NOTIFICATION_CMD, agi().recorded_lifeline_commands.back().command_id);
}

// Spec 2026B Device Reset Locally Notification to Lifeline (CC:005A.01.01.11.002).
// One NodeID destination receives the two-byte Notification; the reset step completes after that send callback.
TEST_F(DeviceResetLocallyCommandClassTest, ResetStepSendsNotificationToLifelineNode)
{
    agi().destinations.node_ids = {static_cast<uint8_t>(LIFELINE_NODE_ID)};

    ASSERT_EQ(SL_STATUS_OK, collaborators().reset_step());
    ASSERT_EQ(EXPECTED_ONE_SEND, collaborators().sends.size());
    EXPECT_EQ(0, collaborators().reset_step_complete_count);
    EXPECT_EQ(LIFELINE_NODE_ID, collaborators().scheme_calls[0].node_id);
    EXPECT_EQ(ROOT_ENDPOINT_ID, collaborators().scheme_calls[0].endpoint_id);
    EXPECT_EQ((std::vector<uint8_t> {DEVICE_RESET_LOCALLY_CC_ID, DEVICE_RESET_LOCALLY_NOTIFICATION_CMD}), collaborators().sends[0].payload);
    EXPECT_EQ(0, collaborators().sends[0].options.number_of_responses);
    EXPECT_EQ(RESET_NOTIFICATION_DISCARD_TIMEOUT_MS, collaborators().sends[0].options.discard_timeout_ms);
    EXPECT_EQ(ZWAVE_TX_QOS_RECOMMENDED_TIMING_CRITICAL_PRIORITY, collaborators().sends[0].options.qos_priority);

    complete_send(0);

    EXPECT_EQ(1, collaborators().reset_step_complete_count);
    EXPECT_EQ(RESET_STEP_PRIORITY, collaborators().last_reset_step_complete_priority);
}

// Spec 2026B Device Reset Locally Notification to Lifeline (CC:005A.01.01.11.002).
// An endpoint association with the bit-address flag uses only the low 7 bits as the endpoint id.
TEST_F(DeviceResetLocallyCommandClassTest, ResetStepMasksEndpointAssociationByte)
{
    agi().destinations.endpoint_associations = {{static_cast<uint8_t>(LIFELINE_ENDPOINT_NODE_ID), LIFELINE_ENDPOINT_BYTE}};

    ASSERT_EQ(SL_STATUS_OK, collaborators().reset_step());

    ASSERT_EQ(EXPECTED_ONE_SEND, collaborators().sends.size());
    EXPECT_EQ(LIFELINE_ENDPOINT_NODE_ID, collaborators().scheme_calls[0].node_id);
    EXPECT_EQ(static_cast<uint8_t>(LIFELINE_ENDPOINT_BYTE & ENDPOINT_ID_MASK), collaborators().scheme_calls[0].endpoint_id);
}

// Spec 2026B Device Reset Locally Notification to Lifeline (CC:005A.01.01.11.002).
// Node and endpoint destinations both get a frame; the reset step completes only after both callbacks.
TEST_F(DeviceResetLocallyCommandClassTest, ResetStepCompletesAfterAllDestinationCallbacks)
{
    agi().destinations.node_ids              = {static_cast<uint8_t>(LIFELINE_NODE_ID)};
    agi().destinations.endpoint_associations = {{static_cast<uint8_t>(LIFELINE_ENDPOINT_NODE_ID), LIFELINE_ENDPOINT_ID}};

    ASSERT_EQ(SL_STATUS_OK, collaborators().reset_step());
    ASSERT_EQ(EXPECTED_TWO_SENDS, collaborators().sends.size());

    complete_send(0);
    EXPECT_EQ(0, collaborators().reset_step_complete_count);

    complete_send(1);
    EXPECT_EQ(1, collaborators().reset_step_complete_count);

    complete_send(1);
    EXPECT_EQ(1, collaborators().reset_step_complete_count);
}

// Spec 2026B Device Reset Locally Notification to Lifeline (CC:005A.01.01.11.002).
// A failed send is counted complete immediately; the remaining callback finishes the reset step.
TEST_F(DeviceResetLocallyCommandClassTest, ResetStepCountsFailedSendAsComplete)
{
    agi().destinations.node_ids              = {static_cast<uint8_t>(LIFELINE_NODE_ID)};
    agi().destinations.endpoint_associations = {{static_cast<uint8_t>(LIFELINE_ENDPOINT_NODE_ID), LIFELINE_ENDPOINT_ID}};
    collaborators().use_per_send_status      = true;
    collaborators().first_send_status        = SL_STATUS_FAIL;
    collaborators().subsequent_send_status   = SL_STATUS_OK;

    ASSERT_EQ(SL_STATUS_OK, collaborators().reset_step());
    ASSERT_EQ(EXPECTED_TWO_SENDS, collaborators().sends.size());
    EXPECT_EQ(0, collaborators().reset_step_complete_count);

    complete_send(1);

    EXPECT_EQ(1, collaborators().reset_step_complete_count);
}

// Spec 2026B Device Reset Locally Notification to Lifeline (CC:005A.01.01.11.002).
// The Notification is skipped when AGI cannot return destinations.
TEST_F(DeviceResetLocallyCommandClassTest, ResetStepSkipsWhenAgiQueryFails)
{
    agi().destinations_status = SL_STATUS_FAIL;

    EXPECT_EQ(SL_STATUS_NOT_AVAILABLE, collaborators().reset_step());
    EXPECT_EQ(NO_SENDS, collaborators().sends.size());
}

// Spec 2026B Device Reset Locally Notification to Lifeline (CC:005A.01.01.11.002).
// The Notification is skipped when the Lifeline has no destinations.
TEST_F(DeviceResetLocallyCommandClassTest, ResetStepSkipsWhenLifelineIsEmpty)
{
    EXPECT_EQ(SL_STATUS_NOT_AVAILABLE, collaborators().reset_step());
    EXPECT_EQ(NO_SENDS, collaborators().sends.size());
}

// Spec 2026B Device Reset Locally Notification to Lifeline (CC:005A.01.01.11.002).
// Starting the reset step clears nodes already queued for failed-node removal.
TEST_F(DeviceResetLocallyCommandClassTest, ResetStepClearsQueuedRemoval)
{
    const auto frame = v1_notification();
    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));
    ASSERT_TRUE(collaborators().timer.running);

    EXPECT_EQ(SL_STATUS_NOT_AVAILABLE, collaborators().reset_step());
    EXPECT_FALSE(collaborators().timer.running);

    fire_timer();
    EXPECT_TRUE(collaborators().removed_nodes.empty());
}

// Spec 2026B controlling-node maintenance (CL:005A.01.52.01.1).
// The first timeout with NM idle starts remove-failed and arms the 5000 ms retry.
TEST_F(DeviceResetLocallyCommandClassTest, FirstTimeoutRemovesFailedNodeWhenNetworkIdle)
{
    const auto frame = v1_notification();
    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));

    fire_timer();

    ASSERT_EQ(EXPECTED_ONE_SEND, collaborators().removed_nodes.size());
    EXPECT_EQ(TEST_NODE_ID, collaborators().removed_nodes[0]);
    EXPECT_EQ(REMOVE_RETRY_TIMEOUT_MS, collaborators().timer.interval_ms);
}

// Spec 2026B controlling-node maintenance (CL:005A.01.52.01.1).
// After two remove-failed attempts, the third timeout uses the 1000 ms final delay.
TEST_F(DeviceResetLocallyCommandClassTest, ThirdTimeoutUsesFinalRetryDelay)
{
    const auto frame = v1_notification();
    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));

    fire_timer();
    fire_timer();
    fire_timer();

    EXPECT_EQ(REMOVE_RETRIES_MAX, collaborators().removed_nodes.size());
    EXPECT_EQ(REMOVE_TRIGGER_TIMEOUT_MS, collaborators().timer.interval_ms);
}

// Spec 2026B controlling-node maintenance (CL:005A.01.52.01.1).
// A fourth timeout drops the node after the retry limit and does not call remove-failed again.
TEST_F(DeviceResetLocallyCommandClassTest, TimeoutDropsNodeAfterRetryLimit)
{
    const auto frame = v1_notification();
    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));

    fire_timer();
    fire_timer();
    fire_timer();
    collaborators().removed_nodes.clear();
    fire_timer();

    EXPECT_TRUE(collaborators().removed_nodes.empty());
}

// Spec 2026B controlling-node maintenance (CL:005A.01.52.01.1).
// A busy network management state postpones remove-failed by restarting the timer.
TEST_F(DeviceResetLocallyCommandClassTest, TimeoutRestartsWhenNetworkIsBusy)
{
    const auto frame = v1_notification();
    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));
    collaborators().nm_state = NM_WAITING_FOR_ADD;

    fire_timer();

    EXPECT_TRUE(collaborators().removed_nodes.empty());
    EXPECT_TRUE(collaborators().timer.restarted);
}

// Spec 2026B controlling-node maintenance (CL:005A.01.52.01.1).
// Deleting the queued node stops the timer and later timeouts do not remove it.
TEST_F(DeviceResetLocallyCommandClassTest, NodeDeletedStopsRemovalTimer)
{
    const auto frame = v1_notification();
    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));

    collaborators().on_node_deleted(TEST_NODE_ID);

    EXPECT_FALSE(collaborators().timer.running);
    fire_timer();
    EXPECT_TRUE(collaborators().removed_nodes.empty());
}

// Spec 2026B controlling-node maintenance (CL:005A.01.52.01.1).
// Deleting one of two queued nodes leaves the timer running for the remaining node.
TEST_F(DeviceResetLocallyCommandClassTest, DeletingOneQueuedNodeLeavesTimerArmed)
{
    const auto frame = v1_notification();
    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));
    auto second = endpoint.parent().parent().emplace_node(ATTRIBUTE_NODE_ID, SECOND_NODE_ID).emplace_node(ATTRIBUTE_ENDPOINT_ID, ROOT_ENDPOINT_ID);
    ASSERT_TRUE(second.is_valid());
    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(SECOND_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));

    collaborators().on_node_deleted(TEST_NODE_ID);

    EXPECT_TRUE(collaborators().timer.running);
}

// Spec 2026B controlling-node maintenance (CL:005A.01.52.01.1).
// A second Notification for the same node does not reset the retry counter.
TEST_F(DeviceResetLocallyCommandClassTest, SecondNotificationDoesNotResetRetryCount)
{
    const auto frame = v1_notification();
    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));
    fire_timer();
    fire_timer();
    ASSERT_EQ(SL_STATUS_OK, component->control_handler(connection_for(TEST_NODE_ID), frame.data(), static_cast<uint16_t>(frame.size())));

    fire_timer();

    EXPECT_EQ(REMOVE_RETRIES_MAX, collaborators().removed_nodes.size());
    EXPECT_EQ(REMOVE_TRIGGER_TIMEOUT_MS, collaborators().timer.interval_ms);
}
