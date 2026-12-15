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
 *****************************************************************************/

#include <gtest/gtest.h>

#include "nm_state_machine.h"
#include "zwapi_protocol_controller.h"
#include "zwave_network_management.h"

#include <cstdint>
#include <cstring>

extern "C" {
extern int nm_test_node_added_count;
extern int nm_test_node_deleted_count;
extern zwave_node_id_t nm_test_deleted_node_id;
extern bool nm_test_reset_ongoing;
extern int nm_test_error_count;
}

namespace zwave_component::test
{

    /// Classic add mode used when inclusion starts: any node, network-wide.
    constexpr uint8_t ADD_ANY_NETWORK_WIDE = static_cast<uint8_t>(ADD_NODE_ANY | ADD_NODE_OPTION_NETWORK_WIDE);
    /// NodeID 0 means exclusion accepts whichever node starts exclusion.
    constexpr zwave_node_id_t ANY_NODE_ID = 0;
    /// Two distinct classic NodeIDs used to tell a repeated exclusion from a retargeted one.
    constexpr zwave_node_id_t FIRST_NODE_ID  = 2;
    constexpr zwave_node_id_t SECOND_NODE_ID = 3;

    struct TestObservations {
            int timer_set_count                  = 0;
            uint64_t last_timer_interval         = 0;
            int add_node_count                   = 0;
            int add_node_stop_count              = 0;
            uint8_t last_add_mode                = 0;
            int remove_any_count                 = 0;
            int remove_any_stop_count            = 0;
            int remove_node_id_count             = 0;
            int remove_node_id_stop_count        = 0;
            zwave_node_id_t last_removed_node_id = 0;
            zwave_node_id_t last_stopped_node_id = 0;
            zwave_node_id_t filter_at_remove     = 0;
            sl_status_t zwapi_remove_result      = SL_STATUS_OK;
    };

    static TestObservations obs;
    static uint32_t timeout_generation = 0;

    static void reset_observations()
    {
        obs                        = {};
        nm_test_node_added_count   = 0;
        nm_test_node_deleted_count = 0;
        nm_test_deleted_node_id    = 0;
        nm_test_reset_ongoing      = false;
        nm_test_error_count        = 0;
    }

    static void *timeout_event()
    {
        return reinterpret_cast<void *>(static_cast<uintptr_t>(timeout_generation));
    }

    static void *node_id_event(zwave_node_id_t node_id)
    {
        return reinterpret_cast<void *>(static_cast<intptr_t>(node_id));
    }

}  // namespace zwave_component::test

using namespace zwave_component::test;

extern "C" {

void timer_set(struct timer_handle_t *timer, uint64_t interval, void (*callback)(void *), void *context)
{
    (void)timer;
    (void)callback;
    timeout_generation++;
    obs.timer_set_count++;
    obs.last_timer_interval = interval;
    EXPECT_EQ(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(context)), timeout_generation);
}

void timer_stop(struct timer_handle_t *timer)
{
    (void)timer;
    timeout_generation++;
}

sl_status_t zwapi_add_node_to_network(uint8_t mode, void (*completed)(LEARN_INFO *))
{
    (void)completed;
    obs.last_add_mode = mode;
    if (mode == ADD_NODE_STOP) {
        obs.add_node_stop_count++;
        return SL_STATUS_OK;
    }
    obs.add_node_count++;
    return SL_STATUS_OK;
}

sl_status_t zwapi_remove_node_from_network(uint8_t mode, void (*completed)(LEARN_INFO *))
{
    (void)completed;
    if (mode == REMOVE_NODE_STOP) {
        obs.remove_any_stop_count++;
        return SL_STATUS_OK;
    }
    obs.remove_any_count++;
    obs.filter_at_remove = nms.exclusion_node_id_filter;
    return obs.zwapi_remove_result;
}

sl_status_t zwapi_remove_node_id_from_network(uint8_t mode, zwave_node_id_t node_id, void (*completed)(LEARN_INFO *))
{
    (void)completed;
    if (mode == REMOVE_NODE_STOP) {
        obs.remove_node_id_stop_count++;
        obs.last_stopped_node_id = node_id;
        return SL_STATUS_OK;
    }
    obs.remove_node_id_count++;
    obs.last_removed_node_id = node_id;
    obs.filter_at_remove     = nms.exclusion_node_id_filter;
    return obs.zwapi_remove_result;
}

}  // extern "C"

class NetworkManagementAddRemoveTest : public ::testing::Test
{
    protected:
        void SetUp() override
        {
            // The state machine keeps its operation data in one process-lifetime struct.
            std::memset(&nms, 0, sizeof(nms));
            nm_state_store(NM_IDLE);
            reset_observations();
        }
};

