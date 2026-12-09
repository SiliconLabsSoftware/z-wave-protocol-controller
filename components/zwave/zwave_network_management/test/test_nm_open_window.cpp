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
#include "zwave_network_management_remove_failed_report.h"

#include <cstdint>
#include <cstring>

extern "C" {
extern int nm_test_node_added_count;
extern int nm_test_node_deleted_count;
extern zwave_node_id_t nm_test_deleted_node_id;
extern int nm_test_remove_failed_report_count;
extern char nm_test_remove_failed_status[32];
extern int nm_test_error_count;
}

namespace
{

    /// Classic add mode used when inclusion starts: any node, network-wide.
    constexpr uint8_t kAddAnyNetworkWide = static_cast<uint8_t>(ADD_NODE_ANY | ADD_NODE_OPTION_NETWORK_WIDE);
    /// NodeID 0 means exclusion accepts whichever node starts exclusion.
    constexpr zwave_node_id_t kAnyNode = 0;
    /// Two distinct classic NodeIDs used to tell a repeated exclusion from a retargeted one.
    constexpr zwave_node_id_t kNodeIdTwo   = 2;
    constexpr zwave_node_id_t kNodeIdThree = 3;

    int timer_set_count                  = 0;
    uint64_t last_timer_interval         = 0;
    int add_node_count                   = 0;
    uint8_t last_add_mode                = 0;
    int remove_any_count                 = 0;
    int remove_node_id_count             = 0;
    int remove_node_id_stop_count        = 0;
    zwave_node_id_t last_removed_node_id = 0;
    zwave_node_id_t last_stopped_node_id = 0;
    int stop_ongoing_count               = 0;
    uint32_t nm_test_timeout_generation  = 0;
    sl_status_t zwapi_remove_result      = SL_STATUS_OK;

    void reset_observations()
    {
        timer_set_count                    = 0;
        last_timer_interval                = 0;
        add_node_count                     = 0;
        last_add_mode                      = 0;
        remove_any_count                   = 0;
        remove_node_id_count               = 0;
        remove_node_id_stop_count          = 0;
        last_removed_node_id               = 0;
        last_stopped_node_id               = 0;
        stop_ongoing_count                 = 0;
        zwapi_remove_result                = SL_STATUS_OK;
        nm_test_node_added_count           = 0;
        nm_test_node_deleted_count         = 0;
        nm_test_deleted_node_id            = 0;
        nm_test_remove_failed_report_count = 0;
        nm_test_remove_failed_status[0]    = '\0';
        nm_test_error_count                = 0;
    }

    void *timeout_event()
    {
        return reinterpret_cast<void *>(static_cast<uintptr_t>(nm_test_timeout_generation));
    }

    void *node_id_event(zwave_node_id_t node_id)
    {
        return reinterpret_cast<void *>(static_cast<intptr_t>(node_id));
    }

}  // namespace

extern "C" {

void nm_test_timer_set(struct timer_handle_t *timer, uint64_t interval, void (*callback)(void *), void *context)
{
    (void)timer;
    (void)callback;
    nm_test_timeout_generation++;
    timer_set_count++;
    last_timer_interval = interval;
    EXPECT_EQ(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(context)), nm_test_timeout_generation);
}

void nm_test_timer_stop(struct timer_handle_t *timer)
{
    (void)timer;
    nm_test_timeout_generation++;
}

sl_status_t nm_test_zwapi_add_node_to_network(uint8_t mode, void (*completed)(LEARN_INFO *))
{
    (void)completed;
    add_node_count++;
    last_add_mode = mode;
    return SL_STATUS_OK;
}

sl_status_t nm_test_zwapi_remove_node_from_network(uint8_t mode, void (*completed)(LEARN_INFO *))
{
    (void)mode;
    (void)completed;
    remove_any_count++;
    return zwapi_remove_result;
}

sl_status_t nm_test_zwapi_remove_node_id_from_network(uint8_t mode, zwave_node_id_t node_id, void (*completed)(LEARN_INFO *))
{
    (void)completed;
    if (mode == REMOVE_NODE_STOP) {
        remove_node_id_stop_count++;
        last_stopped_node_id = node_id;
        return SL_STATUS_OK;
    }
    remove_node_id_count++;
    last_removed_node_id = node_id;
    return zwapi_remove_result;
}

void nm_test_network_management_stop_ongoing_operations(void)
{
    stop_ongoing_count++;
}

void nm_test_network_management_refresh_cached_node_list(void) {}

}  // extern "C"

