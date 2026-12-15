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

#include "gecko_btl.hpp"
#include "transport_mock.hpp"

using namespace std::literals;
using namespace gecko_btl;
using namespace gecko_btl::test;
using testing::_;
using testing::Return;
using testing::StrictMock;

namespace
{
    // Header tag of every GBL file: 0xEB 0x17 0xA6 0x03.
    constexpr uint8_t gbl_tag_0     = 0xEB;
    constexpr uint8_t gbl_tag_1     = 0x17;
    constexpr uint8_t gbl_tag_2     = 0xA6;
    constexpr uint8_t gbl_tag_3     = 0x03;
    constexpr size_t gbl_tag_length = 4;

    // Any image data after the tag.
    constexpr uint8_t image_data_0 = 0x11;
    constexpr uint8_t image_data_1 = 0x22;

    // Any byte that is not part of the GBL tag.
    constexpr uint8_t not_a_tag_byte = 0x00;

    // Menu as the Gecko bootloader prints it: text ending with the "BL >" prompt, then a NUL.
    // The leading CRLF is not part of the reported menu line.
    const std::string menu_text   = "Gecko Bootloader v2.0.0\r\n1. upload gbl\r\n2. run\r\n3. ebl info\r\nBL > ";
    const std::string menu_screen = "\r\n" + menu_text + '\0';

    // A late Z-Wave frame still in flight when the bootloader starts:
    // SOF 0x01, length 0x05, type 0x00 (a NUL byte), function 0x04, 0x06 (the value of ACK), checksum 0xFA.
    const std::string late_zwave_frame = "\x01\x05\x00\x04\x06\xFA"s;

    // The menu screen is cut right after its first byte, as USB serial bridges deliver it.
    constexpr size_t first_byte_length = 1;

    // Slack for the time that passes between computing the deadline and the first read() call.
    constexpr std::chrono::milliseconds first_read_slack = std::chrono::seconds(1);

    class GeckoBootloaderTest : public testing::Test
    {
        protected:
            StrictMock<transport_mock> transport;
            std::unique_ptr<gecko_btl::bootloader> bootloader = make_gecko_bootloader(transport);
    };
}  // namespace

// An image that starts with the GBL tag is accepted, whatever follows it.
TEST(GeckoBootloaderGbl, TagFollowedByDataIsGbl)
{
    transport_mock unused_transport;
    const auto bootloader            = make_gecko_bootloader(unused_transport);
    const std::vector<uint8_t> image = {gbl_tag_0, gbl_tag_1, gbl_tag_2, gbl_tag_3, image_data_0, image_data_1};

    EXPECT_TRUE(bootloader->is_gbl_image(image));
}

// The shortest accepted image is the tag alone (the boundary of the length check).
TEST(GeckoBootloaderGbl, TagAloneIsGbl)
{
    transport_mock unused_transport;
    const auto bootloader            = make_gecko_bootloader(unused_transport);
    const std::vector<uint8_t> image = {gbl_tag_0, gbl_tag_1, gbl_tag_2, gbl_tag_3};

    EXPECT_EQ(gbl_tag_length, image.size());
    EXPECT_TRUE(bootloader->is_gbl_image(image));
}

// An image with other leading bytes is refused.
TEST(GeckoBootloaderGbl, OtherLeadingBytesIsNotGbl)
{
    transport_mock unused_transport;
    const auto bootloader            = make_gecko_bootloader(unused_transport);
    const std::vector<uint8_t> image = {not_a_tag_byte, gbl_tag_1, gbl_tag_2, gbl_tag_3, image_data_0};

    EXPECT_FALSE(bootloader->is_gbl_image(image));
}

// A tag that differs only in its last byte is refused.
TEST(GeckoBootloaderGbl, WrongLastTagByteIsNotGbl)
{
    transport_mock unused_transport;
    const auto bootloader            = make_gecko_bootloader(unused_transport);
    const std::vector<uint8_t> image = {gbl_tag_0, gbl_tag_1, gbl_tag_2, not_a_tag_byte};

    EXPECT_FALSE(bootloader->is_gbl_image(image));
}

// An empty image is refused.
TEST(GeckoBootloaderGbl, EmptyImageIsNotGbl)
{
    transport_mock unused_transport;
    const auto bootloader = make_gecko_bootloader(unused_transport);

    EXPECT_FALSE(bootloader->is_gbl_image({}));
}

// An image shorter than the tag is refused, even if it matches the start of the tag.
TEST(GeckoBootloaderGbl, ImageShorterThanTagIsNotGbl)
{
    transport_mock unused_transport;
    const auto bootloader            = make_gecko_bootloader(unused_transport);
    const std::vector<uint8_t> image = {gbl_tag_0, gbl_tag_1, gbl_tag_2};

    EXPECT_LT(image.size(), gbl_tag_length);
    EXPECT_FALSE(bootloader->is_gbl_image(image));
}

