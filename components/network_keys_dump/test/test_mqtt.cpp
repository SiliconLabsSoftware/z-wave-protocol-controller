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

#include <cstring>
#include <map>
#include <string>
#include <sys/resource.h>
#include <vector>

#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include "network_keys_dump_mock.hpp"
#include "network_keys_dump_mqtt_api.hpp"
#include "zpc_config.h"
#include "zwave_node_id_definitions.h"

extern "C" sl_status_t zwave_s2_collect_security_keys_blob(uint8_t *buf, size_t buf_cap, size_t *out_len);

using nlohmann::json;
using ::testing::_;
using ::testing::Return;
using zwave_command_class::MqttApiBase;
using zwave_command_class::NetworkKeysDumpMqttApi;

namespace
{
    using Callback = std::function<void(const std::string &, const std::string &)>;
    std::map<std::string, Callback> subscriptions;
    std::vector<json> reports;

    zpc_config_t config {};
    const zpc_config_t *config_result = &config;
    sl_status_t collect_status        = SL_STATUS_OK;
    size_t collected_length           = 4;
    constexpr zwave_home_id_t kHomeId = 0x12345678;

    constexpr std::string_view kStatusSuccess          = "success";
    constexpr std::string_view kStatusFail             = "fail";
    constexpr std::string_view kReasonFeatureDisabled  = "feature_disabled";
    constexpr std::string_view kReasonMissingConfig    = "missing_config";
    constexpr std::string_view kReasonPubkeyLoadFailed = "pubkey_load_failed";
    constexpr std::string_view kReasonCollectFailed    = "collect_failed";
    constexpr std::string_view kReasonSealFailed       = "seal_failed";
    constexpr std::string_view kReasonFileWriteFailed  = "file_write_failed";
#if defined(__APPLE__)
    constexpr rlim_t kOnePage = 4096;
#endif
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
        EXPECT_FALSE(retain);
        EXPECT_TRUE(add_base_topic);
        EXPECT_EQ("Network/DumpNetworkKeys/Report", topic);
        reports.push_back(json::parse(payload));
    }
}  // namespace zwave_command_class

extern "C" {
const zpc_config_t *zpc_get_config()
{
    return config_result;
}

zwave_home_id_t zwave_network_management_get_home_id()
{
    return kHomeId;
}

sl_status_t zwave_s2_collect_security_keys_blob(uint8_t *buf, size_t buf_cap, size_t *out_len)
{
    if (collect_status != SL_STATUS_OK) {
        return collect_status;
    }
    if (buf_cap < collected_length) {
        return SL_STATUS_WOULD_OVERFLOW;
    }
    std::memset(buf, 0x5a, collected_length);
    *out_len = collected_length;
    return SL_STATUS_OK;
}
}

namespace
{
    class MqttTest : public ::testing::Test
    {
        protected:
            ::testing::StrictMock<network_keys_dump::test::NetworkKeysDumpMock> dump;
            NetworkKeysDumpMqttApi api {dump};

            void SetUp() override
            {
                subscriptions.clear();
                reports.clear();
                config                                         = {};
                config_result                                  = &config;
                collect_status                                 = SL_STATUS_OK;
                collected_length                               = 4;
                config.network_keys_dump_enable                = true;
                config.network_keys_dump_recipient_pubkey_path = "/etc/zpc/recipient.pem";
                config.network_keys_dump_output_dir            = "/var/lib/zpc";
                ASSERT_EQ(SL_STATUS_OK, api.initialize());
            }

            void request()
            {
                ASSERT_EQ(1u, subscriptions.count("Network/DumpNetworkKeys"));
                subscriptions["Network/DumpNetworkKeys"]("", "");
            }

            std::string status() const
            {
                EXPECT_EQ(1u, reports.size());
                return reports.at(0).at("status").get<std::string>();
            }

            std::string reason() const
            {
                EXPECT_EQ(1u, reports.size());
                return reports.at(0).at("reason").get<std::string>();
            }
    };
}  // namespace

// A disabled feature publishes fail/feature_disabled and does not seal.
TEST_F(MqttTest, ReportsFeatureDisabled)
{
    config_result = nullptr;
    request();
    EXPECT_EQ(kStatusFail, status());
    EXPECT_EQ(kReasonFeatureDisabled, reason());

    reports.clear();
    config_result                   = &config;
    config.network_keys_dump_enable = false;
    request();
    EXPECT_EQ(kStatusFail, status());
    EXPECT_EQ(kReasonFeatureDisabled, reason());
}

// shutdown and name are the component lifecycle reported to the API registrar.
TEST_F(MqttTest, ReportsNameAndShutdown)
{
    EXPECT_EQ("Network Keys Dump MQTT API", api.name());
    EXPECT_EQ(0, api.shutdown());
}

