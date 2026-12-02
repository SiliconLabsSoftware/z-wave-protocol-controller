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

#include <array>
#include <chrono>
#include <future>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "attribute.hpp"
#include "attribute_store_defined_attribute_types.h"
#include "attribute_store_fixt.h"
#include "command_class_version.hpp"
#include "command_class_version_core.hpp"
#include "command_class_version_events.hpp"
#include "command_class_version_mqtt.hpp"
#include "command_class_version_types.hpp"
#include "component_connector.hpp"
#include "mock_device_interviewer_connector.hpp"
#include "zpc_config.h"
#include "zpc_version.h"
#include "zwapi_init.h"
#include "zwave_command_class_indices.h"
#include "zwave_command_class_manager.h"
#include "zwave_frame_generator.hpp"
#include "zwave_frame_generator_standalone.hpp"
#include "zwave_frame_parser.hpp"

using namespace zwave_command_class;
using namespace zwave_command_class::command_class_version_types;

extern "C" void zwave_network_management_publish_remove_failed_report(zwave_node_id_t, const char *) {}

// Exposes the protected MQTT dispatch map. command_class_version is final.
class TestableVersionMqtt : public command_class_version_mqtt
{
    public:
        using zwave_command_class_base::mqtt_command_handler;
        using zwave_command_class_base::validate_command_version;
};

namespace
{
    constexpr uint8_t VERSION_CC_ID                         = 0x86;  // COMMAND_CLASS_VERSION
    constexpr uint8_t VERSION_GET_COMMAND                   = 0x11;  // VERSION_GET
    constexpr uint8_t VERSION_REPORT_COMMAND                = 0x12;  // VERSION_REPORT
    constexpr uint8_t VERSION_COMMAND_CLASS_GET_COMMAND     = 0x13;  // VERSION_COMMAND_CLASS_GET
    constexpr uint8_t VERSION_COMMAND_CLASS_REPORT_COMMAND  = 0x14;  // VERSION_COMMAND_CLASS_REPORT
    constexpr uint8_t VERSION_CAPABILITIES_GET_COMMAND      = 0x15;  // VERSION_CAPABILITIES_GET, version 3
    constexpr uint8_t VERSION_CAPABILITIES_REPORT_COMMAND   = 0x16;  // VERSION_CAPABILITIES_REPORT, version 3
    constexpr uint8_t VERSION_ZWAVE_SOFTWARE_GET_COMMAND    = 0x17;  // VERSION_ZWAVE_SOFTWARE_GET, version 3
    constexpr uint8_t VERSION_ZWAVE_SOFTWARE_REPORT_COMMAND = 0x18;  // VERSION_ZWAVE_SOFTWARE_REPORT, version 3
    constexpr uint8_t VERSION_V1                            = 1;
    constexpr uint8_t VERSION_V2                            = 2;
    constexpr uint8_t VERSION_V3                            = 3;
    constexpr uint8_t REQUESTED_SWITCH_BINARY               = 0x25;  // Command Class id carried by Version Command Class Get/Report
    constexpr uint8_t REPORTED_SWITCH_BINARY_VERSION        = 2;     // Version byte in the Version Command Class Report
    constexpr uint8_t TEST_LIBRARY_TYPE                     = 0x01;  // Z-Wave Library Type byte stored from the Report
    constexpr uint8_t TEST_PROTOCOL_VERSION                 = 0x07;
    constexpr uint8_t TEST_PROTOCOL_SUB_VERSION             = 0x12;
    constexpr uint8_t TEST_FIRMWARE_0_VERSION               = 0x01;
    constexpr uint8_t TEST_FIRMWARE_0_SUB_VERSION           = 0x02;
    constexpr uint8_t TEST_HARDWARE_VERSION                 = 0x03;  // Version Report v2 Hardware Version
    constexpr uint8_t TEST_FIRMWARE_TARGET_COUNT            = 0x01;  // One extra firmware id after Firmware 0
    constexpr uint8_t TEST_EXTRA_FIRMWARE_VERSION           = 0x04;  // VG firmware version for that extra target
    constexpr uint8_t TEST_EXTRA_FIRMWARE_SUB_VERSION       = 0x05;
    constexpr uint8_t ABSENT_V2_FIELD                       = 0;  // CC:0000.00.00.11.003 default when the shorter frame omits the field
    constexpr uint8_t HOST_APPLICATION_FIRMWARE_TARGETS     = 1;  // CC:0086.02.12.13.001 Firmware 1 is the host application
    constexpr uint8_t CAPABILITY_VERSION_BIT                = 0x01;
    constexpr uint8_t CAPABILITY_COMMAND_CLASS_BIT          = 0x02;
    constexpr uint8_t CAPABILITY_ZWAVE_SOFTWARE_BIT         = 0x04;
    constexpr uint8_t UNSUPPORTED_CAPABILITY                = 0;
    constexpr uint8_t EXTENDED_COMMAND_CLASS                = EXTENDED_COMMAND_CLASS_IDENTIFIER_START;
    constexpr int CONNECTOR_DRAIN_ATTEMPTS                  = 8;  // run() pops one queued event
    constexpr uint16_t TEST_NODE_ID                         = 2;
    constexpr uint16_t LONELY_NODE_ID                       = 3;  // Node whose tree has no endpoint 0
    constexpr uint8_t ROOT_ENDPOINT                         = 0;
    constexpr uint8_t SIBLING_ENDPOINT                      = 1;
    constexpr size_t FRAME_BUFFER_SIZE                      = 16;
    constexpr uint32_t TEST_SDK_VERSION                     = 0x010203;  // 3-byte MSB field
    constexpr uint32_t TEST_FRAMEWORK_API_VERSION           = 0x040506;
    constexpr uint16_t TEST_FRAMEWORK_BUILD                 = 0x0708;
    constexpr uint32_t TEST_HOST_INTERFACE_VERSION          = 0x090A0B;
    constexpr uint16_t TEST_HOST_INTERFACE_BUILD            = 0x0C0D;
    constexpr uint32_t TEST_SOFTWARE_PROTOCOL_VERSION       = 0x0E0F10;
    constexpr uint16_t TEST_SOFTWARE_PROTOCOL_BUILD         = 0x1112;
    constexpr uint32_t TEST_APPLICATION_VERSION             = 0x131415;
    constexpr uint16_t TEST_APPLICATION_BUILD               = 0x1617;
    constexpr std::array<uint8_t, 4> TEST_HOME_ID {0x12, 0x34, 0x56, 0x78};