class NmOpenWindow : public ::testing::Test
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
TEST_F(NmOpenWindow, SecondAddWhileInclusionIsOpenResetsTheTimer)
{
    // Open classic inclusion from idle. That arms the timer and calls add-node once.
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    ASSERT_EQ(add_node_count, 1);
    ASSERT_EQ(last_add_mode, kAddAnyNetworkWide);

    // The second request is the one under test.
    reset_observations();
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    EXPECT_EQ(timer_set_count, 1);
    EXPECT_EQ(last_timer_interval, ADD_REMOVE_TIMEOUT);
    EXPECT_EQ(add_node_count, 0);
    EXPECT_EQ(stop_ongoing_count, 0);
}

// Exclusion while classic inclusion is open stops add mode and starts exclusion.
TEST_F(NmOpenWindow, RemoveWhileInclusionIsOpenStartsExclusion)
{
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    reset_observations();

    // NodeID 0 keeps the existing "any node" exclusion.
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kAnyNode));

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    EXPECT_EQ(stop_ongoing_count, 1);
    EXPECT_EQ(remove_any_count, 1);
    EXPECT_EQ(remove_node_id_count, 0);
    EXPECT_EQ(timer_set_count, 1);
    EXPECT_EQ(last_timer_interval, ADD_REMOVE_TIMEOUT);
    EXPECT_EQ(nms.exclusion_node_id_filter, kAnyNode);
}

// The same NodeID during an open exclusion only restarts the 60 second wait.
TEST_F(NmOpenWindow, SecondRemoveWithSameNodeIdResetsTheTimer)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kNodeIdTwo));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    ASSERT_EQ(nms.exclusion_node_id_filter, kNodeIdTwo);
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kNodeIdTwo));

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    EXPECT_EQ(nms.exclusion_node_id_filter, kNodeIdTwo);
    EXPECT_EQ(timer_set_count, 1);
    EXPECT_EQ(last_timer_interval, ADD_REMOVE_TIMEOUT);
    EXPECT_EQ(remove_node_id_count, 0);
    EXPECT_EQ(remove_any_count, 0);
    EXPECT_EQ(stop_ongoing_count, 0);
}

// A different NodeID during an open exclusion stops the current exclusion and starts the new one.
TEST_F(NmOpenWindow, SecondRemoveWithDifferentNodeIdRestartsExclusion)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kNodeIdTwo));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kNodeIdThree));

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    EXPECT_EQ(nms.exclusion_node_id_filter, kNodeIdThree);
    EXPECT_EQ(stop_ongoing_count, 1);
    EXPECT_EQ(remove_node_id_stop_count, 1);
    EXPECT_EQ(last_stopped_node_id, kNodeIdTwo);
    EXPECT_EQ(remove_node_id_count, 1);
    EXPECT_EQ(last_removed_node_id, kNodeIdThree);
    EXPECT_EQ(timer_set_count, 1);
    EXPECT_EQ(last_timer_interval, ADD_REMOVE_TIMEOUT);
}

// Inclusion while a node-id exclusion is open stops that exclusion before add mode.
TEST_F(NmOpenWindow, AddWhileTargetedExclusionIsOpenStopsThatExclusion)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kNodeIdTwo));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    EXPECT_EQ(remove_node_id_stop_count, 1);
    EXPECT_EQ(last_stopped_node_id, kNodeIdTwo);
    EXPECT_EQ(stop_ongoing_count, 1);
    EXPECT_EQ(add_node_count, 1);
    EXPECT_EQ(last_add_mode, kAddAnyNetworkWide);
    EXPECT_EQ(nms.exclusion_node_id_filter, kAnyNode);
}

// Inclusion while exclusion is open stops exclusion and starts classic inclusion.
TEST_F(NmOpenWindow, AddWhileExclusionIsOpenStartsInclusion)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kAnyNode));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    reset_observations();

    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    EXPECT_EQ(stop_ongoing_count, 1);
    EXPECT_EQ(add_node_count, 1);
    EXPECT_EQ(last_add_mode, kAddAnyNetworkWide);
    EXPECT_EQ(timer_set_count, 1);
    EXPECT_EQ(last_timer_interval, ADD_REMOVE_TIMEOUT);
    EXPECT_EQ(nms.flags, NMS_FLAG_S2_ADD);
}

// The chip rejected the replacement after the open window was stopped.
TEST_F(NmOpenWindow, RefusedReplaceOfInclusionReturnsToIdle)
{
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    reset_observations();
    zwapi_remove_result = SL_STATUS_FAIL;

    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kNodeIdTwo));

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(nms.exclusion_node_id_filter, kAnyNode);
    EXPECT_EQ(stop_ongoing_count, 1);
    EXPECT_EQ(remove_node_id_count, 1);
}