// A second inclusion while classic inclusion is open only restarts the 60 second wait.
TEST_F(NetworkManagementAddRemoveTest, SecondAddWhileInclusionIsOpenResetsTheTimer)
{
    // Open classic inclusion from idle. That arms the timer and calls add-node once.
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    ASSERT_EQ(obs.add_node_count, 1);
    ASSERT_EQ(obs.last_add_mode, ADD_ANY_NETWORK_WIDE);

    // The second request is the one under test.
    reset_observations();
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    EXPECT_EQ(obs.timer_set_count, 1);
    EXPECT_EQ(obs.last_timer_interval, ADD_REMOVE_TIMEOUT);
    EXPECT_EQ(obs.add_node_count, 0);
    EXPECT_EQ(obs.add_node_stop_count, 0);
}

// Exclusion while classic inclusion is open stops add mode and starts exclusion.
TEST_F(NetworkManagementAddRemoveTest, RemoveWhileInclusionIsOpenStartsExclusion)
{
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    reset_observations();

    // NodeID 0 keeps the existing "any node" exclusion.
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(ANY_NODE_ID));

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    EXPECT_EQ(obs.add_node_stop_count, 1);
    EXPECT_EQ(obs.remove_any_count, 1);
    EXPECT_EQ(obs.remove_node_id_count, 0);
    EXPECT_EQ(obs.timer_set_count, 1);
    EXPECT_EQ(obs.last_timer_interval, ADD_REMOVE_TIMEOUT);
    EXPECT_EQ(obs.filter_at_remove, ANY_NODE_ID);
    EXPECT_EQ(nms.exclusion_node_id_filter, ANY_NODE_ID);
}

// The same NodeID during an open exclusion only restarts the 60 second wait.
TEST_F(NetworkManagementAddRemoveTest, SecondRemoveWithSameNodeIdResetsTheTimer)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    ASSERT_EQ(obs.filter_at_remove, FIRST_NODE_ID);
    ASSERT_EQ(nms.exclusion_node_id_filter, FIRST_NODE_ID);
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    EXPECT_EQ(nms.exclusion_node_id_filter, FIRST_NODE_ID);
    EXPECT_EQ(obs.timer_set_count, 1);
    EXPECT_EQ(obs.last_timer_interval, ADD_REMOVE_TIMEOUT);
    EXPECT_EQ(obs.remove_node_id_count, 0);
    EXPECT_EQ(obs.remove_any_count, 0);
    EXPECT_EQ(obs.remove_node_id_stop_count, 0);
}

// A different NodeID during an open exclusion stops the current exclusion and starts the new one.
TEST_F(NetworkManagementAddRemoveTest, SecondRemoveWithDifferentNodeIdRestartsExclusion)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(SECOND_NODE_ID));

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    EXPECT_EQ(obs.filter_at_remove, SECOND_NODE_ID);
    EXPECT_EQ(nms.exclusion_node_id_filter, SECOND_NODE_ID);
    EXPECT_EQ(obs.remove_node_id_stop_count, 1);
    EXPECT_EQ(obs.remove_any_stop_count, 0);
    EXPECT_EQ(obs.last_stopped_node_id, FIRST_NODE_ID);
    EXPECT_EQ(obs.remove_node_id_count, 1);
    EXPECT_EQ(obs.last_removed_node_id, SECOND_NODE_ID);
    EXPECT_EQ(obs.timer_set_count, 1);
    EXPECT_EQ(obs.last_timer_interval, ADD_REMOVE_TIMEOUT);
}

// Inclusion while a node-id exclusion is open stops that exclusion before add mode.
TEST_F(NetworkManagementAddRemoveTest, AddWhileTargetedExclusionIsOpenStopsThatExclusion)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    EXPECT_EQ(obs.remove_node_id_stop_count, 1);
    EXPECT_EQ(obs.remove_any_stop_count, 0);
    EXPECT_EQ(obs.last_stopped_node_id, FIRST_NODE_ID);
    EXPECT_EQ(obs.add_node_count, 1);
    EXPECT_EQ(obs.last_add_mode, ADD_ANY_NETWORK_WIDE);
    EXPECT_EQ(nms.exclusion_node_id_filter, ANY_NODE_ID);
}

// Inclusion while exclusion is open stops exclusion and starts classic inclusion.
TEST_F(NetworkManagementAddRemoveTest, AddWhileExclusionIsOpenStartsInclusion)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(ANY_NODE_ID));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    EXPECT_EQ(obs.remove_any_stop_count, 1);
    EXPECT_EQ(obs.remove_node_id_stop_count, 0);
    EXPECT_EQ(obs.add_node_count, 1);
    EXPECT_EQ(obs.last_add_mode, ADD_ANY_NETWORK_WIDE);
    EXPECT_EQ(obs.timer_set_count, 1);
    EXPECT_EQ(obs.last_timer_interval, ADD_REMOVE_TIMEOUT);
    EXPECT_EQ(nms.flags, NMS_FLAG_S2_ADD);
}