    const auto CC_GET_GROUP              = static_cast<attribute_store_type_t>(version_command_class_get_group_attributes_t::VERSION_COMMAND_CLASS_GET_GROUP);
    const auto REQUESTED_COMMAND_CLASS   = static_cast<attribute_store_type_t>(version_command_class_get_group_attributes_t::requested_command_class);
    const auto VERSION_GET_GROUP         = static_cast<attribute_store_type_t>(version_get_group_attributes_t::VERSION_GET_GROUP);
    const auto REPORT_GROUP              = static_cast<attribute_store_type_t>(version_report_group_attributes_t::VERSION_REPORT_GROUP);
    const auto LIBRARY_TYPE              = static_cast<attribute_store_type_t>(version_report_group_attributes_t::z_wave_library_type);
    const auto PROTOCOL_VERSION          = static_cast<attribute_store_type_t>(version_report_group_attributes_t::z_wave_protocol_version);
    const auto PROTOCOL_SUB_VERSION      = static_cast<attribute_store_type_t>(version_report_group_attributes_t::z_wave_protocol_sub_version);
    const auto FIRMWARE_0_VERSION        = static_cast<attribute_store_type_t>(version_report_group_attributes_t::firmware_0_version);
    const auto FIRMWARE_0_SUB_VERSION    = static_cast<attribute_store_type_t>(version_report_group_attributes_t::firmware_0_sub_version);
    const auto HARDWARE_VERSION          = static_cast<attribute_store_type_t>(version_report_group_attributes_t::hardware_version);
    const auto FIRMWARE_TARGET_COUNT     = static_cast<attribute_store_type_t>(version_report_group_attributes_t::number_of_firmware_targets);
    const auto CAPABILITIES_GET_GROUP    = static_cast<attribute_store_type_t>(version_capabilities_get_group_attributes_t::VERSION_CAPABILITIES_GET_GROUP);
    const auto CAPABILITIES_GROUP        = static_cast<attribute_store_type_t>(version_capabilities_report_group_attributes_t::VERSION_CAPABILITIES_REPORT_GROUP);
    const auto CAPABILITY_VERSION        = static_cast<attribute_store_type_t>(version_capabilities_report_group_attributes_t::version);
    const auto CAPABILITY_COMMAND_CLASS  = static_cast<attribute_store_type_t>(version_capabilities_report_group_attributes_t::command_class);
    const auto CAPABILITY_ZWAVE_SOFTWARE = static_cast<attribute_store_type_t>(version_capabilities_report_group_attributes_t::z_wave_software);
    const auto SOFTWARE_GET_GROUP        = static_cast<attribute_store_type_t>(version_zwave_software_get_group_attributes_t::VERSION_ZWAVE_SOFTWARE_GET_GROUP);
    const auto SOFTWARE_GROUP            = static_cast<attribute_store_type_t>(version_zwave_software_report_group_attributes_t::VERSION_ZWAVE_SOFTWARE_REPORT_GROUP);
    const auto SDK_VERSION               = static_cast<attribute_store_type_t>(version_zwave_software_report_group_attributes_t::sdk_version);
    const auto APPLICATION_BUILD         = static_cast<attribute_store_type_t>(version_zwave_software_report_group_attributes_t::application_build_number);

    void append_u16(std::vector<uint8_t> &frame, uint16_t value)
    {
        // Z-Wave multi-byte fields are MSB first.
        frame.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
        frame.push_back(static_cast<uint8_t>(value & 0xFF));
    }

    void append_u24(std::vector<uint8_t> &frame, uint32_t value)
    {
        frame.push_back(static_cast<uint8_t>((value >> 16) & 0xFF));
        frame.push_back(static_cast<uint8_t>((value >> 8) & 0xFF));
        frame.push_back(static_cast<uint8_t>(value & 0xFF));
    }

    std::vector<uint8_t> version_report_v1()
    {
        return {VERSION_CC_ID, VERSION_REPORT_COMMAND, TEST_LIBRARY_TYPE, TEST_PROTOCOL_VERSION, TEST_PROTOCOL_SUB_VERSION, TEST_FIRMWARE_0_VERSION, TEST_FIRMWARE_0_SUB_VERSION};
    }

    std::vector<uint8_t> version_report_v2()
    {
        auto frame = version_report_v1();
        frame.push_back(TEST_HARDWARE_VERSION);
        frame.push_back(TEST_FIRMWARE_TARGET_COUNT);
        frame.push_back(TEST_EXTRA_FIRMWARE_VERSION);
        frame.push_back(TEST_EXTRA_FIRMWARE_SUB_VERSION);
        return frame;
    }

    std::vector<uint8_t> zwave_software_report()
    {
        std::vector<uint8_t> frame {VERSION_CC_ID, VERSION_ZWAVE_SOFTWARE_REPORT_COMMAND};
        append_u24(frame, TEST_SDK_VERSION);
        append_u24(frame, TEST_FRAMEWORK_API_VERSION);
        append_u16(frame, TEST_FRAMEWORK_BUILD);
        append_u24(frame, TEST_HOST_INTERFACE_VERSION);
        append_u16(frame, TEST_HOST_INTERFACE_BUILD);
        append_u24(frame, TEST_SOFTWARE_PROTOCOL_VERSION);
        append_u16(frame, TEST_SOFTWARE_PROTOCOL_BUILD);
        append_u24(frame, TEST_APPLICATION_VERSION);
        append_u16(frame, TEST_APPLICATION_BUILD);
        return frame;
    }

    template<typename T> void drain_until_ready(component_connector &connector, std::future<T> &pending)
    {
        for (int attempt = 0; attempt < CONNECTOR_DRAIN_ATTEMPTS && pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready; ++attempt) {
            connector.run();
        }
    }

    void drain_connector(component_connector &connector)
    {
        for (int attempt = 0; attempt < CONNECTOR_DRAIN_ATTEMPTS; ++attempt) {
            connector.run();
        }
    }
}  // namespace

