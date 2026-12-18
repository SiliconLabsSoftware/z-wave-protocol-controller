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

#include "otw_image_store.hpp"
#include "otw_mqtt_api.hpp"
#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <thread>

using namespace otw;
using nlohmann::json;
namespace
{
    using Callback = std::function<void(const std::string &, const std::string &)>;
    std::map<std::string, Callback> subscriptions;
    json last_report;
    std::string last_topic;
    constexpr size_t limit = 4;  // Small upload cap makes boundary tests inexpensive.
}  // namespace
namespace zwave_command_class
{
    MqttApiBase::MqttApiBase() = default;
    void MqttApiBase::subscribe_topic(std::string_view topic, const Callback &callback, bool add_base_topic)
    {
        EXPECT_TRUE(add_base_topic);
        subscriptions[std::string(topic)] = callback;
    }
    void MqttApiBase::publish_report(std::string_view topic, const std::string &payload, bool retain, bool add_base_topic)
    {
        EXPECT_TRUE(add_base_topic);
        EXPECT_FALSE(retain);
        last_topic  = topic;
        last_report = json::parse(payload);
    }
}  // namespace zwave_command_class
class update_requests_fake : public update_requests
{
    public:
        std::optional<ncp_info> snapshot;
        std::string requested_name;
        std::function<void(admission_status)> reply;
        std::optional<ncp_info> info() override
        {
            return snapshot;
        }
        void request_start(std::string name, std::function<void(admission_status)> callback) override
        {
            requested_name = std::move(name);
            reply          = std::move(callback);
        }
};
class Images : public testing::Test
{
    protected:
        std::filesystem::path directory;
        update_requests_fake default_worker;
        void SetUp() override
        {
            auto pattern = (std::filesystem::temp_directory_path() / "otw-images-XXXXXX").string();
            ASSERT_NE(mkdtemp(pattern.data()), nullptr);
            directory = pattern;
            subscriptions.clear();
            last_report = {};
            last_topic.clear();
        }
        void TearDown() override
        {
            subscriptions.clear();
            std::filesystem::remove_all(directory);
        }
        static void request(OTWMqttApi &api, const std::string &command, const std::string &payload)
        {
            api.setup_mqtt_api();
            ASSERT_EQ(subscriptions.size(), 5U);  // Image and update commands are registered.
            subscriptions.at("OTW/" + command)("ignored", payload);
            EXPECT_EQ(last_topic, "OTW/" + command + "/Report");
        }
};
// Store, list and remove operate in the explicitly selected independent cache.
TEST_F(Images, StoreRoundTrip)
{
    filesystem_image_store store(directory, limit);
    EXPECT_EQ(store.max_image_size(), limit);
    ASSERT_EQ(store.store("firmware.gbl", {1, 2}), image_status::success);
    std::ifstream file(directory / "firmware.gbl", std::ios::binary);
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(file), {}), std::string("\1\2", 2));  // Exact two uploaded bytes.
    EXPECT_EQ(store.list(), std::vector<std::string> {"firmware.gbl"});
    EXPECT_EQ(store.remove("firmware.gbl"), image_status::success);
    EXPECT_EQ(store.remove("firmware.gbl"), image_status::image_not_found);
}
// Names cannot escape the cache or be truncated by filesystem NUL handling.
TEST_F(Images, InvalidNamesRejected)
{
    filesystem_image_store store(directory, limit);
    for (const auto &name: std::vector<std::string> {"", ".gbl", "../x.gbl", "a/b.gbl", "a\\b.gbl", "x.GBL", std::string("a\0.gbl", 6)}) {
        EXPECT_EQ(store.store(name, {}), image_status::invalid_image_name);
        EXPECT_EQ(store.remove(name), image_status::invalid_image_name);
    }
}
// Size rejection preserves a previous upload at the same name.
TEST_F(Images, SizeCapPreservesPreviousImage)
{
    filesystem_image_store store(directory, limit);
    ASSERT_EQ(store.store("x.gbl", {1}), image_status::success);
    EXPECT_EQ(store.store("x.gbl", std::vector<uint8_t>(limit + 1)), image_status::image_too_large);
    std::ifstream previous(directory / "x.gbl", std::ios::binary);
    EXPECT_EQ(std::string(std::istreambuf_iterator<char>(previous), {}), std::string("\1", 1));  // Previous byte survives exactly.
    EXPECT_EQ(std::filesystem::file_size(directory / "x.gbl"), 1U);                              // Previous one-byte image survives.
}
// Only regular valid GBL filenames appear, excluding symlinks and temporary files.
TEST_F(Images, ListFiltersNonImages)
{
    filesystem_image_store store(directory, limit);
    ASSERT_EQ(store.store("valid.gbl", {1}), image_status::success);
    std::ofstream(directory / "other.bin");
    std::filesystem::create_directory(directory / "folder.gbl");
    std::filesystem::create_symlink(directory / "valid.gbl", directory / "link.gbl");
    EXPECT_EQ(store.list(), std::vector<std::string> {"valid.gbl"});
    EXPECT_EQ(store.remove("folder.gbl"), image_status::image_not_found);
    EXPECT_EQ(store.remove("link.gbl"), image_status::image_not_found);
}
// Atomic replacement does not follow a destination symlink.
TEST_F(Images, SaveReplacesSymlinkWithoutWritingTarget)
{
    filesystem_image_store store(directory, limit);
    std::ofstream(directory / "target") << "original";
    std::filesystem::create_symlink(directory / "target", directory / "x.gbl");
    EXPECT_EQ(store.store("x.gbl", {1}), image_status::success);
    EXPECT_EQ(std::filesystem::file_size(directory / "target"), std::string("original").size());
    EXPECT_FALSE(std::filesystem::is_symlink(directory / "x.gbl"));
}
// Independent temporary names allow simultaneous uploads and repeated replacement.
TEST_F(Images, ConcurrentUploadsDoNotCollide)
{
    filesystem_image_store store(directory, limit);
    std::thread first([&] { EXPECT_EQ(store.store("x.gbl", {1}), image_status::success); });
    std::thread second([&] { EXPECT_EQ(store.store("x.gbl", {2, 2}), image_status::success); });
    first.join();
    second.join();
    // The winner must publish a complete image from exactly one writer.
    std::ifstream final_file(directory / "x.gbl", std::ios::binary);
    const std::string contents(std::istreambuf_iterator<char>(final_file), {});
    EXPECT_TRUE(contents == std::string("\1", 1) || contents == std::string("\2\2", 2));
    EXPECT_EQ(store.list(), std::vector<std::string> {"x.gbl"});
}
// Rename failure leaves no temporary files and preserves the existing directory.
TEST_F(Images, RenameFailureCleansTemporaryFile)
{
    filesystem_image_store store(directory, limit);
    std::filesystem::create_directory(directory / "x.gbl");
    EXPECT_EQ(store.store("x.gbl", {1}), image_status::write_failed);
    EXPECT_TRUE(std::filesystem::is_directory(directory / "x.gbl"));
    EXPECT_EQ(std::distance(std::filesystem::directory_iterator(directory), std::filesystem::directory_iterator()), 1);  // Only original directory remains.
}
// Filesystem errors are returned without throwing from MQTT callbacks.
TEST_F(Images, UnusableCacheFailsGracefully)
{
    auto path = directory / "file";
    std::ofstream(path) << "not a directory";
    filesystem_image_store store(path, limit);
    EXPECT_EQ(store.store("x.gbl", {1}), image_status::write_failed);
    EXPECT_TRUE(store.list().empty());
}
// Valid requests reach the store through the registered normal-namespace callbacks.
TEST_F(Images, MqttRoundTrip)
{
    filesystem_image_store store(directory, limit);
    OTWMqttApi api(store, default_worker);
    request(api, "UploadImage", R"({"image_name":"x.gbl","data":[0,255]})");
    EXPECT_EQ(last_report, json({{"status", "success"}}));
    // Check both endpoints of the JSON byte range survived conversion and persistence.
    std::ifstream uploaded(directory / "x.gbl", std::ios::binary);
    const std::vector<uint8_t> bytes(std::istreambuf_iterator<char>(uploaded), {});
    EXPECT_EQ(bytes, (std::vector<uint8_t> {0, 255}));
    request(api, "ListImages", "ignored invalid json");
    EXPECT_EQ(last_report, json({{"images", {"x.gbl"}}}));
    request(api, "RemoveImage", R"({"image_name":"x.gbl"})");
    EXPECT_EQ(last_report, json({{"status", "success"}}));
    request(api, "RemoveImage", R"({"image_name":"x.gbl"})");
    EXPECT_EQ(last_report["reason"], "image_not_found");
}
// JSON numbers must be integer bytes; malformed data never creates an image.
TEST_F(Images, MqttRejectsInvalidBytesAndMalformedPayloads)
{
    filesystem_image_store store(directory, limit);
    OTWMqttApi api(store, default_worker);
    for (const auto &data: {"[-1]", "[256]", "[1.0]", "[true]", "[null]", "{}", "null"}) {
        request(api, "UploadImage", std::string(R"({"image_name":"x.gbl","data":)") + data + "}");
        EXPECT_EQ(last_report["reason"], "write_failed");
        EXPECT_TRUE(store.list().empty());
    }
    request(api, "UploadImage", "{");
    EXPECT_EQ(last_report["status"], "fail");
    request(api, "UploadImage", R"({"image_name":"x.gbl"})");
    EXPECT_EQ(last_report["reason"], "write_failed");
}
// Oversized arrays are rejected before creating the binary vector or saving.
TEST_F(Images, MqttCapAndNameValidation)
{
    filesystem_image_store store(directory, limit);
    OTWMqttApi api(store, default_worker);
    request(api, "UploadImage", R"({"image_name":"x.gbl","data":[0,1,2,3,4]})");
    EXPECT_EQ(last_report["reason"], "image_too_large");
    for (const auto &payload: {"{}", "[]", R"({"image_name":false})", R"({"image_name":"../x.gbl","data":[]})"}) {
        request(api, "UploadImage", payload);
        EXPECT_EQ(last_report["reason"], "invalid_image_name");
        request(api, "RemoveImage", payload);
        EXPECT_EQ(last_report["reason"], "invalid_image_name");
    }
    request(api, "RemoveImage", "{");
    EXPECT_EQ(last_report["reason"], "invalid_image_name");
}
class image_store_mock : public image_store
{
    public:
        MOCK_METHOD(image_status, store, (const std::string &, const std::vector<uint8_t> &), (override));
        MOCK_METHOD(std::vector<std::string>, list, (), (override));
        MOCK_METHOD(image_status, remove, (const std::string &), (override));
        MOCK_METHOD(size_t, max_image_size, (), (const, override));
};
// The injected interface rejects excess data without invoking the persistence boundary.
TEST_F(Images, MqttChecksCapacityBeforeCallingStore)
{
    testing::StrictMock<image_store_mock> store;
    OTWMqttApi api(store, default_worker);
    EXPECT_CALL(store, max_image_size()).WillOnce(testing::Return(0));  // Zero cap disables uploads.
    EXPECT_CALL(store, store(testing::_, testing::_)).Times(0);
    request(api, "UploadImage", R"({"image_name":"x.gbl","data":[1]})");
    EXPECT_EQ(last_report["reason"], "image_too_large");
}
// Empty arrays are never accepted as useful firmware uploads.
TEST_F(Images, EmptyUploadIsRejected)
{
    filesystem_image_store store(directory, limit);
    EXPECT_EQ(store.store("x.gbl", {}), image_status::write_failed);
    OTWMqttApi api(store, default_worker);
    request(api, "UploadImage", R"({"image_name":"x.gbl","data":[]})");
    EXPECT_EQ(last_report["reason"], "write_failed");
    EXPECT_TRUE(store.list().empty());
}