// Protocol node-found leaves the extendable exclusion window.
TEST_F(NetworkManagementAddRemoveTest, NodeFoundClosesTheExclusionWindow)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_REMOVE_FOUND, nullptr);

    EXPECT_EQ(nm_state_load(), NM_NODE_REMOVAL_STARTED);
    EXPECT_EQ(nms.exclusion_node_id_filter, FIRST_NODE_ID);
    EXPECT_EQ(obs.timer_set_count, 1);
    EXPECT_EQ(obs.last_timer_interval, ADD_REMOVE_TIMEOUT);
    EXPECT_EQ(obs.remove_node_id_stop_count, 0);
    EXPECT_EQ(obs.remove_node_id_count, 0);

    // A removal status that follows node-found does not open the window again.
    reset_observations();
    nm_fsm_post_event(NM_EV_NODE_REMOVE_FOUND, nullptr);

    EXPECT_EQ(nm_state_load(), NM_NODE_REMOVAL_STARTED);
    EXPECT_EQ(obs.timer_set_count, 0);
    EXPECT_EQ(obs.remove_node_id_stop_count, 0);
}

// After a node has been found, Add and Remove are busy and do not stop exclusion.
TEST_F(NetworkManagementAddRemoveTest, AddOrRemoveAfterExclusionNodeFoundReturnsBusy)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    nm_fsm_post_event(NM_EV_NODE_REMOVE_FOUND, nullptr);
    ASSERT_EQ(nm_state_load(), NM_NODE_REMOVAL_STARTED);
    reset_observations();

    EXPECT_EQ(zwave_network_management_add_node(), SL_STATUS_BUSY);
    EXPECT_EQ(zwave_network_management_remove_node(SECOND_NODE_ID), SL_STATUS_BUSY);
    EXPECT_EQ(zwave_network_management_get_activity(nm_state_load()), ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_EXCLUSION_ONGOING);

    // An event queued before the state change is still ignored.
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(SECOND_NODE_ID));

    EXPECT_EQ(nm_state_load(), NM_NODE_REMOVAL_STARTED);
    EXPECT_EQ(nms.exclusion_node_id_filter, FIRST_NODE_ID);
    EXPECT_EQ(obs.timer_set_count, 0);
    EXPECT_EQ(obs.add_node_count, 0);
    EXPECT_EQ(obs.remove_any_count, 0);
    EXPECT_EQ(obs.remove_node_id_count, 0);
    EXPECT_EQ(obs.remove_node_id_stop_count, 0);
    EXPECT_EQ(obs.add_node_stop_count, 0);
    EXPECT_EQ(obs.remove_any_stop_count, 0);
}

// A completed removal after node-found stops exclusion and reports the deleted node.
TEST_F(NetworkManagementAddRemoveTest, RemovalCompleteAfterNodeFoundReportsTheDeletedNode)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    nm_fsm_post_event(NM_EV_NODE_REMOVE_FOUND, nullptr);
    ASSERT_EQ(nm_state_load(), NM_NODE_REMOVAL_STARTED);
    // The protocol callback records the NodeID before completion.
    nms.node_id_being_handled = FIRST_NODE_ID;
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_REMOVE_COMPLETE, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(obs.remove_node_id_stop_count, 1);
    EXPECT_EQ(obs.last_stopped_node_id, FIRST_NODE_ID);
    EXPECT_EQ(nm_test_node_deleted_count, 1);
    EXPECT_EQ(nm_test_deleted_node_id, FIRST_NODE_ID);
}

// Failure after node-found stops exclusion and does not report a deleted node.
TEST_F(NetworkManagementAddRemoveTest, RemovalFailedAfterNodeFoundReturnsToIdle)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    nm_fsm_post_event(NM_EV_NODE_REMOVE_FOUND, nullptr);
    ASSERT_EQ(nm_state_load(), NM_NODE_REMOVAL_STARTED);
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_REMOVE_FAILED, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(obs.remove_node_id_stop_count, 1);
    EXPECT_EQ(obs.last_stopped_node_id, FIRST_NODE_ID);
    EXPECT_EQ(nm_test_node_deleted_count, 0);
}

// The replacement timer can still end exclusion after a node has been found.
TEST_F(NetworkManagementAddRemoveTest, RemovalTimeoutAfterNodeFoundReturnsToIdle)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    nm_fsm_post_event(NM_EV_NODE_REMOVE_FOUND, nullptr);
    ASSERT_EQ(nm_state_load(), NM_NODE_REMOVAL_STARTED);
    reset_observations();

    nm_fsm_post_event(NM_EV_TIMEOUT, timeout_event());

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(obs.remove_node_id_stop_count, 1);
    EXPECT_EQ(obs.last_stopped_node_id, FIRST_NODE_ID);
    EXPECT_EQ(nm_test_node_deleted_count, 0);
}