// After a node has been found, another add or remove does not restart the open window.
TEST_F(NmOpenWindow, AddOrRemoveAfterNodeFoundLeavesTheOperationAlone)
{
    nm_state_store(NM_NODE_FOUND);

    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kNodeIdTwo));

    EXPECT_EQ(nm_state_load(), NM_NODE_FOUND);
    EXPECT_EQ(timer_set_count, 0);
    EXPECT_EQ(add_node_count, 0);
    EXPECT_EQ(remove_any_count, 0);
    EXPECT_EQ(remove_node_id_count, 0);
    EXPECT_EQ(stop_ongoing_count, 0);
}

// SmartStart uses the same waiting state, and a classic add or remove does not refresh it.
TEST_F(NmOpenWindow, SmartStartInclusionIgnoresClassicAddAndRemove)
{
    nm_state_store(NM_WAITING_FOR_ADD);
    nms.flags = NMS_FLAG_SMART_START_INCLUSION;

    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kAnyNode));

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    EXPECT_EQ(nms.flags, NMS_FLAG_SMART_START_INCLUSION);
    EXPECT_EQ(timer_set_count, 0);
    EXPECT_EQ(add_node_count, 0);
    EXPECT_EQ(remove_any_count, 0);
    EXPECT_EQ(stop_ongoing_count, 0);
}

// Abort of an open inclusion stops add mode and publishes no inclusion error.
TEST_F(NmOpenWindow, AbortWhileInclusionIsOpenStopsWithoutAnError)
{
    nm_fsm_post_event(NM_EV_NODE_ADD, nullptr);
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_ADD);
    reset_observations();

    nm_fsm_post_event(NM_EV_ABORT, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(add_node_count, 1);
    EXPECT_EQ(last_add_mode, ADD_NODE_STOP);
    EXPECT_EQ(nm_test_node_added_count, 0);
    EXPECT_EQ(nm_test_error_count, 0);
}

