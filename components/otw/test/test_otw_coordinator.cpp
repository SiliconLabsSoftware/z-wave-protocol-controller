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

#include "otw_coordinator.hpp"
#include "otw_stop.hpp"
#include <csignal>
#include <cstdlib>
#include <unistd.h>
#include "component_connector_types.hpp"

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <variant>

using namespace otw;
using namespace testing;
using nlohmann::json;

namespace
{
    using event                          = zwave_command_class::component_connector_common_events_t;
    using mqtt_subscription              = std::function<void(const std::string &, const std::string &)>;
    constexpr auto wait_limit            = std::chrono::seconds(3);
    constexpr uint8_t supported_series   = 8;
    constexpr uint8_t unsupported_series = 5;
    constexpr char image_name[]          = "ncp.gbl";
    const std::vector<uint8_t> image {0xeb, 0x17, 0xa6, 0x03};  // Gecko GBL header tag.

    class recorder
    {
        public:
            void add(std::string value)
            {
                std::lock_guard lock(mutex);
                events.push_back(std::move(value));
                ready.notify_all();
            }

            bool await(const std::string &value)
            {
                std::unique_lock lock(mutex);
                return ready.wait_for(lock, wait_limit, [&] { return std::find(events.begin(), events.end(), value) != events.end(); });
            }

            std::vector<std::string> snapshot()
            {
                std::lock_guard lock(mutex);
                return events;
            }

            std::map<std::string, mqtt_subscription> subscriptions;

        private:
            std::mutex mutex;
            std::condition_variable ready;
            std::vector<std::string> events;
    };

    recorder *mqtt_reports = nullptr;

    class link_mock : public zwave_component::ncp_link
    {
        public:
            MOCK_METHOD(sl_status_t, info, (zwapi_chip_data_t &, zwapi_protocol_version_information_t &), (override));
            MOCK_METHOD(sl_status_t, enter_bootloader, (), (override));
            MOCK_METHOD(sl_status_t, write, (const uint8_t *, size_t), (override));
            MOCK_METHOD(int, read, (uint8_t *, size_t, uint32_t), (override));
            MOCK_METHOD(sl_status_t, reconnect, (), (override));
    };

    class bootloader_mock : public gecko_btl::bootloader
    {
        public:
            MOCK_METHOD(bool, is_gbl_image, (const std::vector<uint8_t> &), (const, override));
            MOCK_METHOD(gecko_btl::result, wait_for_menu, (), (override));
            MOCK_METHOD(gecko_btl::result, upload, (const std::vector<uint8_t> &, const gecko_btl::progress_callback &), (override));
            MOCK_METHOD(gecko_btl::result, run, (), (override));
    };
}  // namespace

namespace zwave_command_class
{
    MqttApiBase::MqttApiBase() = default;
    void MqttApiBase::subscribe_topic(std::string_view topic, const mqtt_subscription &callback, bool add_base_topic)
    {
        EXPECT_TRUE(add_base_topic);
        mqtt_reports->subscriptions.emplace(topic, callback);
    }

    void MqttApiBase::publish_report(std::string_view topic, const std::string &payload, bool retain, bool add_base_topic)
    {
        EXPECT_TRUE(add_base_topic);
        EXPECT_FALSE(retain);
        const auto report = json::parse(payload);
        if (report.contains("state")) {
            mqtt_reports->add(report.at("state").get<std::string>());
            return;
        }
        if (topic == "OTW/Start/Report") {
            mqtt_reports->add("start:" + report.value("reason", std::string("accepted")));
        } else if (topic == "OTW/Progress/Report") {
            std::string result = "done:" + report.value("reason", std::string("success"));
            if (report.value("ncp_in_bootloader", false)) {
                result += ":bootloader";
            }
            mqtt_reports->add(std::move(result));
        }
    }
}  // namespace zwave_command_class

class Coordinator : public Test
{
    protected:
        static inline Coordinator *current = nullptr;
        component_connector connector;
        recorder recorded;
        std::filesystem::path directory;
        StrictMock<link_mock> link;
        std::unique_ptr<StrictMock<bootloader_mock>> boot = std::make_unique<StrictMock<bootloader_mock>>();
        std::unique_ptr<coordinator> worker;
        std::atomic_bool active_ota {false};
        std::atomic_bool network_busy {false};
        std::atomic_bool tx_report_dispatched {false};
        std::atomic_bool throw_after_fence {false};
        bool filter_off_throws    = false;
        bool fail_after_fence     = false;
        bool busy_at_fence        = false;
        bool ota_at_fence         = false;
        bool retry_filter         = false;
        bool refresh_failed       = false;
        sl_status_t ota_status    = SL_STATUS_OK;
        sl_status_t filter_status = SL_STATUS_OK;
        sl_status_t flush_status  = SL_STATUS_OK;
        std::shared_future<void> ota_query_release;
        std::shared_future<void> tx_dispatch_release;