// Abort after node-found stops that exclusion and does not report a deleted node.
TEST_F(NetworkManagementAddRemoveTest, AbortAfterExclusionNodeFoundStopsThatExclusion)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    nm_fsm_post_event(NM_EV_NODE_REMOVE_FOUND, nullptr);
    ASSERT_EQ(nm_state_load(), NM_NODE_REMOVAL_STARTED);
    reset_observations();

    nm_fsm_post_event(NM_EV_ABORT, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(obs.remove_node_id_stop_count, 1);
    EXPECT_EQ(obs.last_stopped_node_id, FIRST_NODE_ID);
    EXPECT_EQ(nm_test_node_deleted_count, 0);
}

// The chip rejected the replacement after the open window was stopped.
TEST_F(NetworkManagementAddRemoveTest, RefusedReplaceOfInclusionReturnsToIdle)
{
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    reset_observations();
    obs.zwapi_remove_result = SL_STATUS_FAIL;

    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(nms.exclusion_node_id_filter, ANY_NODE_ID);
    EXPECT_EQ(obs.add_node_stop_count, 1);
    EXPECT_EQ(obs.remove_node_id_count, 1);
}

// After a node has been found, another add or remove does not restart the open window.
TEST_F(NetworkManagementAddRemoveTest, AddOrRemoveAfterNodeFoundLeavesTheOperationAlone)
{
    nm_state_store(NM_NODE_FOUND);

    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));

    EXPECT_EQ(nm_state_load(), NM_NODE_FOUND);
    EXPECT_EQ(obs.timer_set_count, 0);
    EXPECT_EQ(obs.add_node_count, 0);
    EXPECT_EQ(obs.add_node_stop_count, 0);
    EXPECT_EQ(obs.remove_any_count, 0);
    EXPECT_EQ(obs.remove_node_id_count, 0);
}

// SmartStart uses the same waiting state, and a classic add or remove does not refresh it.
TEST_F(NetworkManagementAddRemoveTest, SmartStartInclusionIgnoresClassicAddAndRemove)
{
    nms.flags = NMS_FLAG_SMART_START_INCLUSION;
    nm_state_store(NM_WAITING_FOR_ADD);

    EXPECT_EQ(zwave_network_management_add_node(), SL_STATUS_BUSY);
    EXPECT_EQ(zwave_network_management_remove_node(ANY_NODE_ID), SL_STATUS_BUSY);

    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(ANY_NODE_ID));

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    EXPECT_EQ(nms.flags, NMS_FLAG_SMART_START_INCLUSION);
    EXPECT_EQ(obs.timer_set_count, 0);
    EXPECT_EQ(obs.add_node_count, 0);
    EXPECT_EQ(obs.add_node_stop_count, 0);
    EXPECT_EQ(obs.remove_any_count, 0);
}

// An ongoing controller reset rejects Add and Remove even while a window is open.
TEST_F(NetworkManagementAddRemoveTest, AddAndRemoveReturnBusyWhenResetIsOngoing)
{
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    nm_test_reset_ongoing = true;

    EXPECT_EQ(zwave_network_management_add_node(), SL_STATUS_BUSY);
    EXPECT_EQ(zwave_network_management_remove_node(ANY_NODE_ID), SL_STATUS_BUSY);

    nm_test_reset_ongoing = false;
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    nm_test_reset_ongoing = true;

    EXPECT_EQ(zwave_network_management_add_node(), SL_STATUS_BUSY);
    EXPECT_EQ(zwave_network_management_remove_node(FIRST_NODE_ID), SL_STATUS_BUSY);
}

// Abort of an open inclusion stops add mode and publishes no inclusion error.
TEST_F(NetworkManagementAddRemoveTest, AbortWhileInclusionIsOpenStopsWithoutAnError)
{
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    reset_observations();

    nm_fsm_post_event(NM_EV_ABORT, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(obs.add_node_stop_count, 1);
    EXPECT_EQ(obs.last_add_mode, ADD_NODE_STOP);
    EXPECT_EQ(nm_test_node_added_count, 0);
    EXPECT_EQ(nm_test_error_count, 0);
}

// Abort of a node-id exclusion stops that session and does not report a removed node.
TEST_F(NetworkManagementAddRemoveTest, AbortWhileTargetedExclusionIsOpenStopsThatExclusion)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(FIRST_NODE_ID));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    reset_observations();

    nm_fsm_post_event(NM_EV_ABORT, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(obs.remove_node_id_stop_count, 1);
    EXPECT_EQ(obs.last_stopped_node_id, FIRST_NODE_ID);
    EXPECT_EQ(nm_test_node_deleted_count, 0);
}