// Abort of a node-id exclusion stops that session and does not report a removed node.
TEST_F(NmOpenWindow, AbortWhileTargetedExclusionIsOpenStopsThatExclusion)
{
    nm_fsm_post_event(NM_EV_NODE_REMOVE, node_id_event(kNodeIdTwo));
    ASSERT_EQ(nm_state_load(), NM_WAITING_FOR_NODE_REMOVAL);
    reset_observations();

    nm_fsm_post_event(NM_EV_ABORT, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(remove_node_id_stop_count, 1);
    EXPECT_EQ(last_stopped_node_id, kNodeIdTwo);
    EXPECT_EQ(nm_test_node_deleted_count, 0);
}

// Abort after the node is found, and before it has a NodeID, stops inclusion.
TEST_F(NmOpenWindow, AbortAfterNodeFoundStopsInclusion)
{
    nm_state_store(NM_NODE_FOUND);

    nm_fsm_post_event(NM_EV_ABORT, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(add_node_count, 1);
    EXPECT_EQ(last_add_mode, ADD_NODE_STOP);
    EXPECT_EQ(nm_test_node_added_count, 0);
    EXPECT_EQ(nm_test_error_count, 0);
}

// Abort after a NodeID exists publishes no Add report, including when the node stays.
TEST_F(NmOpenWindow, AbortWhileProtocolIsAddingTheNodePublishesNoAddReport)
{
    nm_state_store(NM_WAIT_FOR_PROTOCOL);
    nms.node_id_being_handled = kNodeIdTwo;
    nms.kex_fail_type         = ZWAVE_NETWORK_MANAGEMENT_KEX_FAIL_NONE;

    nm_fsm_post_event(NM_EV_ABORT, nullptr);

    EXPECT_EQ(nm_state_load(), NM_SEND_NOP);
    EXPECT_EQ(add_node_count, 1);
    EXPECT_EQ(last_add_mode, ADD_NODE_STOP_FAILED);
    EXPECT_EQ(nms.kex_fail_type, ZWAVE_NETWORK_MANAGEMENT_KEX_FAIL_CANCEL);
    EXPECT_EQ(nm_test_node_added_count, 0);
    EXPECT_EQ(timer_set_count, 1);
    EXPECT_EQ(last_timer_interval, SMART_START_SELF_DESTRUCT_TIMEOUT);

    // The self-destruct NOP is answered, so the node is still in the network.
    nm_fsm_post_event(NM_EV_TIMEOUT, timeout_event());
    ASSERT_EQ(nm_state_load(), NM_WAIT_FOR_TX_TO_SELF_DESTRUCT);
    nm_fsm_post_event(NM_EV_NOP_SUCCESS, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(nm_test_node_added_count, 0);
}

// Abort during zwapi_remove_failed_node reports operation_aborted once.
// The callback still deletes the node, and the next Remove Failed can succeed.
TEST_F(NmOpenWindow, AbortWhileRemoveFailedIsWaitingKeepsThatReport)
{
    nm_state_store(NM_WAITING_FOR_FAILED_NODE_REMOVAL);
    nms.node_id_being_handled = kNodeIdTwo;

    nm_fsm_post_event(NM_EV_ABORT, nullptr);
    nm_fsm_post_event(NM_EV_ABORT, nullptr);

    EXPECT_EQ(nm_state_load(), NM_WAITING_FOR_FAILED_NODE_REMOVAL);
    EXPECT_EQ(nm_test_remove_failed_report_count, 1);
    EXPECT_STREQ(nm_test_remove_failed_status, REMOVE_FAILED_STATUS_OPERATION_ABORTED);
    EXPECT_EQ(timer_set_count, 0);
    EXPECT_EQ(nm_test_node_deleted_count, 0);

    nm_fsm_post_event(NM_EV_REMOVE_FAILED_OK, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(nm_test_remove_failed_report_count, 1);
    EXPECT_EQ(nm_test_node_deleted_count, 1);
    EXPECT_EQ(nm_test_deleted_node_id, kNodeIdTwo);

    // The abort flag must not suppress the next Remove Failed result.
    nm_state_store(NM_WAITING_FOR_FAILED_NODE_REMOVAL);
    nms.node_id_being_handled = kNodeIdThree;
    reset_observations();
    nm_fsm_post_event(NM_EV_REMOVE_FAILED_OK, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(nm_test_remove_failed_report_count, 1);
    EXPECT_STREQ(nm_test_remove_failed_status, REMOVE_FAILED_STATUS_OPERATION_SUCCESSFUL);
    EXPECT_EQ(nm_test_deleted_node_id, kNodeIdThree);
}

// The existing timeout ends an aborted Remove Failed. A late callback does not
// delete the node after ZPC has returned to idle.
TEST_F(NmOpenWindow, AbortedRemoveFailedTimeoutDropsALateCallback)
{
    nm_state_store(NM_WAITING_FOR_FAILED_NODE_REMOVAL);
    nms.node_id_being_handled = kNodeIdTwo;
    nm_fsm_post_event(NM_EV_ABORT, nullptr);
    ASSERT_EQ(nm_test_remove_failed_report_count, 1);

    nm_fsm_post_event(NM_EV_TIMEOUT, timeout_event());

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(nm_test_remove_failed_report_count, 1);
    EXPECT_STREQ(nm_test_remove_failed_status, REMOVE_FAILED_STATUS_OPERATION_ABORTED);
    EXPECT_EQ(nm_test_node_deleted_count, 0);
    EXPECT_EQ(nm_test_error_count, 0);

    nm_fsm_post_event(NM_EV_REMOVE_FAILED_OK, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(nm_test_node_deleted_count, 0);
    EXPECT_EQ(nm_test_remove_failed_report_count, 1);
}

// A failed callback after abort does not replace operation_aborted with node_online.
TEST_F(NmOpenWindow, AbortedRemoveFailedFailDoesNotPublishAgain)
{
    nm_state_store(NM_WAITING_FOR_FAILED_NODE_REMOVAL);
    nms.node_id_being_handled = kNodeIdTwo;
    nm_fsm_post_event(NM_EV_ABORT, nullptr);

    nm_fsm_post_event(NM_EV_REMOVE_FAILED_FAIL, nullptr);

    EXPECT_EQ(nm_state_load(), NM_IDLE);
    EXPECT_EQ(nm_test_remove_failed_report_count, 1);
    EXPECT_STREQ(nm_test_remove_failed_status, REMOVE_FAILED_STATUS_OPERATION_ABORTED);
    EXPECT_EQ(nm_test_node_deleted_count, 0);
    EXPECT_EQ(nm_test_error_count, 0);
}

// Self-destruct uses the same wait and does not publish a user Remove Failed abort.
TEST_F(NmOpenWindow, AbortDuringSelfDestructRemovalPublishesNoRemoveFailedReport)
{
    nm_state_store(NM_WAIT_FOR_SELF_DESTRUCT_REMOVAL);
    nms.node_id_being_handled = kNodeIdTwo;

    nm_fsm_post_event(NM_EV_ABORT, nullptr);

    EXPECT_EQ(nm_state_load(), NM_WAIT_FOR_SELF_DESTRUCT_REMOVAL);
    EXPECT_EQ(nm_test_remove_failed_report_count, 0);
    EXPECT_EQ(nm_test_node_deleted_count, 0);
}