        static void SetUpTestSuite()
        {
            component_connector bus;
            using payload = std::monostate;
            bus.connect_typed<event, payload, bool>(event::COMPONENT_CONNECTOR_OTA_HAS_ACTIVE_SESSION, [](const payload &, bool &active) {
                if (current->ota_query_release.valid()) {
                    current->recorded.add("ota:query");
                    current->ota_query_release.wait();
                }
                active = current->active_ota.load();
                return current->ota_status;
            });
            bus.connect_typed<event, payload, bool>(event::COMPONENT_CONNECTOR_MQTT_REQUEST_FILTER_ON, [](const payload &, bool &enabled) {
                if (current->filter_status != SL_STATUS_OK) {
                    return current->filter_status;
                }
                if (std::exchange(current->retry_filter, false)) {
                    current->recorded.add("filter:busy");
                    enabled = false;
                    return SL_STATUS_OK;
                }
                if (current->busy_at_fence) {
                    current->network_busy = true;
                }
                if (current->ota_at_fence) {
                    current->active_ota = true;
                }
                if (current->fail_after_fence) {
                    current->throw_after_fence = true;
                }
                current->recorded.add("filter:on");
                enabled = true;
                return SL_STATUS_OK;
            });
            bus.connect_typed<event, payload>(event::COMPONENT_CONNECTOR_TX_QUEUE_FLUSH_REQUESTED, [](const payload &) {
                current->recorded.add("tx:request");
                if (current->tx_dispatch_release.valid()) {
                    current->tx_dispatch_release.wait();
                }
                return current->flush_status;
            });
            using flush_payload = zwave_command_class::component_connector_tx_queue_flush_complete_payload_t;
            bus.connect_typed<event, flush_payload>(event::COMPONENT_CONNECTOR_TX_QUEUE_FLUSH_COMPLETE, [](const flush_payload &) {
                current->tx_report_dispatched = true;
                return SL_STATUS_OK;
            });
            bus.connect_typed<event>(event::COMPONENT_CONNECTOR_NETWORK_INFORMATION_REFRESH_REQUESTED, [] {
                current->recorded.add("network:refresh");
                if (current->refresh_failed) {
                    throw std::runtime_error("Network refresh failed");
                }
            });
            bus.connect_typed<event>(event::COMPONENT_CONNECTOR_TX_QUEUE_REOPEN_REQUESTED, [] { current->recorded.add("tx:open"); });
            bus.connect_typed<event>(event::COMPONENT_CONNECTOR_MQTT_REQUEST_FILTER_OFF, [] {
                current->recorded.add("filter:off");
                if (current->filter_off_throws) {
                    throw std::runtime_error("MQTT reopen failed");
                }
            });
        }

        void SetUp() override
        {
            current      = this;
            mqtt_reports = &recorded;

            auto pattern = (std::filesystem::temp_directory_path() / "otw-coordinator-XXXXXX").string();
            ASSERT_NE(mkdtemp(pattern.data()), nullptr);
            directory = pattern;
            filesystem_image_store store(directory, image.size());
            ASSERT_EQ(store.store(image_name, image), image_status::success);

            worker = std::make_unique<coordinator>(
              link,
              [this] { return coordinator_settings {directory, image.size()}; },
              [this] {
                  if (throw_after_fence.exchange(false)) {
                      throw std::runtime_error("Activity check failed after MQTT fence");
                  }
                  return network_busy.load();
              },
              [this] { recorded.add("connection:lost"); },
              [this](gecko_btl::transport &) { return std::move(boot); });
            expect_info(supported_series);
            ASSERT_EQ(worker->initialize(), SL_STATUS_OK);
            connector.start();
            worker->start();
        }

        std::atomic<int> elapsed_seconds {0};
        void automatic_worker(std::filesystem::path path, std::chrono::seconds delay = std::chrono::seconds(20), bool enabled = true)
        {
            worker->shutdown();
            worker.reset();
            recorded.subscriptions.clear();  // Drop callbacks belonging to the previous test worker.
            worker = std::make_unique<coordinator>(
              link,
              [this, path, delay, enabled] { return coordinator_settings {directory, image.size(), enabled, path, delay}; },
              [this] { return network_busy.load(); },
              [this] { recorded.add("connection:lost"); },
              [this](gecko_btl::transport &) { return std::move(boot); },
              [this] {
                  const auto now = std::chrono::steady_clock::time_point {} + std::chrono::seconds(elapsed_seconds.load());
                  recorded.add("clock:read");
                  return now;
              });
            expect_info(supported_series);
            ASSERT_EQ(worker->initialize(), SL_STATUS_OK);
        }

        void TearDown() override
        {
            if (worker) {
                worker->shutdown();
            }
            connector.shutdown();
            recorded.subscriptions.clear();
            worker.reset();
            std::filesystem::remove_all(directory);
            mqtt_reports = nullptr;
            current      = nullptr;
        }

        static void await_update_end()
        {
            const auto deadline = std::chrono::steady_clock::now() + wait_limit;
            while (update_running() && std::chrono::steady_clock::now() < deadline) {
                std::this_thread::yield();
            }
            EXPECT_FALSE(update_running());
        }

        [[noreturn]] void exit_signal_test()
        {
            TearDown();
            EXPECT_TRUE(Mock::VerifyAndClearExpectations(&link));
            // std::exit flushes LLVM profiles but skips the fixture's stack destructor.
            Mock::AllowLeak(&link);
            std::exit(HasFailure() ? 1 : 0);
        }

        void expect_info(uint8_t series)
        {
            EXPECT_CALL(link, info(_, _))
              .WillOnce([series](zwapi_chip_data_t &chip, zwapi_protocol_version_information_t &) {
                  chip.chip_type = series;
                  return SL_STATUS_OK;
              })
              .RetiresOnSaturation();
        }