class VersionCommandClassTest : public ::testing::Test
{
    protected:
        static TestableVersionMqtt &mqtt()
        {
            static TestableVersionMqtt instance;
            return instance;
        }

        static command_class_version &component()
        {
            static command_class_version instance;
            return instance;
        }

        static testing::NiceMock<test::MockDeviceInterviewerConnector> &interviewer()
        {
            static testing::NiceMock<test::MockDeviceInterviewerConnector> instance;
            instance.connect_events_once();
            return instance;
        }

        void SetUp() override
        {
            ASSERT_EQ(SL_STATUS_OK, attribute_store_init());
            auto home  = attribute_store::attribute::root().emplace_node(ATTRIBUTE_HOME_ID, std::vector<uint8_t>(TEST_HOME_ID.begin(), TEST_HOME_ID.end()));
            node       = home.emplace_node(ATTRIBUTE_NODE_ID, TEST_NODE_ID);
            endpoint   = node.emplace_node(ATTRIBUTE_ENDPOINT_ID, ROOT_ENDPOINT);
            endpoint_1 = node.emplace_node(ATTRIBUTE_ENDPOINT_ID, SIBLING_ENDPOINT);
            (void)component();
            (void)mqtt();
            (void)interviewer();
        }

        void TearDown() override
        {
            component_connector connector;
            drain_connector(connector);
            testing::Mock::VerifyAndClearExpectations(&interviewer());
            attribute_store_teardown();
        }

        void set_peer_version(attribute_store::attribute target, uint8_t version)
        {
            target.emplace_node(ZWAVE_CC_VERSION_ATTRIBUTE(VERSION_CC_ID)).set_reported(version);
        }

        void advertise_version_command_class(attribute_store::attribute target)
        {
            // Non-secure NIF entry so validate_command_version treats Version CC as supported.
            target.emplace_node(ATTRIBUTE_ZWAVE_NIF).set_reported(std::vector<uint8_t> {VERSION_CC_ID});
        }

        sl_status_t receive_report(attribute_store::attribute target, const std::vector<uint8_t> &frame)
        {
            zwave_frame_parser parser {frame.data(), static_cast<uint16_t>(frame.size())};
            command_class_version_core::report_received_args args {target, parser, nullptr};
            switch (frame.at(COMMAND_INDEX)) {
                case VERSION_COMMAND_CLASS_REPORT_COMMAND:
                    return component().on_version_command_class_report_received(args);
                case VERSION_REPORT_COMMAND:
                    return component().on_version_report_received(args);
                case VERSION_CAPABILITIES_REPORT_COMMAND:
                    return component().on_version_capabilities_report_received(args);
                case VERSION_ZWAVE_SOFTWARE_REPORT_COMMAND:
                    return component().on_version_zwave_software_report_received(args);
                default:
                    return SL_STATUS_NOT_SUPPORTED;
            }
        }

        sl_status_t assemble_get(attribute_store::attribute group, uint8_t command, uint8_t *frame, uint16_t *frame_length)
        {
            zwave_frame_generator generator {VERSION_CC_ID};
            generator.initialize_frame(command, frame, frame_length);
            command_class_version_core::get_requested_args args {group, &generator};
            if (command == VERSION_COMMAND_CLASS_GET_COMMAND) {
                return component().on_version_command_class_get_requested(args, frame, frame_length);
            }
            if (command == VERSION_CAPABILITIES_GET_COMMAND) {
                return component().on_version_capabilities_get_requested(args, frame, frame_length);
            }
            if (command == VERSION_ZWAVE_SOFTWARE_GET_COMMAND) {
                return component().on_version_zwave_software_get_requested(args, frame, frame_length);
            }
            return component().on_version_get_requested(args, frame, frame_length);
        }

        attribute_store::attribute node;
        attribute_store::attribute endpoint;
        attribute_store::attribute endpoint_1;
};

// Spec 2026B Version CC v1, Version Command Class Report (CC:0086.01.14.11.002).
// The report names the Command Class and the version that node implements. Both are stored.
TEST_F(VersionCommandClassTest, CommandClassReportV1StoresRequestedVersion)
{
    EXPECT_CALL(interviewer(), on_version_cc_get(testing::Field(&command_class_version_cc_get_payload_t::command_class, REQUESTED_SWITCH_BINARY))).WillOnce(testing::Return(SL_STATUS_OK));
    const std::array<uint8_t, 4> frame {VERSION_CC_ID, VERSION_COMMAND_CLASS_REPORT_COMMAND, REQUESTED_SWITCH_BINARY, REPORTED_SWITCH_BINARY_VERSION};

    ASSERT_EQ(SL_STATUS_OK, receive_report(endpoint, std::vector<uint8_t>(frame.begin(), frame.end())));

    const auto version = endpoint.child_by_type(ZWAVE_CC_VERSION_ATTRIBUTE(REQUESTED_SWITCH_BINARY));
    ASSERT_TRUE(version.is_valid());
    EXPECT_EQ(REPORTED_SWITCH_BINARY_VERSION, version.reported<uint8_t>());
    // A completed Get stops the resolution group by writing its reported value.
    EXPECT_TRUE(endpoint.child_by_type(CC_GET_GROUP).reported_exists());
    component_connector connector;
    drain_connector(connector);
}

// Spec 2026B Version CC v1, Version Report (CC:0086.01.12.11.001).
// Library type, protocol version, protocol sub version, and the two application/firmware bytes are stored.
TEST_F(VersionCommandClassTest, VersionReportV1StoresLibraryProtocolAndFirmware)
{
    EXPECT_CALL(interviewer(), on_version_get_done(testing::_)).WillOnce(testing::Return(SL_STATUS_OK));
    set_peer_version(endpoint, VERSION_V1);

    ASSERT_EQ(SL_STATUS_OK, receive_report(endpoint, version_report_v1()));

    const auto group = endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(TEST_LIBRARY_TYPE, group.child_by_type(LIBRARY_TYPE).reported<uint8_t>());
    EXPECT_EQ(TEST_PROTOCOL_VERSION, group.child_by_type(PROTOCOL_VERSION).reported<uint8_t>());
    EXPECT_EQ(TEST_PROTOCOL_SUB_VERSION, group.child_by_type(PROTOCOL_SUB_VERSION).reported<uint8_t>());
    EXPECT_EQ(TEST_FIRMWARE_0_VERSION, group.child_by_type(FIRMWARE_0_VERSION).reported<uint8_t>());
    EXPECT_EQ(TEST_FIRMWARE_0_SUB_VERSION, group.child_by_type(FIRMWARE_0_SUB_VERSION).reported<uint8_t>());
    // Hardware Version is a v2 field. The v1 frame leaves it at the omitted-field default.
    EXPECT_EQ(ABSENT_V2_FIELD, group.child_by_type(HARDWARE_VERSION).reported<uint8_t>());
    EXPECT_TRUE(endpoint.child_by_type(VERSION_GET_GROUP).reported_exists());
    component_connector connector;
    drain_connector(connector);
}

