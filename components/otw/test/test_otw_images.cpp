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
class Images : public testing::Test
{
    protected:
        std::filesystem::path directory;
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
            ASSERT_EQ(subscriptions.size(), 3U);  // Exactly the task 7 commands are registered.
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
    OTWMqttApi api(store);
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
    OTWMqttApi api(store);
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
    OTWMqttApi api(store);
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
    OTWMqttApi api(store);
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
    OTWMqttApi api(store);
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
    OTWMqttApi api(store);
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