        void prepare_image()
        {
            EXPECT_CALL(*boot, is_gbl_image(image)).WillOnce(Return(true));
            expect_info(supported_series);
        }

        void application_started()
        {
            // SOF, length, request type, SERIAL_API_STARTED, XOR checksum.
            constexpr uint8_t started[] {0x01, 0x03, 0x00, 0x0a, 0xf6};
            EXPECT_CALL(link, read(_, _, _)).WillOnce([started](uint8_t *buffer, size_t, uint32_t) {
                std::copy(std::begin(started), std::end(started), buffer);
                return static_cast<int>(std::size(started));
            });
            constexpr uint8_t ack = 0x06;
            EXPECT_CALL(link, write(_, sizeof(ack))).WillOnce([ack](const uint8_t *data, size_t) {
                EXPECT_EQ(*data, ack);
                return SL_STATUS_OK;
            });
        }

        void start(std::string name = image_name)
        {
            const auto payload = json {{"image_name", std::move(name)}}.dump();
            recorded.subscriptions.at("OTW/Start")("ignored", payload);
        }

        void flush_completed(bool sessions_remained)
        {
            using payload     = zwave_command_class::component_connector_tx_queue_flush_complete_payload_t;
            const auto report = connector.fire_event_async(static_cast<uint32_t>(event::COMPONENT_CONNECTOR_TX_QUEUE_FLUSH_COMPLETE), payload {sessions_remained});
            EXPECT_EQ(report.wait_for(wait_limit), std::future_status::ready);
        }
};