// mlock fails when the locked-memory limit is one page, and the request still reports the keystore result.
TEST_F(MqttTest, ContinuesWhenPlaintextCannotBeLocked)
{
    struct rlimit previous {};
    ASSERT_EQ(0, getrlimit(RLIMIT_MEMLOCK, &previous));
    struct Restore {
            rlimit previous;
            ~Restore()
            {
                setrlimit(RLIMIT_MEMLOCK, &previous);
            }
    } restore {previous};

    struct rlimit limited = previous;
    // One page is not enough for mlock on macOS; Linux rejects a zero limit.
#if defined(__APPLE__)
    limited.rlim_cur = kOnePage;
#else
    limited.rlim_cur = 0;
#endif
    ASSERT_EQ(0, setrlimit(RLIMIT_MEMLOCK, &limited));

    collect_status = SL_STATUS_FAIL;
    request();
    EXPECT_EQ(kStatusFail, status());
    EXPECT_EQ(kReasonCollectFailed, reason());
}

// A null config string is treated as missing, the same as an empty string.
TEST_F(MqttTest, ReportsMissingConfigWhenPathsAreNull)
{
    config.network_keys_dump_recipient_pubkey_path = nullptr;
    request();
    EXPECT_EQ(kStatusFail, status());
    EXPECT_EQ(kReasonMissingConfig, reason());

    reports.clear();
    config.network_keys_dump_recipient_pubkey_path = "/etc/zpc/recipient.pem";
    config.network_keys_dump_output_dir            = nullptr;
    request();
    EXPECT_EQ(kStatusFail, status());
    EXPECT_EQ(kReasonMissingConfig, reason());
}

// An empty recipient path publishes fail/missing_config.
TEST_F(MqttTest, ReportsMissingConfig)
{
    config.network_keys_dump_recipient_pubkey_path = "";
    request();
    EXPECT_EQ(kStatusFail, status());
    EXPECT_EQ(kReasonMissingConfig, reason());

    reports.clear();
    config.network_keys_dump_recipient_pubkey_path = "/etc/zpc/recipient.pem";
    config.network_keys_dump_output_dir            = "";
    request();
    EXPECT_EQ(kStatusFail, status());
    EXPECT_EQ(kReasonMissingConfig, reason());
}

// A seal status of NOT_FOUND, INVALID_TYPE, or FAIL publishes fail/pubkey_load_failed.
TEST_F(MqttTest, ReportsPubkeyLoadFailed)
{
    for (const sl_status_t seal_status: {SL_STATUS_NOT_FOUND, SL_STATUS_INVALID_TYPE, SL_STATUS_FAIL}) {
        reports.clear();
        EXPECT_CALL(dump, seal_to_x25519_pem("/etc/zpc/recipient.pem", _, collected_length, _, _)).WillOnce(Return(seal_status));
        request();
        EXPECT_EQ(kStatusFail, status());
        EXPECT_EQ(kReasonPubkeyLoadFailed, reason());
    }
}

// A keystore failure publishes fail/collect_failed.
TEST_F(MqttTest, ReportsCollectFailed)
{
    collect_status = SL_STATUS_FAIL;
    request();
    EXPECT_EQ(kStatusFail, status());
    EXPECT_EQ(kReasonCollectFailed, reason());
}

// A seal status of ABORT publishes fail/seal_failed.
TEST_F(MqttTest, ReportsSealFailed)
{
    EXPECT_CALL(dump, seal_to_x25519_pem("/etc/zpc/recipient.pem", _, collected_length, _, _)).WillOnce(Return(SL_STATUS_ABORT));
    request();
    EXPECT_EQ(kStatusFail, status());
    EXPECT_EQ(kReasonSealFailed, reason());
}

// A write failure publishes fail/file_write_failed.
TEST_F(MqttTest, ReportsFileWriteFailed)
{
    EXPECT_CALL(dump, seal_to_x25519_pem("/etc/zpc/recipient.pem", _, collected_length, _, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(dump, write_network_keys_dump("/var/lib/zpc/12345678.bin", _, _)).WillOnce(Return(SL_STATUS_FAIL));
    request();
    EXPECT_EQ(kStatusFail, status());
    EXPECT_EQ(kReasonFileWriteFailed, reason());
}

// A successful seal and write publishes success and no reason.
TEST_F(MqttTest, ReportsOk)
{
    collected_length = 0;
    EXPECT_CALL(dump, seal_to_x25519_pem("/etc/zpc/recipient.pem", _, collected_length, _, _)).WillOnce(Return(SL_STATUS_OK));
    EXPECT_CALL(dump, write_network_keys_dump("/var/lib/zpc/12345678.bin", _, _)).WillOnce(Return(SL_STATUS_OK));
    request();
    EXPECT_EQ(kStatusSuccess, status());
    EXPECT_FALSE(reports.at(0).contains("reason"));
}
