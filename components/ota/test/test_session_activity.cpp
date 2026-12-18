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

#include "ota_state_machine.hpp"
#include "ota_step.hpp"
#include "component_connector.hpp"
#include "component_connector_common_events.hpp"
#include "update_manager.hpp"
#include "zwave_association_toolbox.h"
#include <gtest/gtest.h>
#include <future>
#include <variant>

namespace
{
    std::function<void(const std::string &, const std::string &)> ota_start_callback;
}

namespace zwave_command_class
{
    MqttApiBase::MqttApiBase() = default;
    void MqttApiBase::subscribe_topic(std::string_view topic, const std::function<void(const std::string &, const std::string &)> &callback, bool /*add_base_topic*/)
    {
        if (topic == ota::OTAMqttApi::MQTT_API_OTA_START_FIRMWARE_UPLOAD_TOPIC) {
            ota_start_callback = callback;
        }
    }

    void MqttApiBase::publish_report(std::string_view /*topic*/, const std::string & /*payload*/, bool /*retain*/, bool /*add_base_topic*/) {}
}  // namespace zwave_command_class

// System MQTT reporting is outside this session-storage test.
extern "C" void zwave_network_management_publish_remove_failed_report(zwave_node_id_t /*node_id*/, const char * /*status*/) {}

// Network cleanup is outside these OTA session tests. Satisfy the reference
// from network_monitor without depending on cyclic static archive link order.
void remove_desired_node_id_from_all_associations_in_network(zwave_node_id_t /*node_id*/)
{
    ADD_FAILURE() << "Unexpected network association cleanup during an OTA session test";
}

namespace
{
    using namespace ota;
    class TestStateMachine : public OtaStateMachine
    {
        public:
            using OtaStateMachine::register_step;
            using OtaStateMachine::set_transition;
    };
    constexpr zwave_node_id_t first_node  = 2;
    constexpr zwave_node_id_t second_node = 3;

    // Isolate session storage from image, MQTT, and radio behavior. The start
    // step parks at the requested phase; a later report completes that phase.
    class ParkSession : public OtaStep
    {
            OtaState phase;

        public:
            explicit ParkSession(OtaState state) : phase(state) {}
            StepResult on_enter(OtaSession &session) override
            {
                session.current_state = phase;
                return stay();
            }
            StepResult handle_event(OtaSession & /*session*/, std::optional<ota_external_event_data> event) override
            {
                return event ? done() : stay();
            }
            bool handles_external_event(ota_external_event_t /*event_type*/) const override
            {
                return true;
            }
            std::string name() const override
            {
                return "Park session";
            }
    };

    void configure(TestStateMachine &machine, OtaState phase)
    {
        machine.register_step(OtaState::START_UPLOAD, std::make_unique<ParkSession>(phase));
        machine.register_step(phase, std::make_unique<ParkSession>(phase));
        machine.register_step(OtaState::TRANSFER_DONE, std::make_unique<ParkSession>(OtaState::TRANSFER_DONE));
        machine.set_transition(phase, state_machine::StepResultCode::DONE, OtaState::TRANSFER_DONE);
    }

    void start(OtaStateMachine &machine, zwave_node_id_t node)
    {
        StartFirmwareUploadPayload payload;
        payload.node_id = node;
        machine.process_event({ota_external_event_t::MQTT_START_UPLOAD, node, payload});
    }

    class SessionActivity : public testing::TestWithParam<OtaState>
    {};

    // D5: any existing session blocks OTW, including both passive waiting phases.
    TEST_P(SessionActivity, ReportsSessionUntilLastRemoval)
    {
        TestStateMachine machine;
        configure(machine, GetParam());
        const auto query = machine.session_activity_query();
        EXPECT_FALSE(query());
        start(machine, first_node);
        EXPECT_TRUE(query());
        // Complete via the ordinary state-machine removal path.
        machine.process_event({ota_external_event_t::FIRMWARE_MD_REPORT_RECEIVED, first_node, {}});
        EXPECT_FALSE(query());
    }
    INSTANTIATE_TEST_SUITE_P(TransferAndPassivePhases, SessionActivity, testing::Values(OtaState::UPLOAD_DELIVER_FIRMWARE_CHUNKS, OtaState::WAITING_FOR_ACTIVATION, OtaState::WAITING_FOR_RECONNECT));

    // D5: removing one passive session must not hide another session.
    TEST(SessionActivityQuery, RemainsTrueUntilAllSessionsAreRemoved)
    {
        TestStateMachine machine;
        configure(machine, OtaState::WAITING_FOR_ACTIVATION);
        const auto query = machine.session_activity_query();
        start(machine, first_node);
        start(machine, second_node);
        machine.process_event({ota_external_event_t::MQTT_ABORT, first_node, {}});
        EXPECT_TRUE(query());
        machine.process_event({ota_external_event_t::MQTT_ABORT, second_node, {}});
        EXPECT_FALSE(query());
    }