// An OTA session takes priority over network activity and leaves both gates untouched.
TEST_F(Coordinator, ActiveOtaTakesPriority)
{
    active_ota   = true;
    network_busy = true;

    start();

    ASSERT_TRUE(recorded.await("start:ota_in_progress"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("start:ota_in_progress"));
}

// A busy network is rejected before validating the image or changing either gate.
TEST_F(Coordinator, BusyNetworkRefused)
{
    network_busy = true;

    start();

    ASSERT_TRUE(recorded.await("start:network_busy"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("start:network_busy"));
}

// A pending OTA start that reached dispatch during staging is caught at the fence.
TEST_F(Coordinator, OtaActivityAtFenceRefused)
{
    ota_at_fence = true;
    prepare_image();

    start();

    ASSERT_TRUE(recorded.await("start:ota_in_progress"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "filter:off", "start:ota_in_progress"));
}

// A factory-reset or network operation admitted before the filter won the dispatch lock cannot overlap the flash.
TEST_F(Coordinator, NetworkActivityAtFenceRefused)
{
    busy_at_fence = true;
    prepare_image();

    start();

    ASSERT_TRUE(recorded.await("start:network_busy"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "filter:off", "start:network_busy"));
}

// A busy dispatch yields the connector and can be retried before admitting the update.
TEST_F(Coordinator, RetriesBusyMqttFilter)
{
    retry_filter  = true;
    busy_at_fence = true;  // Refuse at the next gate so the test stops before TX.
    prepare_image();

    start();

    ASSERT_TRUE(recorded.await("start:network_busy"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:busy", "filter:on", "filter:off", "start:network_busy"));
}

// A slow OTA query cannot strand the worker during shutdown.
TEST_F(Coordinator, ShutdownWhileAwaitingOtaQuery)
{
    std::promise<void> release;
    ota_query_release = release.get_future();

    start();
    const bool query_started = recorded.await("ota:query");
    auto shutdown            = std::async(std::launch::async, [&] { return worker->shutdown(); });
    const auto status        = shutdown.wait_for(wait_limit);
    // Release the mocked connector before checking so the fixture can always join both workers.
    release.set_value();

    EXPECT_TRUE(query_started);
    EXPECT_EQ(status, std::future_status::ready);
    EXPECT_EQ(shutdown.get(), 0);
    EXPECT_THAT(recorded.snapshot(), ElementsAre("ota:query"));
}

// A second MQTT Start receives a busy report while the first still owns prechecks.
TEST_F(Coordinator, PendingPrechecksReplyBusyWithoutReplacingFirstRequest)
{
    // Hold the first request before the MQTT fence; its own outcome remains an OTA refusal.
    active_ota = true;
    std::promise<void> release;
    ota_query_release = release.get_future().share();
    start();
    const bool query_started = recorded.await("ota:query");
    if (query_started) {
        // The second validated MQTT command must reply immediately without queuing work.
        start();
        EXPECT_THAT(recorded.snapshot(), ElementsAre("ota:query", "start:already_running"));
    }
    // Always release the connector before asserting, so a failed test can tear down.
    release.set_value();
    ASSERT_TRUE(query_started);
    ASSERT_TRUE(recorded.await("start:ota_in_progress"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("ota:query", "start:already_running", "start:ota_in_progress"));
}

// A valid image name absent from the separate OTW store returns image_not_found.
TEST_F(Coordinator, MissingImageRefused)
{
    start("missing.gbl");

    ASSERT_TRUE(recorded.await("start:image_not_found"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("start:image_not_found"));
}

// If the active OTA query fails, admission cannot establish that a flash is safe.
TEST_F(Coordinator, FailedOtaQueryRefusesStart)
{
    ota_status = SL_STATUS_FAIL;

    start();

    ASSERT_TRUE(recorded.await("start:network_busy"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("start:network_busy"));
}

// A failed filter request cannot be followed by TX or serial operations.
TEST_F(Coordinator, FailedFilterRefusesStart)
{
    filter_status = SL_STATUS_FAIL;
    prepare_image();

    start();

    ASSERT_TRUE(recorded.await("start:network_busy"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("start:network_busy"));
}

// A file that the OTW store would exclude cannot be passed to the session.
TEST_F(Coordinator, SymlinkRefused)
{
    std::filesystem::create_symlink(directory / image_name, directory / "linked.gbl");

    start("linked.gbl");

    ASSERT_TRUE(recorded.await("start:invalid_image"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("start:invalid_image"));
}

// A bad GBL header does not trigger either gate.
TEST_F(Coordinator, InvalidGblRefused)
{
    EXPECT_CALL(*boot, is_gbl_image(image)).WillOnce(Return(false));

    start();

    ASSERT_TRUE(recorded.await("start:invalid_image"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("start:invalid_image"));
}

// A 500-series NCP is rejected before changing traffic or requesting a flush.
TEST_F(Coordinator, UnsupportedNcpRefused)
{
    EXPECT_CALL(*boot, is_gbl_image(image)).WillOnce(Return(true));
    expect_info(unsupported_series);

    start();

    ASSERT_TRUE(recorded.await("start:not_supported"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("start:not_supported"));
}

// A link failure during prechecks is distinct from an invalid GBL or unsupported chip.
TEST_F(Coordinator, AdmissionInfoFailureReported)
{
    EXPECT_CALL(*boot, is_gbl_image(image)).WillOnce(Return(true));
    EXPECT_CALL(link, info(_, _)).WillOnce(Return(SL_STATUS_FAIL));

    start();

    ASSERT_TRUE(recorded.await("start:serial_error"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("start:serial_error"));
}

// TX dispatch is separate from the worker completion, and an incomplete flush still allows a successful update.
TEST_F(Coordinator, WaitsForTxThenReconnectsAndReopensInOrder)
{
    prepare_image();
    std::thread::id serial_owner;
    EXPECT_CALL(link, enter_bootloader()).WillOnce([&] {
        EXPECT_TRUE(tx_report_dispatched);
        serial_owner = std::this_thread::get_id();
        recorded.add("serial:enter");
        return SL_STATUS_OK;
    });
    EXPECT_CALL(*boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {}));
    EXPECT_CALL(*boot, upload(image, _)).WillOnce([](const auto &bytes, const auto &progress) {
        progress(bytes.size(), bytes.size());
        return gecko_btl::result {};
    });
    EXPECT_CALL(*boot, run()).WillOnce(Return(gecko_btl::result {}));
    application_started();
    EXPECT_CALL(link, reconnect()).WillOnce([&] {
        EXPECT_EQ(std::this_thread::get_id(), serial_owner);
        recorded.add("serial:reconnect");
        return SL_STATUS_OK;
    });
    expect_info(supported_series);

    start();
    ASSERT_TRUE(recorded.await("tx:request"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request"));
    // A callback reaching the coordinator directly receives a busy reply.
    start();
    flush_completed(true);

    ASSERT_TRUE(recorded.await("filter:off"));
    EXPECT_THAT(
      recorded.snapshot(),
      ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request", "start:already_running", "entering_bootloader", "serial:enter", "uploading", "starting_application", "resuming_zwave_api", "serial:reconnect", "network:refresh", "tx:open", "done:success", "filter:off"));
}

// A rejected flush request produces a terminal report and reopens MQTT without touching serial.
TEST_F(Coordinator, FlushDispatchFailureReopensMqtt)
{
    prepare_image();
    flush_status = SL_STATUS_FAIL;

    start();

    ASSERT_TRUE(recorded.await("filter:off"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request", "done:resume_failed", "filter:off"));
}

// A failed entry still reconnects and restores network operation while keeping the original reason.
TEST_F(Coordinator, FailedSessionRestoresNetworkAndTraffic)
{
    prepare_image();
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_FAIL));
    EXPECT_CALL(link, reconnect()).WillOnce(Return(SL_STATUS_OK));
    expect_info(supported_series);

    start();
    ASSERT_TRUE(recorded.await("tx:request"));
    flush_completed(false);

    ASSERT_TRUE(recorded.await("filter:off"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request", "entering_bootloader", "resuming_zwave_api", "network:refresh", "tx:open", "done:serial_error", "filter:off"));
}

// Reporting a refresh error follows the TX reopen even when the flash itself succeeded.
TEST_F(Coordinator, FailedNetworkRefreshStillReopensTx)
{
    refresh_failed = true;
    prepare_image();
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(*boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {}));
    EXPECT_CALL(*boot, upload(image, _)).WillOnce(Return(gecko_btl::result {}));
    EXPECT_CALL(*boot, run()).WillOnce(Return(gecko_btl::result {}));
    application_started();
    EXPECT_CALL(link, reconnect()).WillOnce(Return(SL_STATUS_OK));
    expect_info(supported_series);

    start();
    ASSERT_TRUE(recorded.await("tx:request"));
    flush_completed(false);

    ASSERT_TRUE(recorded.await("filter:off"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request", "entering_bootloader", "starting_application", "resuming_zwave_api", "network:refresh", "tx:open", "done:resume_failed", "filter:off"));
}

// Failure to refresh the network leaves the original session error available to the client.
TEST_F(Coordinator, FailedNetworkRefreshPreservesSessionError)
{
    refresh_failed = true;
    InSequence order;
    prepare_image();
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_FAIL));
    EXPECT_CALL(link, reconnect()).WillOnce(Return(SL_STATUS_OK));
    // The last snapshot is unavailable if the newly opened connection has no versions.
    EXPECT_CALL(link, info(_, _)).WillOnce(Return(SL_STATUS_FAIL)).RetiresOnSaturation();

    start();
    ASSERT_TRUE(recorded.await("tx:request"));
    flush_completed(false);

    ASSERT_TRUE(recorded.await("filter:off"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request", "entering_bootloader", "resuming_zwave_api", "network:refresh", "tx:open", "done:serial_error", "filter:off"));
    EXPECT_FALSE(worker->info());
}

// When the session succeeded, a failed reconnect reports resume_failed before connection loss.
TEST_F(Coordinator, FailedReconnectPublishesBeforeConnectionLoss)
{
    prepare_image();
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(*boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {}));
    EXPECT_CALL(*boot, upload(image, _)).WillOnce(Return(gecko_btl::result {}));
    EXPECT_CALL(*boot, run()).WillOnce(Return(gecko_btl::result {}));
    application_started();
    EXPECT_CALL(link, reconnect()).WillOnce(Return(SL_STATUS_FAIL));

    start();
    ASSERT_TRUE(recorded.await("tx:request"));
    flush_completed(false);

    ASSERT_TRUE(recorded.await("connection:lost"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request", "entering_bootloader", "starting_application", "resuming_zwave_api", "done:resume_failed", "connection:lost"));
    EXPECT_FALSE(worker->info());
}

// A failed reconnect preserves the original transfer failure and observed bootloader state.
TEST_F(Coordinator, FailedReconnectPreservesOriginalBootloaderFailure)
{
    prepare_image();
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(*boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {}));
    EXPECT_CALL(*boot, upload(image, _)).WillOnce(Return(gecko_btl::result {gecko_btl::result_status::stuck_in_bootloader}));
    EXPECT_CALL(link, reconnect()).WillOnce(Return(SL_STATUS_FAIL));

    start();
    ASSERT_TRUE(recorded.await("tx:request"));
    flush_completed(false);

    ASSERT_TRUE(recorded.await("connection:lost"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request", "entering_bootloader", "resuming_zwave_api", "done:stuck_in_bootloader:bootloader", "connection:lost"));
}

// Shutdown can interrupt the wait for a missing TX report without starting a flash.
TEST_F(Coordinator, ShutdownWhileAwaitingTxCompletion)
{
    prepare_image();

    start();
    ASSERT_TRUE(recorded.await("tx:request"));
    ASSERT_EQ(worker->shutdown(), 0);

    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request"));
}

// Shutdown can also interrupt the connector request before the TX worker sees it.
TEST_F(Coordinator, ShutdownWhileAwaitingTxDispatch)
{
    prepare_image();
    std::promise<void> release;
    tx_dispatch_release = release.get_future();

    start();
    const bool dispatched = recorded.await("tx:request");
    auto shutdown         = std::async(std::launch::async, [&] { return worker->shutdown(); });
    const auto status     = shutdown.wait_for(wait_limit);
    release.set_value();

    EXPECT_TRUE(dispatched);
    EXPECT_EQ(status, std::future_status::ready);
    EXPECT_EQ(shutdown.get(), 0);
    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request"));
}

// The MQTT callback remains live during teardown but cannot submit new work.
TEST_F(Coordinator, ShutdownDoesNotAdmitNewStarts)
{
    ASSERT_EQ(worker->shutdown(), 0);

    start();

    EXPECT_THAT(recorded.snapshot(), IsEmpty());
}

// A report received while idle must never satisfy a subsequent flush request.
TEST_F(Coordinator, IgnoresIdleTxCompletion)
{
    prepare_image();
    flush_completed(false);

    start();
    ASSERT_TRUE(recorded.await("tx:request"));
    ASSERT_EQ(worker->shutdown(), 0);

    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request"));
}

// A flush report dispatched after destruction cannot reach released coordinator state.
TEST_F(Coordinator, TxCompletionAfterDestructionIsSafe)
{
    ASSERT_EQ(worker->shutdown(), 0);
    recorded.subscriptions.clear();
    worker.reset();

    flush_completed(false);

    EXPECT_THAT(recorded.snapshot(), IsEmpty());
}

// A stopped bootloader operation abandons the update and skips reconnect and completion.
TEST_F(Coordinator, StoppedSessionAbandonsUpdate)
{
    prepare_image();
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(*boot, wait_for_menu()).WillOnce([&] {
        recorded.add("session:stopped");
        return gecko_btl::result {gecko_btl::result_status::stopped};
    });

    start();
    ASSERT_TRUE(recorded.await("tx:request"));
    flush_completed(false);
    ASSERT_TRUE(recorded.await("session:stopped"));
    ASSERT_EQ(worker->shutdown(), 0);

    EXPECT_THAT(recorded.snapshot(), ElementsAre("filter:on", "start:accepted", "suspending_zwave_api", "tx:request", "entering_bootloader", "session:stopped"));
}

// D1: initialization does not arm the deadline; worker startup establishes time zero.
TEST_F(Coordinator, AutoTimerStartsWithWorkerAndFiresOnce)
{
    automatic_worker(directory / "missing.gbl");
    EXPECT_THAT(recorded.snapshot(), IsEmpty());
    worker->start();
    ASSERT_TRUE(recorded.await("clock:read"));
    network_busy    = true;
    elapsed_seconds = 19;  // One second before the configured deadline.
    start();               // Worker checkpoint proves the deadline has been checked without firing.
    ASSERT_TRUE(recorded.await("start:network_busy"));
    EXPECT_THAT(recorded.snapshot(), Not(Contains("done:invalid_image")));
    network_busy    = false;
    elapsed_seconds = 20;  // Default configured delay, no wall clock sleep.
    ASSERT_TRUE(recorded.await("done:invalid_image"));
    worker->shutdown();
    const auto events = recorded.snapshot();
    EXPECT_EQ(std::count(events.begin(), events.end(), "done:invalid_image"), 1);  // A refusal consumes the one shot.
}
// D1: disabled automatic updates do not consult the timer or attempt the image.
TEST_F(Coordinator, AutoDisabledDoesNothing)
{
    automatic_worker(directory / "missing.gbl", std::chrono::seconds(0), false);
    network_busy = true;
    worker->start();
    start();  // Synchronize with a real worker request instead of sleeping.
    ASSERT_TRUE(recorded.await("start:network_busy"));
    EXPECT_THAT(recorded.snapshot(), ElementsAre("start:network_busy"));
}
// D5: auto admission refusals use Progress rather than the manual Start reply.
TEST_F(Coordinator, AutoOtaRefusalDoesNotSuspend)
{
    automatic_worker(directory / image_name, std::chrono::seconds(0));
    active_ota = true;
    worker->start();
    ASSERT_TRUE(recorded.await("done:ota_in_progress"));
    worker->shutdown();
    EXPECT_THAT(recorded.snapshot(), Contains("done:ota_in_progress"));
    EXPECT_THAT(recorded.snapshot(), Not(Contains("filter:on")));
}
// An enabled empty host path fails admission without stopping normal operation.
TEST_F(Coordinator, AutoEmptyPathRefused)
{
    automatic_worker({}, std::chrono::seconds(0));
    worker->start();
    ASSERT_TRUE(recorded.await("done:invalid_image"));
    worker->shutdown();
    EXPECT_FALSE(threading::threading::is_kill_switch_activated());
}
// Host paths bypass the cache filename rule and use the same session/reconnect path.
TEST_F(Coordinator, AutoHostImageUsesSession)
{
    automatic_worker(directory / image_name, std::chrono::seconds(0));
    prepare_image();
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(*boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {gecko_btl::result_status::success}));
    EXPECT_CALL(*boot, upload(_, _)).WillOnce(Return(gecko_btl::result {gecko_btl::result_status::file_error, 0x18, "file error 0x18"}));  // Same-image bootloader rejection.
    EXPECT_CALL(*boot, run()).WillOnce(Return(gecko_btl::result {gecko_btl::result_status::success}));
    application_started();
    EXPECT_CALL(link, reconnect()).WillOnce(Return(SL_STATUS_OK));
    expect_info(supported_series);
    worker->start();
    ASSERT_TRUE(recorded.await("tx:request"));
    flush_completed(false);
    ASSERT_TRUE(recorded.await("done:image_rejected"));
    ASSERT_TRUE(recorded.await("filter:off"));
    EXPECT_THAT(recorded.snapshot(), Not(Contains("start:accepted")));
}
// D5: a timer elapsed during a manual update is refused once before its final outcome.
TEST_F(Coordinator, AutoExpiryDuringManualIsNotReplayed)
{
    automatic_worker(directory / "missing.gbl");
    prepare_image();
    EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(*boot, wait_for_menu()).WillOnce([this] {
        elapsed_seconds = 20;  // Expire the default delay while the manual session owns admission.
        return gecko_btl::result {gecko_btl::result_status::no_menu};
    });
    EXPECT_CALL(link, reconnect()).WillOnce(Return(SL_STATUS_OK));
    expect_info(supported_series);
    worker->start();
    ASSERT_TRUE(recorded.await("clock:read"));
    start();
    ASSERT_TRUE(recorded.await("tx:request"));
    flush_completed(false);
    ASSERT_TRUE(recorded.await("filter:off"));
    worker->shutdown();
    const auto events    = recorded.snapshot();
    const auto automatic = std::find(events.begin(), events.end(), "done:already_running");
    const auto manual    = std::find(events.begin(), events.end(), "done:no_bootloader");
    ASSERT_NE(automatic, events.end());
    ASSERT_NE(manual, events.end());
    EXPECT_LT(automatic, manual);
    EXPECT_EQ(std::count(events.begin(), events.end(), "done:already_running"), 1);  // Consumed without retry.
    EXPECT_THAT(events, Not(Contains("done:invalid_image")));
}
// A stop requested before worker startup suppresses even an immediately due auto attempt.
TEST_F(Coordinator, StopSuppressesAutomaticUpdate)
{
    automatic_worker(directory / "missing.gbl", std::chrono::seconds(0));
    worker->shutdown();
    EXPECT_THAT(recorded.snapshot(), IsEmpty());
}

// An auto network refusal consumes the timer while the worker continues serving requests.
TEST_F(Coordinator, AutoNetworkBusyIsNotRetried)
{
    automatic_worker(directory / image_name, std::chrono::seconds(0));
    network_busy = true;
    worker->start();
    ASSERT_TRUE(recorded.await("done:network_busy"));
    // Later manual work proves the worker stays live beyond the consumed deadline.
    elapsed_seconds = 100;  // Well past the zero-second auto deadline.
    start();
    ASSERT_TRUE(recorded.await("start:network_busy"));
    worker->shutdown();
    const auto events = recorded.snapshot();
    EXPECT_EQ(std::count(events.begin(), events.end(), "done:network_busy"), 1);
    EXPECT_THAT(events, Not(Contains("filter:on")));
}

// D23: either first signal permits the actual manual entry point to finish recovery.
TEST_F(Coordinator, FirstSignalFinishesAdmittedUpdate)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    for (const int signal: {SIGINT, SIGTERM}) {
        EXPECT_EXIT(
          {
              if (setup_stop_signals() != SL_STATUS_OK)
                  _exit(1);
              prepare_image();
              EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
              EXPECT_CALL(*boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {gecko_btl::result_status::no_menu}));
              EXPECT_CALL(link, reconnect()).WillOnce(Return(SL_STATUS_OK));
              expect_info(supported_series);
              start();
              if (!recorded.await("tx:request"))
                  _exit(1);
              raise(signal);
              poll_stop_signals();
              EXPECT_FALSE(threading::threading::is_kill_switch_activated());
              EXPECT_TRUE(update_running());
              flush_completed(false);
              if (!recorded.await("filter:off"))
                  _exit(1);
              worker->shutdown();
              poll_stop_signals();
              EXPECT_TRUE(threading::threading::is_kill_switch_activated());
              EXPECT_FALSE(update_running());
              EXPECT_THAT(recorded.snapshot(), Contains("done:no_bootloader"));
              exit_signal_test();
          },
          ExitedWithCode(0),
          "");
    }
}
// D23: a second real signal stops the admitted session before reconnect without a main poll.
TEST_F(Coordinator, SecondSignalAbandonsAdmittedUpdate)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    for (const int signal: {SIGINT, SIGTERM}) {
        EXPECT_EXIT(
          {
              if (setup_stop_signals() != SL_STATUS_OK)
                  _exit(1);
              prepare_image();
              EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
              EXPECT_CALL(*boot, wait_for_menu()).WillOnce([&] {
                  raise(signal);
                  raise(signal == SIGINT ? SIGTERM : SIGINT);
                  recorded.add("signals:sent");
                  return gecko_btl::result {gecko_btl::result_status::no_menu};
              });
              start();
              if (!recorded.await("tx:request"))
                  _exit(1);
              flush_completed(false);
              if (!recorded.await("signals:sent"))
                  _exit(1);
              // Prove forced state ends work before local shutdown.
              await_update_end();
              EXPECT_THAT(recorded.snapshot(), Not(Contains(StartsWith("done:"))));
              EXPECT_THAT(recorded.snapshot(), Not(Contains("resuming_zwave_api")));
              exit_signal_test();
          },
          ExitedWithCode(0),
          "");
    }
}
// A signal during admission preparation wins the atomic stop/admission transition.
TEST_F(Coordinator, SignalDuringPreparationPreventsAdmission)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
      {
          if (setup_stop_signals() != SL_STATUS_OK)
              _exit(1);
          EXPECT_CALL(*boot, is_gbl_image(image)).WillOnce([this](const auto &) {
              raise(SIGTERM);
              recorded.add("preparation:signal");
              return true;
          });
          // prepare() reads cached chip data, then observes the stop callback.
          expect_info(supported_series);
          start();
          if (!recorded.await("preparation:signal"))
              _exit(1);
          worker->shutdown();
          EXPECT_FALSE(update_running());
          EXPECT_FALSE(try_begin_update());
          exit_signal_test();
      },
      ExitedWithCode(0),
      "");
}
// A failed activity check after fencing MQTT reopens dispatch and accepts another request.
TEST_F(Coordinator, ExceptionAfterFenceReopensDispatchAndWorkerContinues)
{
    // Inject on the second activity check, after the filter has taken effect.
    fail_after_fence = true;
    prepare_image();
    start();
    ASSERT_TRUE(recorded.await("filter:off"));
    EXPECT_FALSE(update_running());
    EXPECT_FALSE(threading::threading::is_kill_switch_activated());

    // A refusal needs no bootloader and proves pending ownership and the worker were released.
    active_ota = true;
    start();
    ASSERT_TRUE(recorded.await("start:ota_in_progress"));
    EXPECT_THAT(recorded.snapshot(), Not(Contains("tx:request")));
}

// A throwing refusal reply cannot release the reservation owned by its queued successor.
TEST_F(Coordinator, ThrowingReplyPreservesSuccessorReservation)
{
    active_ota = true;
    std::promise<void> release_query;
    const auto query_gate = release_query.get_future().share();
    worker->request_start(image_name, [this, query_gate](admission_status status) {
        EXPECT_EQ(status, admission_status::ota_in_progress);
        // The prior reservation is released before invoking this reply. Queue
        // its successor, then throw while that successor owns the reservation.
        ota_query_release = query_gate;
        worker->request_start(image_name, [this](admission_status next) {
            EXPECT_EQ(next, admission_status::ota_in_progress);
            // This sentinel must run after any incorrectly accepted third request.
            worker->request_start(image_name, [this](admission_status) { recorded.add("reservation:sentinel"); });
        });
        throw std::runtime_error("Refusal reply failed after queuing successor");
    });
    const bool successor_blocked = recorded.await("ota:query");
    EXPECT_TRUE(successor_blocked);
    if (successor_blocked) {
        // While the successor is blocked, another Start must remain refused.
        worker->request_start(image_name, [this](admission_status status) {
            EXPECT_EQ(status, admission_status::already_running);
            recorded.add("reservation:busy");
        });
        EXPECT_THAT(recorded.snapshot(), Contains("reservation:busy"));
    }
    release_query.set_value();
    ASSERT_TRUE(recorded.await("reservation:sentinel"));
    EXPECT_THAT(recorded.snapshot(), Contains("reservation:busy"));
}

// Failed MQTT recovery escalates to process shutdown instead of leaving dispatch fenced.
TEST_F(Coordinator, ExceptionDuringFilterRecoveryStartsShutdown)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
      {
          // Both the fenced activity check and its recovery fail independently.
          fail_after_fence  = true;
          filter_off_throws = true;
          prepare_image();
          start();
          if (!recorded.await("filter:off")) {
              _exit(1);
          }
          // Observe the process-wide outcome before asking the worker to stop.
          const auto deadline = std::chrono::steady_clock::now() + wait_limit;
          while (!threading::threading::is_kill_switch_activated() && std::chrono::steady_clock::now() < deadline) {
              std::this_thread::yield();
          }
          EXPECT_TRUE(threading::threading::is_kill_switch_activated());
          EXPECT_FALSE(update_running());
          exit_signal_test();
      },
      ExitedWithCode(0),
      "");
}

// An admitted exception initiates shutdown even when no stop signal preceded it.
TEST_F(Coordinator, AdmittedExceptionWithoutSignalStartsShutdown)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
      {
          // TX has been fenced when reconnect throws, so traffic must stay closed.
          prepare_image();
          EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
          EXPECT_CALL(*boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {gecko_btl::result_status::no_menu}));
          EXPECT_CALL(link, reconnect()).WillOnce([]() -> sl_status_t { throw std::runtime_error("reconnect failed unexpectedly"); });
          start();
          if (!recorded.await("tx:request")) {
              _exit(1);
          }
          flush_completed(false);
          await_update_end();
          EXPECT_TRUE(threading::threading::is_kill_switch_activated());
          EXPECT_THAT(recorded.snapshot(), Not(Contains("filter:off")));
          EXPECT_THAT(recorded.snapshot(), Not(Contains("tx:open")));
          exit_signal_test();
      },
      ExitedWithCode(0),
      "");
}

// An exception after admission releases signal ownership so deferred shutdown cannot hang.
TEST_F(Coordinator, AdmittedExceptionReleasesDeferredStop)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
      {
          if (setup_stop_signals() != SL_STATUS_OK) {
              _exit(1);
          }
          prepare_image();
          EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
          EXPECT_CALL(*boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {gecko_btl::result_status::no_menu}));
          EXPECT_CALL(link, reconnect()).WillOnce([this]() -> sl_status_t {
              recorded.add("reconnect:throws");
              throw std::runtime_error("reconnect failed unexpectedly");
          });
          start();
          if (!recorded.await("tx:request")) {
              _exit(1);
          }
          raise(SIGINT);
          flush_completed(false);
          if (!recorded.await("reconnect:throws")) {
              _exit(1);
          }
          await_update_end();
          poll_stop_signals();
          EXPECT_TRUE(threading::threading::is_kill_switch_activated());
          exit_signal_test();
      },
      ExitedWithCode(0),
      "");
}

// D23: a forced stop during reconnect suppresses the remaining recovery and report.
TEST_F(Coordinator, SecondSignalDuringReconnectStopsRemainingRecovery)
{
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
      {
          if (setup_stop_signals() != SL_STATUS_OK) {
              _exit(1);
          }
          prepare_image();
          EXPECT_CALL(link, enter_bootloader()).WillOnce(Return(SL_STATUS_OK));
          EXPECT_CALL(*boot, wait_for_menu()).WillOnce(Return(gecko_btl::result {gecko_btl::result_status::no_menu}));
          EXPECT_CALL(link, reconnect()).WillOnce([this] {
              raise(SIGTERM);
              recorded.add("reconnect:signal");
              return SL_STATUS_OK;
          });
          start();
          if (!recorded.await("tx:request")) {
              _exit(1);
          }

          // Defer the first signal while TX is paused, then deliver the second in reconnect.
          raise(SIGINT);
          flush_completed(false);
          if (!recorded.await("reconnect:signal")) {
              _exit(1);
          }
          await_update_end();
          EXPECT_THAT(recorded.snapshot(), Not(Contains("network:refresh")));
          EXPECT_THAT(recorded.snapshot(), Not(Contains(StartsWith("done:"))));
          exit_signal_test();
      },
      ExitedWithCode(0),
      "");
}