// A cache path that is a regular file reports its I/O failure faithfully over MQTT.
TEST_F(Images, RemovalIoFailureReportsWriteFailed)
{
    const auto cache_file = directory / "cache-file";
    std::ofstream(cache_file) << "not a directory";
    filesystem_image_store store(cache_file, limit);
    EXPECT_EQ(store.remove("x.gbl"), image_status::write_failed);
    OTWMqttApi api(store, default_worker);
    request(api, "RemoveImage", R"({"image_name":"x.gbl"})");
    EXPECT_EQ(last_report, json({{"status", "fail"}, {"reason", "write_failed"}}));
}
// Zero capacity prevents persistence of every nonempty upload.
TEST_F(Images, ZeroCapacityDisablesStoreUploads)
{
    filesystem_image_store store(directory, 0);
    EXPECT_EQ(store.store("x.gbl", {1}), image_status::image_too_large);
    EXPECT_TRUE(store.list().empty());
}
// Admission is asynchronous; acceptance is observable before worker progress.
TEST_F(Images, StartAcceptancePrecedesProgress)
{
    filesystem_image_store store(directory, limit);
    update_requests_fake worker;
    OTWMqttApi api(store, worker);
    api.setup_mqtt_api();
    subscriptions.at("OTW/Start")("ignored", R"({"image_name":"firmware.gbl"})");
    // Holding the worker reply proves the MQTT callback returns without waiting.
    EXPECT_EQ(worker.requested_name, "firmware.gbl");
    EXPECT_TRUE(last_topic.empty());
    ASSERT_TRUE(worker.reply);
    worker.reply(admission_status::accepted);
    EXPECT_EQ(last_topic, "OTW/Start/Report");
    EXPECT_EQ(last_report, json({{"status", "success"}}));
    OTWMqttApi::publish_progress(update_state::uploading, 1, 3);  // One of three image bytes: floor to 33%.
    EXPECT_EQ(last_topic, "OTW/Progress/Report");
    EXPECT_EQ(last_report, json({{"state", "uploading"}, {"sent_bytes", 1}, {"total_bytes", 3}, {"percentage", 33}}));
}
// Invalid request shapes and unsafe paths never cross the coordinator boundary.
TEST_F(Images, StartRejectsMalformedAndUnsafeNames)
{
    filesystem_image_store store(directory, limit);
    update_requests_fake worker;
    OTWMqttApi api(store, worker);
    for (const auto &payload: {"{", "[]", "{}", R"({"image_name":1})", R"({"image_name":"../x.gbl"})", R"({"image_name":"x.bin"})"}) {
        request(api, "Start", payload);
        EXPECT_EQ(last_report, json({{"status", "fail"}, {"reason", "invalid_image"}}));
        EXPECT_FALSE(worker.reply);
    }
}
// Coordinator refusals retain their distinct public reasons, with OTA guidance.
TEST_F(Images, StartAdmissionReasons)
{
    filesystem_image_store store(directory, limit);
    update_requests_fake worker;
    OTWMqttApi api(store, worker);
    const std::map<admission_status, std::string> cases {{admission_status::image_not_found, "image_not_found"},
                                                         {admission_status::invalid_image, "invalid_image"},
                                                         {admission_status::already_running, "already_running"},
                                                         {admission_status::not_supported, "not_supported"},
                                                         {admission_status::ota_in_progress, "ota_in_progress"},
                                                         {admission_status::network_busy, "network_busy"}};
    api.setup_mqtt_api();
    for (const auto &[status, reason]: cases) {
        subscriptions.at("OTW/Start")("ignored", R"({"image_name":"x.gbl"})");
        worker.reply(status);
        json expected {{"status", "fail"}, {"reason", reason}};
        if (status == admission_status::ota_in_progress) {
            expected["detail"] = "Abort the end-node OTA via OTA/Abort first.";
        }
        EXPECT_EQ(last_report, expected);
    }
    // Admission failures are never recorded as the last update outcome.
    request(api, "Info", "ignored");
    EXPECT_EQ(last_report, json({{"status", "fail"}, {"reason", "info_unavailable"}, {"last_outcome", nullptr}}));
}
// The snapshot fields match cached Serial API values, including protocol build.
TEST_F(Images, InfoUsesSnapshotAndRemembersAutoCompletion)
{
    filesystem_image_store store(directory, limit);
    update_requests_fake worker;
    worker.snapshot.emplace();
    auto &chip                = worker.snapshot->chip;
    chip.chip_type            = 7;
    chip.chip_revision        = 2;  // 700-series chip, revision 2.
    chip.version_major        = 7;
    chip.version_minor        = 21;  // Capabilities application version.
    chip.manufacturer_id      = 0x1234;
    chip.product_type         = 0x5678;
    chip.product_id           = 0x9abc;  // Distinct identity fields.
    auto &protocol            = worker.snapshot->protocol;
    protocol.major_version    = 7;
    protocol.minor_version    = 22;
    protocol.revision_version = 1;
    protocol.build_number     = 456;  // Protocol 7.22.1 build 456.
    OTWMqttApi api(store, worker);
    json versions {{"chip_type", 7}, {"chip_revision", 2}, {"application_version", "7.21"}, {"protocol_version", "7.22.1"}, {"protocol_build_number", 456}, {"manufacturer_id", 0x1234}, {"product_type", 0x5678}, {"product_id", 0x9abc}};
    request(api, "Info", "body ignored");
    auto expected            = versions;
    expected["last_outcome"] = nullptr;
    EXPECT_EQ(last_report, expected);
    // Auto-update completion has no preceding Start request.
    api.publish_completion({}, worker.snapshot);
    const json completion {{"status", "success"}, {"application_version", "7.21"}, {"protocol_version", "7.22.1"}, {"protocol_build_number", 456}};
    EXPECT_EQ(last_report, completion);
    request(api, "Info", "{");
    expected["last_outcome"] = completion;
    EXPECT_EQ(last_report, expected);
}
// Progress states and boundary percentages have a stable exact report shape.
TEST_F(Images, ProgressStatesAndBoundaries)
{
    filesystem_image_store store(directory, limit);
    OTWMqttApi api(store, default_worker);
    const std::map<update_state, std::string> states {{update_state::suspending_zwave_api, "suspending_zwave_api"},
                                                      {update_state::entering_bootloader, "entering_bootloader"},
                                                      {update_state::uploading, "uploading"},
                                                      {update_state::starting_application, "starting_application"},
                                                      {update_state::resuming_zwave_api, "resuming_zwave_api"}};
    for (const auto &[state, name]: states) {
        OTWMqttApi::publish_progress(state, 0, 0);  // Unknown/empty total is zero percent.
        EXPECT_EQ(last_report, json({{"state", name}, {"sent_bytes", 0}, {"total_bytes", 0}, {"percentage", 0}}));
    }
    OTWMqttApi::publish_progress(update_state::uploading, 4, 3);  // Clamp sent beyond total at 100%.
    EXPECT_EQ(last_report, json({{"state", "uploading"}, {"sent_bytes", 4}, {"total_bytes", 3}, {"percentage", 100}}));
}
// Failure completion preserves bootloader diagnostics and observed bootloader state.
TEST_F(Images, CompletionKeepsDiagnostics)
{
    filesystem_image_store store(directory, limit);
    OTWMqttApi api(store, default_worker);
    const result outcome {reason::signature_mismatch, "file error 0x45", "Signature mismatch.", true};
    api.publish_completion(outcome);
    const json expected {{"status", "fail"}, {"reason", "signature_mismatch"}, {"bootloader_error", "file error 0x45"}, {"detail", "Signature mismatch."}, {"ncp_in_bootloader", true}};
    EXPECT_EQ(last_report, expected);
    request(api, "Info", "");
    EXPECT_EQ(last_report["last_outcome"], expected);
}
// Every session/coordinator reason has a deliberate MQTT string mapping.
TEST_F(Images, CompletionReasons)
{
    filesystem_image_store store(directory, limit);
    OTWMqttApi api(store, default_worker);
    const std::map<reason, std::string> reasons {
      {reason::ota_in_progress, "ota_in_progress"},
      {reason::network_busy, "network_busy"},
      {reason::already_running, "already_running"},
      {reason::resume_failed, "resume_failed"},
      {reason::invalid_image, "invalid_image"},
      {reason::not_supported, "not_supported"},
      {reason::serial_error, "serial_error"},

      {reason::no_bootloader, "no_bootloader"},
      {reason::timeout, "timeout"},
      {reason::retry_limit, "retry_limit"},
      {reason::stuck_in_bootloader, "stuck_in_bootloader"},
      {reason::application_not_started, "application_not_started"},
      {reason::block_header_error, "block_header_error"},
      {reason::transfer_cancelled, "transfer_cancelled"},
      {reason::gbl_version_unsupported, "gbl_version_unsupported"},
      {reason::image_checksum_error, "image_checksum_error"},
      {reason::image_unparsable, "image_unparsable"},
      {reason::signature_mismatch, "signature_mismatch"},
      {reason::no_key, "no_key"},
      {reason::image_rejected, "image_rejected"},
      {reason::unknown_block_error, "unknown_block_error"},
      {reason::unknown_file_error, "unknown_file_error"},
    };
    for (const auto &[status, name]: reasons) {
        api.publish_completion({status, {}, "Diagnostic."});
        EXPECT_EQ(last_report, json({{"status", "fail"}, {"reason", name}, {"detail", "Diagnostic."}}));
    }
    // Successful completion without a usable snapshot still has a stable status.
    api.publish_completion({});
    EXPECT_EQ(last_report, json({{"status", "success"}}));
}
// Forced stop is silent and keeps the prior completed outcome intact.
TEST_F(Images, StoppedDoesNotPublishOrOverwriteOutcome)
{
    filesystem_image_store store(directory, limit);
    OTWMqttApi api(store, default_worker);
    api.publish_completion({});
    request(api, "Info", "");
    const auto previous = last_report;
    api.publish_completion({reason::stopped});
    EXPECT_EQ(last_topic, "OTW/Info/Report");
    EXPECT_EQ(last_report, previous);
    request(api, "Info", "");
    EXPECT_EQ(last_report, previous);
}
// Raw serial noise is replaced in JSON diagnostics and remains readable in Info.
TEST_F(Images, InvalidUtf8InBootloaderDiagnosticIsReportable)
{
    filesystem_image_store store(directory, limit);
    OTWMqttApi api(store, default_worker);
    const std::string noisy_line = std::string("file error ") + static_cast<char>(0xff);  // Invalid UTF-8 from serial noise.
    api.publish_completion({reason::unknown_file_error, noisy_line, "Unknown error."});
    const json expected {{"status", "fail"}, {"reason", "unknown_file_error"}, {"bootloader_error", "file error \ufffd"}, {"detail", "Unknown error."}};
    EXPECT_EQ(last_report, expected);
    request(api, "Info", "");
    EXPECT_EQ(last_report["last_outcome"], expected);
}