// The whole menu arriving in one read succeeds and returns the menu text.
TEST_F(GeckoBootloaderTest, MenuInOneReadSucceeds)
{
    EXPECT_CALL(transport, read(_, _, _, _)).WillOnce(deliver(menu_screen));

    const result outcome = bootloader->wait_for_menu();

    EXPECT_EQ(result_status::success, outcome.status);
    EXPECT_EQ(menu_text, outcome.line);
}

// The menu split after its first byte (USB bridge behavior) is still recognized.
TEST_F(GeckoBootloaderTest, MenuWithFirstByteAloneSucceeds)
{
    EXPECT_CALL(transport, read(_, _, _, _)).WillOnce(deliver(menu_screen.substr(0, first_byte_length))).WillOnce(deliver(menu_screen.substr(first_byte_length)));

    const result outcome = bootloader->wait_for_menu();

    EXPECT_EQ(result_status::success, outcome.status);
    EXPECT_EQ(menu_text, outcome.line);
}

// A late Z-Wave frame (with a NUL and an ACK-valued byte) before the menu is ignored.
TEST_F(GeckoBootloaderTest, MenuAfterUnrelatedBytesSucceeds)
{
    EXPECT_CALL(transport, read(_, _, _, _)).WillOnce(deliver(late_zwave_frame)).WillOnce(deliver(menu_screen));

    const result outcome = bootloader->wait_for_menu();

    EXPECT_EQ(result_status::success, outcome.status);
}

// Unrelated bytes alone do not end the wait; a read timeout afterwards gives no_menu.
TEST_F(GeckoBootloaderTest, OnlyUnrelatedBytesThenTimeoutIsNoMenu)
{
    EXPECT_CALL(transport, read(_, _, _, _)).WillOnce(deliver(late_zwave_frame)).WillOnce(Return(io_status::timeout));

    EXPECT_EQ(result_status::no_menu, bootloader->wait_for_menu().status);
}

// Menu text that was never terminated by the NUL is not a complete menu screen.
TEST_F(GeckoBootloaderTest, UnterminatedMenuThenTimeoutIsNoMenu)
{
    EXPECT_CALL(transport, read(_, _, _, _)).WillOnce(deliver(menu_text)).WillOnce(Return(io_status::timeout));

    EXPECT_EQ(result_status::no_menu, bootloader->wait_for_menu().status);
}

// A read timeout without any byte gives no_menu.
TEST_F(GeckoBootloaderTest, ReadTimeoutIsNoMenu)
{
    EXPECT_CALL(transport, read(_, _, _, _)).WillOnce(Return(io_status::timeout));

    EXPECT_EQ(result_status::no_menu, bootloader->wait_for_menu().status);
}

// A read error gives transport_error at once.
TEST_F(GeckoBootloaderTest, ReadErrorIsTransportError)
{
    EXPECT_CALL(transport, read(_, _, _, _)).WillOnce(Return(io_status::error));

    EXPECT_EQ(result_status::transport_error, bootloader->wait_for_menu().status);
}

// A stopped read gives stopped at once.
TEST_F(GeckoBootloaderTest, ReadStoppedIsStopped)
{
    EXPECT_CALL(transport, read(_, _, _, _)).WillOnce(Return(io_status::stopped));

    EXPECT_EQ(result_status::stopped, bootloader->wait_for_menu().status);
}

// Waiting for the menu never writes to the transport (0x27 is sent by the caller).
TEST_F(GeckoBootloaderTest, WaitForMenuNeverWrites)
{
    EXPECT_CALL(transport, write(_, _)).Times(0);
    EXPECT_CALL(transport, read(_, _, _, _)).WillOnce(deliver(menu_screen));

    bootloader->wait_for_menu();
}

// The first read gets the full menu timeout (within the slack for the time spent before the call).
TEST_F(GeckoBootloaderTest, FirstReadGetsMenuTimeout)
{
    std::chrono::milliseconds first_timeout {};
    EXPECT_CALL(transport, read(_, _, _, _)).WillOnce([&](uint8_t *, size_t, std::chrono::milliseconds timeout, size_t &) {
        first_timeout = timeout;
        return io_status::timeout;
    });

    bootloader->wait_for_menu();

    EXPECT_LE(first_timeout, menu_timeout);
    EXPECT_GT(first_timeout, menu_timeout - first_read_slack);
}

// The menu timeout is the 5 s of the protocol.
TEST(GeckoBootloaderConstants, MenuTimeoutIsFiveSeconds)
{
    EXPECT_EQ(std::chrono::seconds(5), menu_timeout);
}