// Spec 2026B Version CC v2 Report (CC:0086.02.12.11.001, CC:0000.00.00.11.002).
// Version 2 appends Hardware Version, the firmware-target count, and one version pair. The v1 prefix stays.
TEST_F(VersionCommandClassTest, VersionReportV2StoresHardwareAndFirmwareTargetCount)
{
    set_peer_version(endpoint, VERSION_V2);

    ASSERT_EQ(SL_STATUS_OK, receive_report(endpoint, version_report_v2()));

    const auto group = endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(TEST_LIBRARY_TYPE, group.child_by_type(LIBRARY_TYPE).reported<uint8_t>());
    EXPECT_EQ(TEST_HARDWARE_VERSION, group.child_by_type(HARDWARE_VERSION).reported<uint8_t>());
    EXPECT_EQ(TEST_FIRMWARE_TARGET_COUNT, group.child_by_type(FIRMWARE_TARGET_COUNT).reported<uint8_t>());
}

// Spec 2026B Version CC v3 incoming Version Report (CC:0000.00.00.11.002).
// Version 3 does not add Version Report bytes. A v3 peer's report still stores the v2 prefix.
TEST_F(VersionCommandClassTest, VersionReportV3KeepsV2Prefix)
{
    set_peer_version(endpoint, VERSION_V3);

    ASSERT_EQ(SL_STATUS_OK, receive_report(endpoint, version_report_v2()));

    const auto group = endpoint.child_by_type(REPORT_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(TEST_PROTOCOL_VERSION, group.child_by_type(PROTOCOL_VERSION).reported<uint8_t>());
    EXPECT_EQ(TEST_HARDWARE_VERSION, group.child_by_type(HARDWARE_VERSION).reported<uint8_t>());
    EXPECT_EQ(TEST_FIRMWARE_TARGET_COUNT, group.child_by_type(FIRMWARE_TARGET_COUNT).reported<uint8_t>());
}

// A frame shorter than the v1 Version Report cannot fill the library type. The stored type stays unset.
TEST_F(VersionCommandClassTest, VersionReportShorterThanV1LeavesLibraryTypeUnset)
{
    const std::array<uint8_t, 2> frame {VERSION_CC_ID, VERSION_REPORT_COMMAND};

    ASSERT_EQ(SL_STATUS_OK, receive_report(endpoint, std::vector<uint8_t>(frame.begin(), frame.end())));

    EXPECT_EQ(ABSENT_V2_FIELD, endpoint.child_by_type(REPORT_GROUP).child_by_type(LIBRARY_TYPE).reported<uint8_t>());
}

// Spec 2026B Version CC v3, Version Capabilities Report.
// Properties 1 bit 0 is Version, bit 1 is Command Class, bit 2 is Z-Wave Software. Each set bit is stored.
TEST_F(VersionCommandClassTest, CapabilitiesReportV3StoresSupportBits)
{
    EXPECT_CALL(interviewer(), on_version_capabilities_done(testing::Field(&command_class_version_capabilities_report_callback_payload_t::z_wave_software, CAPABILITY_ZWAVE_SOFTWARE_BIT))).WillOnce(testing::Return(SL_STATUS_OK));
    set_peer_version(endpoint, VERSION_V3);
    const uint8_t properties1 = static_cast<uint8_t>(CAPABILITY_VERSION_BIT | CAPABILITY_COMMAND_CLASS_BIT | CAPABILITY_ZWAVE_SOFTWARE_BIT);
    const std::array<uint8_t, 3> frame {VERSION_CC_ID, VERSION_CAPABILITIES_REPORT_COMMAND, properties1};

    ASSERT_EQ(SL_STATUS_OK, receive_report(endpoint, std::vector<uint8_t>(frame.begin(), frame.end())));

    const auto group = endpoint.child_by_type(CAPABILITIES_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(CAPABILITY_VERSION_BIT, group.child_by_type(CAPABILITY_VERSION).reported<uint8_t>());
    EXPECT_EQ(CAPABILITY_COMMAND_CLASS_BIT, group.child_by_type(CAPABILITY_COMMAND_CLASS).reported<uint8_t>());
    EXPECT_EQ(CAPABILITY_ZWAVE_SOFTWARE_BIT, group.child_by_type(CAPABILITY_ZWAVE_SOFTWARE).reported<uint8_t>());
    EXPECT_TRUE(endpoint.child_by_type(CAPABILITIES_GET_GROUP).reported_exists());
    component_connector connector;
    drain_connector(connector);
}

// Spec 2026B Version CC v3, Version Z-Wave Software Report.
// SDK, framework, host interface, protocol, and application fields are stored from the 3-byte and 2-byte values.
TEST_F(VersionCommandClassTest, ZwaveSoftwareReportV3StoresVersionFields)
{
    EXPECT_CALL(interviewer(), on_version_zwave_software_done(testing::_)).WillOnce(testing::Return(SL_STATUS_OK));
    set_peer_version(endpoint, VERSION_V3);

    ASSERT_EQ(SL_STATUS_OK, receive_report(endpoint, zwave_software_report()));

    const auto group = endpoint.child_by_type(SOFTWARE_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(TEST_SDK_VERSION, group.child_by_type(SDK_VERSION).reported<uint32_t>());
    EXPECT_EQ(TEST_APPLICATION_BUILD, group.child_by_type(APPLICATION_BUILD).reported<uint16_t>());
    EXPECT_TRUE(endpoint.child_by_type(SOFTWARE_GET_GROUP).reported_exists());
    component_connector connector;
    drain_connector(connector);
}

// Spec 2026B Version CC v1, Version Get (CC:0000.00.00.11.002).
// Version Get is Command Class plus command, with no command data, for a version 1 peer.
TEST_F(VersionCommandClassTest, VersionGetV1PeerKeepsTwoByteFrame)
{
    set_peer_version(endpoint, VERSION_V1);
    auto group = endpoint.emplace_node(VERSION_GET_GROUP);
    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t frame_length = 0;

    ASSERT_EQ(SL_STATUS_OK, assemble_get(group, VERSION_GET_COMMAND, frame, &frame_length));

    const std::vector<uint8_t> expected {VERSION_CC_ID, VERSION_GET_COMMAND};
    EXPECT_EQ(expected, std::vector<uint8_t>(frame, frame + frame_length));
}

// Spec 2026B Version CC v2, Version Get (CC:0000.00.00.11.002).
// Version 2 does not add bytes to Version Get.
TEST_F(VersionCommandClassTest, VersionGetV2PeerKeepsTwoByteFrame)
{
    set_peer_version(endpoint, VERSION_V2);
    auto group = endpoint.emplace_node(VERSION_GET_GROUP);
    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t frame_length = 0;

    ASSERT_EQ(SL_STATUS_OK, assemble_get(group, VERSION_GET_COMMAND, frame, &frame_length));

    const std::vector<uint8_t> expected {VERSION_CC_ID, VERSION_GET_COMMAND};
    EXPECT_EQ(expected, std::vector<uint8_t>(frame, frame + frame_length));
}

// Spec 2026B Version CC v3, Version Get (CC:0000.00.00.11.002).
// Version 3 leaves Version Get unchanged.
TEST_F(VersionCommandClassTest, VersionGetV3PeerKeepsTwoByteFrame)
{
    set_peer_version(endpoint, VERSION_V3);
    auto group = endpoint.emplace_node(VERSION_GET_GROUP);
    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t frame_length = 0;

    ASSERT_EQ(SL_STATUS_OK, assemble_get(group, VERSION_GET_COMMAND, frame, &frame_length));

    const std::vector<uint8_t> expected {VERSION_CC_ID, VERSION_GET_COMMAND};
    EXPECT_EQ(expected, std::vector<uint8_t>(frame, frame + frame_length));
}

// Spec 2026B Version CC v3, Version Capabilities Get (CC:0000.00.00.11.002).
// Capabilities Get exists in version 3 and has no command data.
TEST_F(VersionCommandClassTest, CapabilitiesGetV3PeerKeepsTwoByteFrame)
{
    set_peer_version(endpoint, VERSION_V3);
    advertise_version_command_class(endpoint);
    auto group = endpoint.emplace_node(CAPABILITIES_GET_GROUP);
    group.set_desired<uint8_t>(0);
    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t frame_length = 0;

    ASSERT_EQ(SL_STATUS_OK, mqtt().validate_command_version(group, VERSION_CAPABILITIES_GET_COMMAND, command_class_version_core::version_capabilities_get_min_version));
    ASSERT_EQ(SL_STATUS_OK, assemble_get(group, VERSION_CAPABILITIES_GET_COMMAND, frame, &frame_length));

    const std::vector<uint8_t> expected {VERSION_CC_ID, VERSION_CAPABILITIES_GET_COMMAND};
    EXPECT_EQ(expected, std::vector<uint8_t>(frame, frame + frame_length));
}

// Spec 2026B Version CC, Capabilities Get is version 3.
// A version 2 peer does not receive Capabilities Get. The resolver settles the group instead of sending it.
TEST_F(VersionCommandClassTest, CapabilitiesGetV2PeerIsNotSent)
{
    set_peer_version(endpoint, VERSION_V2);
    advertise_version_command_class(endpoint);
    auto group = endpoint.emplace_node(CAPABILITIES_GET_GROUP);
    group.set_desired<uint8_t>(0);

    EXPECT_EQ(SL_STATUS_ALREADY_EXISTS, mqtt().validate_command_version(group, VERSION_CAPABILITIES_GET_COMMAND, command_class_version_core::version_capabilities_get_min_version));
}

// Spec 2026B Version CC v3, Version Z-Wave Software Get (CC:0000.00.00.11.002).
// Z-Wave Software Get exists in version 3 and has no command data.
TEST_F(VersionCommandClassTest, ZwaveSoftwareGetV3PeerKeepsTwoByteFrame)
{
    set_peer_version(endpoint, VERSION_V3);
    advertise_version_command_class(endpoint);
    auto group = endpoint.emplace_node(SOFTWARE_GET_GROUP);
    group.set_desired<uint8_t>(0);
    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t frame_length = 0;

    ASSERT_EQ(SL_STATUS_OK, mqtt().validate_command_version(group, VERSION_ZWAVE_SOFTWARE_GET_COMMAND, command_class_version_core::version_zwave_software_get_min_version));
    ASSERT_EQ(SL_STATUS_OK, assemble_get(group, VERSION_ZWAVE_SOFTWARE_GET_COMMAND, frame, &frame_length));

    const std::vector<uint8_t> expected {VERSION_CC_ID, VERSION_ZWAVE_SOFTWARE_GET_COMMAND};
    EXPECT_EQ(expected, std::vector<uint8_t>(frame, frame + frame_length));
}

// Spec 2026B Version CC, Z-Wave Software Get is version 3.
// A version 1 peer does not receive Z-Wave Software Get.
TEST_F(VersionCommandClassTest, ZwaveSoftwareGetV1PeerIsNotSent)
{
    set_peer_version(endpoint, VERSION_V1);
    advertise_version_command_class(endpoint);
    auto group = endpoint.emplace_node(SOFTWARE_GET_GROUP);
    group.set_desired<uint8_t>(0);

    EXPECT_EQ(SL_STATUS_ALREADY_EXISTS, mqtt().validate_command_version(group, VERSION_ZWAVE_SOFTWARE_GET_COMMAND, command_class_version_core::version_zwave_software_get_min_version));
}

// Spec 2026B Version CC v1, Version Command Class Get (CC:0086.01.13.11.001).
// The Get carries the requested Command Class identifier.
TEST_F(VersionCommandClassTest, CommandClassGetCarriesRequestedCommandClass)
{
    auto group     = endpoint.emplace_node(CC_GET_GROUP);
    auto requested = group.emplace_node(REQUESTED_COMMAND_CLASS);
    requested.set_desired(REQUESTED_SWITCH_BINARY);
    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t frame_length = 0;

    ASSERT_EQ(SL_STATUS_OK, assemble_get(group, VERSION_COMMAND_CLASS_GET_COMMAND, frame, &frame_length));

    const std::vector<uint8_t> expected {VERSION_CC_ID, VERSION_COMMAND_CLASS_GET_COMMAND, REQUESTED_SWITCH_BINARY};
    EXPECT_EQ(expected, std::vector<uint8_t>(frame, frame + frame_length));
}

// Version Command Class Get cannot be built until the requested Command Class desired value exists.
TEST_F(VersionCommandClassTest, CommandClassGetWithoutRequestedCommandClassIsNotReady)
{
    auto group = endpoint.emplace_node(CC_GET_GROUP);
    uint8_t frame[FRAME_BUFFER_SIZE] {};
    uint16_t frame_length = 0;

    EXPECT_EQ(SL_STATUS_NOT_READY, assemble_get(group, VERSION_COMMAND_CLASS_GET_COMMAND, frame, &frame_length));
}

// A Version Command Class Get with no requested-Command-Class byte does not invent one.
TEST_F(VersionCommandClassTest, CommandClassGetShorterThanV1HasNoRequestedCommandClass)
{
    const std::array<uint8_t, 2> frame {VERSION_CC_ID, VERSION_COMMAND_CLASS_GET_COMMAND};
    zwave_frame_parser parser {frame.data(), static_cast<uint16_t>(frame.size())};
    command_class_version_core::get_received_args args {endpoint, parser, nullptr, nullptr};

    const auto fields = component().on_version_command_class_get_received(args);

    EXPECT_TRUE(fields.find("requested_command_class") == fields.end());
}

// Spec 2026B Version CC control interview (CL:0086.01.21.01.2).
// The mandatory interview starts with Version Get. This component creates that resolution group.
TEST_F(VersionCommandClassTest, VersionGetInterviewCreatesResolutionGroup)
{
    command_class_version_get_payload_t payload {endpoint};
    component_connector connector;
    auto pending = connector.fire_event_async(static_cast<uint32_t>(command_class_version_events_t::COMMAND_CLASS_VERSION_GET_INTERVIEW), payload);

    drain_until_ready(connector, pending);

    ASSERT_EQ(std::future_status::ready, pending.wait_for(std::chrono::seconds(0)));
    ASSERT_EQ(SL_STATUS_OK, pending.get());
    EXPECT_TRUE(endpoint.child_by_type(VERSION_GET_GROUP).is_valid());
    EXPECT_FALSE(endpoint.child_by_type(CAPABILITIES_GET_GROUP).is_valid());
}

// Spec 2026B Version CC control interview (CL:0086.01.21.02.1).
// Capabilities Get is the optional interview step that must precede Z-Wave Software Get when that command will be used.
TEST_F(VersionCommandClassTest, CapabilitiesGetInterviewCreatesResolutionGroup)
{
    command_class_version_get_payload_t payload {endpoint};
    component_connector connector;
    auto pending = connector.fire_event_async(static_cast<uint32_t>(command_class_version_events_t::COMMAND_CLASS_VERSION_CAPABILITIES_GET_INTERVIEW), payload);

    drain_until_ready(connector, pending);

    ASSERT_EQ(SL_STATUS_OK, pending.get());
    EXPECT_TRUE(endpoint.child_by_type(CAPABILITIES_GET_GROUP).is_valid());
    EXPECT_FALSE(endpoint.child_by_type(SOFTWARE_GET_GROUP).is_valid());
}

// Spec 2026B Version CC control interview (CL:0086.01.21.02.1).
// Z-Wave Software Get is requested on its own interview event. Ordering against Capabilities Get belongs to the interviewer.
TEST_F(VersionCommandClassTest, ZwaveSoftwareGetInterviewCreatesResolutionGroup)
{
    command_class_version_get_payload_t payload {endpoint};
    component_connector connector;
    auto pending = connector.fire_event_async(static_cast<uint32_t>(command_class_version_events_t::COMMAND_CLASS_VERSION_ZWAVE_SOFTWARE_GET_INTERVIEW), payload);

    drain_until_ready(connector, pending);

    ASSERT_EQ(SL_STATUS_OK, pending.get());
    EXPECT_TRUE(endpoint.child_by_type(SOFTWARE_GET_GROUP).is_valid());
}

// Spec 2026B Version CC lives on the Root Device (CC:0086.01.00.21.001).
// A Version Command Class Get for the root endpoint creates the Get group there and stores the requested Command Class.
TEST_F(VersionCommandClassTest, CommandClassGetOnRootCreatesGroup)
{
    command_class_version_cc_get_payload_t payload {endpoint, REQUESTED_SWITCH_BINARY, false};
    component_connector connector;
    auto pending = connector.fire_event_async(static_cast<uint32_t>(command_class_version_events_t::COMMAND_CLASS_VERSION_CC_GET), payload);

    drain_until_ready(connector, pending);

    ASSERT_EQ(SL_STATUS_OK, pending.get());
    const auto group = endpoint.child_by_type(CC_GET_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(REQUESTED_SWITCH_BINARY, group.child_by_type(REQUESTED_COMMAND_CLASS).desired<uint8_t>());
    EXPECT_FALSE(endpoint_1.child_by_type(CC_GET_GROUP).is_valid());
}

// Spec 2026B Version CC control (CL:0086.01.51.01.1, CC:0086.01.00.21.001).
// An End Point that is asked for a Command Class version is queried on the Root Device.
TEST_F(VersionCommandClassTest, CommandClassGetOnEndpointRelocatesToRoot)
{
    command_class_version_cc_get_payload_t payload {endpoint_1, REQUESTED_SWITCH_BINARY, false};
    component_connector connector;
    auto pending = connector.fire_event_async(static_cast<uint32_t>(command_class_version_events_t::COMMAND_CLASS_VERSION_CC_GET), payload);

    drain_until_ready(connector, pending);

    ASSERT_EQ(SL_STATUS_OK, pending.get());
    const auto group = endpoint.child_by_type(CC_GET_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(REQUESTED_SWITCH_BINARY, group.child_by_type(REQUESTED_COMMAND_CLASS).desired<uint8_t>());
    EXPECT_FALSE(endpoint_1.child_by_type(CC_GET_GROUP).is_valid());
}

// A request that is not an endpoint has no Z-Wave endpoint id, so it is not moved.
// The Get group is created on the attribute that was given.
TEST_F(VersionCommandClassTest, CommandClassGetWithoutEndpointIdStaysOnTarget)
{
    command_class_version_cc_get_payload_t payload {node, REQUESTED_SWITCH_BINARY, false};
    component_connector connector;
    auto pending = connector.fire_event_async(static_cast<uint32_t>(command_class_version_events_t::COMMAND_CLASS_VERSION_CC_GET), payload);

    drain_until_ready(connector, pending);

    ASSERT_EQ(SL_STATUS_OK, pending.get());
    const auto group = node.child_by_type(CC_GET_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(REQUESTED_SWITCH_BINARY, group.child_by_type(REQUESTED_COMMAND_CLASS).desired<uint8_t>());
    EXPECT_FALSE(endpoint.child_by_type(CC_GET_GROUP).is_valid());
}

// Spec 2026B Version CC control (CL:0086.01.51.01.1).
// The Get is moved to endpoint 0 only when that endpoint exists. Without it, the group stays on the asked endpoint.
TEST_F(VersionCommandClassTest, CommandClassGetWithoutRootStaysOnEndpoint)
{
    auto lonely        = node.parent().emplace_node(ATTRIBUTE_NODE_ID, LONELY_NODE_ID);
    auto only_endpoint = lonely.emplace_node(ATTRIBUTE_ENDPOINT_ID, SIBLING_ENDPOINT);
    command_class_version_cc_get_payload_t payload {only_endpoint, REQUESTED_SWITCH_BINARY, false};
    component_connector connector;
    auto pending = connector.fire_event_async(static_cast<uint32_t>(command_class_version_events_t::COMMAND_CLASS_VERSION_CC_GET), payload);

    drain_until_ready(connector, pending);

    ASSERT_EQ(SL_STATUS_OK, pending.get());
    const auto group = only_endpoint.child_by_type(CC_GET_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(REQUESTED_SWITCH_BINARY, group.child_by_type(REQUESTED_COMMAND_CLASS).desired<uint8_t>());
    EXPECT_FALSE(lonely.child_by_type_and_value(ATTRIBUTE_ENDPOINT_ID, ROOT_ENDPOINT).is_valid());
}

// Extended Command Classes are not queried with Version Command Class Get.
TEST_F(VersionCommandClassTest, ExtendedCommandClassGetIsIgnored)
{
    command_class_version_cc_get_payload_t payload {endpoint, EXTENDED_COMMAND_CLASS, false};
    component_connector connector;
    auto pending = connector.fire_event_async(static_cast<uint32_t>(command_class_version_events_t::COMMAND_CLASS_VERSION_CC_GET), payload);

    drain_until_ready(connector, pending);

    ASSERT_EQ(SL_STATUS_OK, pending.get());
    EXPECT_FALSE(endpoint.child_by_type(CC_GET_GROUP).is_valid());
    EXPECT_FALSE(endpoint_1.child_by_type(CC_GET_GROUP).is_valid());
}

// Spec 2026B Version CC v2 Version Report for a multi-processor node (CC:0086.02.12.13.001).
// Firmware 0 comes from the Z-Wave module. Hardware Version comes from configuration.
// Number of Firmware Targets is 1, and Firmware 1 is the host ZPC version.
TEST_F(VersionCommandClassTest, SupportVersionReportUsesModuleHostAndHardwareVersions)
{
    uint8_t firmware_major = 0;
    uint8_t firmware_minor = 0;
    zwapi_get_app_version(&firmware_major, &firmware_minor);
    zwapi_protocol_version_information_t protocol_info {};
    ASSERT_EQ(SL_STATUS_OK, zwapi_get_protocol_version(&protocol_info));
    const auto *config = zpc_get_config();
    ASSERT_NE(nullptr, config);

    zwave_frame_generator_standalone report_frame;
    report_frame.add_header(VERSION_CC_ID, VERSION_REPORT_COMMAND);
    std::vector<uint8_t> frame;
    ASSERT_EQ(SL_STATUS_OK, component().on_version_get_support_requested(nullptr, {}, report_frame, frame));

    const std::vector<uint8_t> expected {VERSION_CC_ID,
                                         VERSION_REPORT_COMMAND,
                                         static_cast<uint8_t>(zwapi_get_library_type()),
                                         protocol_info.major_version,
                                         protocol_info.minor_version,
                                         firmware_major,
                                         firmware_minor,
                                         static_cast<uint8_t>(config->hardware_version),
                                         HOST_APPLICATION_FIRMWARE_TARGETS,
                                         static_cast<uint8_t>(ZPC_VERSION_MAJOR),
                                         static_cast<uint8_t>(ZPC_VERSION_MINOR)};
    EXPECT_EQ(expected, frame);
}

// Spec 2026B Version CC v3 Capabilities Report, outgoing support.
// ZPC reports the Version and Command Class bits. The Z-Wave Software bit stays clear.
TEST_F(VersionCommandClassTest, SupportCapabilitiesReportSetsVersionAndCommandClassBits)
{
    zwave_frame_generator_standalone report_frame;
    report_frame.add_header(VERSION_CC_ID, VERSION_CAPABILITIES_REPORT_COMMAND);
    std::vector<uint8_t> frame;
    ASSERT_EQ(SL_STATUS_OK, component().on_version_capabilities_get_support_requested(nullptr, {}, report_frame, frame));

    const uint8_t properties1 = static_cast<uint8_t>(CAPABILITY_VERSION_BIT | CAPABILITY_COMMAND_CLASS_BIT);
    const std::vector<uint8_t> expected {VERSION_CC_ID, VERSION_CAPABILITIES_REPORT_COMMAND, properties1};
    EXPECT_EQ(expected, frame);
    ASSERT_EQ(3u, frame.size());
    EXPECT_EQ(UNSUPPORTED_CAPABILITY, static_cast<uint8_t>(frame.back() & CAPABILITY_ZWAVE_SOFTWARE_BIT));
}

// Spec 2026B Version CC v1, Version Command Class Report (CC:0086.01.14.11.002).
// The supporting report echoes the requested Command Class and the version this controller implements.
// An unregistered Command Class is reported as version 0.
TEST_F(VersionCommandClassTest, SupportCommandClassReportEchoesManagerVersion)
{
    const uint8_t supported_version = ::zwave_command_class_manager::get_version(REQUESTED_SWITCH_BINARY);
    command_class_version_attribute_map_t fields;
    fields.insert({"requested_command_class", REQUESTED_SWITCH_BINARY});
    zwave_frame_generator_standalone report_frame;
    report_frame.add_header(VERSION_CC_ID, VERSION_COMMAND_CLASS_REPORT_COMMAND);
    std::vector<uint8_t> frame;

    ASSERT_EQ(SL_STATUS_OK, component().on_version_command_class_get_support_requested(nullptr, fields, report_frame, frame));

    const std::vector<uint8_t> expected {VERSION_CC_ID, VERSION_COMMAND_CLASS_REPORT_COMMAND, REQUESTED_SWITCH_BINARY, supported_version};
    EXPECT_EQ(expected, frame);
}

// The Z-Wave Software Get parsed hook acknowledges the command and does not build a report here.
TEST_F(VersionCommandClassTest, ZwaveSoftwareGetParsedAcknowledgesWithoutReport)
{
    const std::array<uint8_t, 2> frame {VERSION_CC_ID, VERSION_ZWAVE_SOFTWARE_GET_COMMAND};

    EXPECT_EQ(SL_STATUS_OK, component().support_handler(nullptr, frame.data(), static_cast<uint16_t>(frame.size())));
}

// VersionCommandClassGet MQTT creates the Get group and the requested Command Class desired value.
// The specification does not define this MQTT command name.
TEST_F(VersionCommandClassTest, RegisteredVersionCommandClassGetDispatches)
{
    mqtt().mqtt_command_handler(endpoint, "VersionCommandClassGet", R"({"requested_command_class":"0x25"})");

    const auto group = endpoint.child_by_type(CC_GET_GROUP);
    ASSERT_TRUE(group.is_valid());
    EXPECT_EQ(REQUESTED_SWITCH_BINARY, group.child_by_type(REQUESTED_COMMAND_CLASS).desired<uint8_t>());
}

// VersionCommandClassGet without requested_command_class does not create a Get group.
TEST_F(VersionCommandClassTest, VersionCommandClassGetWithoutFieldIsRejected)
{
    EXPECT_EQ(SL_STATUS_FAIL, command_class_version_mqtt::mqtt_on_version_command_class_get_command(endpoint, "{}"));

    EXPECT_FALSE(endpoint.child_by_type(CC_GET_GROUP).is_valid());
}

// The registered VersionGet name creates the Version Get resolution group.
TEST_F(VersionCommandClassTest, RegisteredVersionGetDispatches)
{
    mqtt().mqtt_command_handler(endpoint, "VersionGet", "{}");

    EXPECT_TRUE(endpoint.child_by_type(VERSION_GET_GROUP).is_valid());
    EXPECT_FALSE(endpoint.child_by_type(CAPABILITIES_GET_GROUP).is_valid());
}

// The registered VersionCapabilitiesGet name creates the Capabilities Get resolution group.
TEST_F(VersionCommandClassTest, RegisteredVersionCapabilitiesGetDispatches)
{
    mqtt().mqtt_command_handler(endpoint, "VersionCapabilitiesGet", "{}");

    EXPECT_TRUE(endpoint.child_by_type(CAPABILITIES_GET_GROUP).is_valid());
    EXPECT_FALSE(endpoint.child_by_type(VERSION_GET_GROUP).is_valid());
}

// The registered VersionZwaveSoftwareGet name creates the Z-Wave Software Get resolution group.
TEST_F(VersionCommandClassTest, RegisteredVersionZwaveSoftwareGetDispatches)
{
    mqtt().mqtt_command_handler(endpoint, "VersionZwaveSoftwareGet", "{}");

    EXPECT_TRUE(endpoint.child_by_type(SOFTWARE_GET_GROUP).is_valid());
    EXPECT_FALSE(endpoint.child_by_type(VERSION_GET_GROUP).is_valid());
}

// A stored Version Report on endpoint 0 is returned by the version-report lookup.
TEST_F(VersionCommandClassTest, GetVersionReportReadsStoredRootEndpoint)
{
    ASSERT_EQ(SL_STATUS_OK, receive_report(endpoint, version_report_v1()));
    command_class_get_version_report_payload_t request;
    request.device_node = node;
    component_connector connector;
    auto pending = connector.fire_event_async<command_class_get_version_report_payload_t, command_class_get_version_report_payload_t>(static_cast<uint32_t>(command_class_version_events_t::COMMAND_CLASS_GET_VERSION_REPORT), request);

    // This overload's future is deferred: it becomes ready when get() reads the promises run() already set.
    drain_connector(connector);
    const auto [status, result] = pending.get();
    ASSERT_EQ(SL_STATUS_OK, status);
    ASSERT_TRUE(result.z_wave_library_type.has_value());
    EXPECT_EQ(TEST_LIBRARY_TYPE, result.z_wave_library_type.value());
    ASSERT_TRUE(result.firmware_0_sub_version.has_value());
    EXPECT_EQ(TEST_FIRMWARE_0_SUB_VERSION, result.firmware_0_sub_version.value());
}

// With no Version Report stored, each lookup field is empty.
TEST_F(VersionCommandClassTest, GetVersionReportWithoutStoredReportHasNoFields)
{
    command_class_get_version_report_payload_t request;
    request.device_node = node;
    component_connector connector;
    auto pending = connector.fire_event_async<command_class_get_version_report_payload_t, command_class_get_version_report_payload_t>(static_cast<uint32_t>(command_class_version_events_t::COMMAND_CLASS_GET_VERSION_REPORT), request);

    drain_connector(connector);
    const auto [status, result] = pending.get();
    ASSERT_EQ(SL_STATUS_OK, status);
    EXPECT_FALSE(result.z_wave_library_type.has_value());
    EXPECT_FALSE(result.hardware_version.has_value());
    EXPECT_FALSE(result.number_of_firmware_targets.has_value());
}