    // D5: a session rejected during startup must not leave a stale busy snapshot.
    TEST(SessionActivityQuery, FailedStartClearsSnapshot)
    {
        class RejectStart : public ParkSession
        {
            public:
                RejectStart() : ParkSession(OtaState::START_UPLOAD) {}
                StepResult on_enter(OtaSession & /*session*/) override
                {
                    return fail();
                }
        };
        TestStateMachine machine;
        machine.register_step(OtaState::START_UPLOAD, std::make_unique<RejectStart>());
        machine.register_step(OtaState::FAILED, std::make_unique<ParkSession>(OtaState::FAILED));
        const auto query = machine.session_activity_query();
        start(machine, first_node);
        EXPECT_FALSE(query());
    }

    // A callback retained by the connector is safe after its manager is destroyed.
    TEST(SessionActivityQuery, ExpiredSnapshotReturnsFalse)
    {
        std::function<bool()> query;
        {
            TestStateMachine machine;
            configure(machine, OtaState::WAITING_FOR_ACTIVATION);
            query = machine.session_activity_query();
            start(machine, first_node);
            ASSERT_TRUE(query());
        }
        EXPECT_FALSE(query());
    }

    // D5: a query completes even while the OTA worker is inside a blocked step.
    TEST(SessionActivityQuery, QueryDoesNotWaitForWorkerStep)
    {
        class BlockedStart : public ParkSession
        {
                std::promise<void> &entered;
                std::shared_future<void> released;

            public:
                BlockedStart(std::promise<void> &ready, std::shared_future<void> release) : ParkSession(OtaState::WAITING_FOR_ACTIVATION), entered(ready), released(release) {}
                StepResult on_enter(OtaSession &session) override
                {
                    entered.set_value();
                    released.wait();
                    return ParkSession::on_enter(session);
                }
        };
        TestStateMachine machine;
        std::promise<void> entered;
        auto ready = entered.get_future();
        std::promise<void> release;
        machine.register_step(OtaState::START_UPLOAD, std::make_unique<BlockedStart>(entered, release.get_future().share()));
        const auto query = machine.session_activity_query();
        auto worker      = std::async(std::launch::async, [&] { start(machine, first_node); });
        ready.wait();
        auto reply                    = std::async(std::launch::async, query);
        constexpr auto query_deadline = std::chrono::seconds(1);
        const auto status             = reply.wait_for(query_deadline);
        // Always unblock before assertions, including when a locking regression occurs.
        release.set_value();
        worker.get();
        EXPECT_EQ(status, std::future_status::ready);
        EXPECT_TRUE(reply.get());
    }

    // Connector request/reply reaches the manager without waiting on its worker.
    TEST(SessionActivityQuery, ConnectorReportsIdleAndDestroyedManager)
    {
        component_connector connector;
        using Events       = zwave_command_class::component_connector_common_events_t;
        const auto request = [&] {
            auto reply = connector.fire_event_async<std::monostate, bool>(static_cast<uint32_t>(Events::COMPONENT_CONNECTOR_OTA_HAS_ACTIVE_SESSION), {});
            connector.run();
            const auto result = reply.get();
            EXPECT_EQ(result.first, SL_STATUS_OK);
            EXPECT_FALSE(result.second);
        };
        {
            update_manager manager;
            // A mismatched payload must be rejected by the registered typed handler;
            // this distinguishes registration from the connector's no-handler default.
            auto invalid = connector.fire_event_async<int, bool>(static_cast<uint32_t>(Events::COMPONENT_CONNECTOR_OTA_HAS_ACTIVE_SESSION), 0);
            connector.run();
            EXPECT_EQ(invalid.get().first, SL_STATUS_FAIL);
            request();
        }
        request();
    }

    // A valid MQTT start already queued for the OTA worker blocks OTW admission.
    TEST(SessionActivityQuery, ConnectorReportsPendingMqttStart)
    {
        component_connector connector;
        update_manager manager;
        ASSERT_EQ(manager.initialize(), SL_STATUS_OK);
        const auto start_request = std::exchange(ota_start_callback, {});
        ASSERT_TRUE(start_request);

        // Address the test's first end node and ask for immediate activation.
        const nlohmann::json payload {{"node_id", first_node}, {"image_name", "node.gbl"}, {"wait_for_activation", false}};
        start_request(OTAMqttApi::MQTT_API_OTA_START_FIRMWARE_UPLOAD_TOPIC, payload.dump());

        // Run only the connector. No session has been created by the OTA worker yet.
        using Events = zwave_command_class::component_connector_common_events_t;
        auto reply   = connector.fire_event_async<std::monostate, bool>(static_cast<uint32_t>(Events::COMPONENT_CONNECTOR_OTA_HAS_ACTIVE_SESSION), {});
        connector.run();
        const auto result = reply.get();
        EXPECT_EQ(result.first, SL_STATUS_OK);
        EXPECT_TRUE(result.second);
        EXPECT_FALSE(manager.event_queue.empty());
    }
}  // namespace
