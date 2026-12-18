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

#include "screen_parser.hpp"

using namespace std::literals;
using namespace gecko_btl;

namespace
{
    // Menu as the Gecko bootloader prints it, without the terminating NUL.
    const std::string menu_text = "\r\nGecko Bootloader v2.0.0\r\n1. upload gbl\r\n2. run\r\n3. ebl info\r\nBL > ";

    // The bootloader sends the error line as: prefix, NUL, two hex digits, CRLF (no NUL after it).
    const std::string block_error_prefix = "block error 0x";
    const std::string file_error_prefix  = "file error 0x";
    const std::string error_code_digits  = "21";
    const std::string crlf               = "\r\n";

    constexpr size_t expected_one_event  = 1;
    constexpr size_t expected_two_events = 2;

    std::vector<screen_event> feed(screen_parser &parser, const std::string &bytes)
    {
        return parser.feed(reinterpret_cast<const uint8_t *>(bytes.data()), bytes.size());
    }
}  // namespace

// A screen ending with the "BL >" prompt is the menu.
TEST(ScreenParser, MenuScreenIsRecognized)
{
    screen_parser parser;

    const auto events = feed(parser, menu_text + '\0');

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_EQ(screen_event::event_type::screen, events[0].type);
    EXPECT_TRUE(is_menu(events[0].text));
}

// A screen without the prompt is not the menu.
TEST(ScreenParser, ScreenWithoutPromptIsNotMenu)
{
    screen_parser parser;

    const auto events = feed(parser, "Serial upload aborted\r\n\0"s);

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_FALSE(is_menu(events[0].text));
}

// Each NUL ends one screen, so two screens in one read give two events.
TEST(ScreenParser, NulEndsEachScreen)
{
    screen_parser parser;

    const auto events = feed(parser, "begin upload\0upload complete\0"s);

    ASSERT_EQ(expected_two_events, events.size());
    EXPECT_EQ("begin upload", events[0].text);
    EXPECT_EQ("upload complete", events[1].text);
}

// A NUL with no pending text produces no event.
TEST(ScreenParser, NulWithoutTextGivesNoEvent)
{
    screen_parser parser;

    EXPECT_TRUE(feed(parser, "\0\0"s).empty());
}

// Text without a NUL stays pending across reads and is reported once the NUL arrives.
TEST(ScreenParser, TextAccumulatesAcrossReads)
{
    screen_parser parser;

    EXPECT_TRUE(feed(parser, "begin up").empty());
    const auto events = feed(parser, "load\0"s);

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_EQ("begin upload", events[0].text);
}

// The prompt itself can be split between reads.
TEST(ScreenParser, MenuPromptSplitAcrossReads)
{
    screen_parser parser;

    EXPECT_TRUE(feed(parser, "BL").empty());
    const auto events = feed(parser, " >\0"s);

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_TRUE(is_menu(events[0].text));
}

class ScreenParserFlowControl : public testing::TestWithParam<uint8_t>
{};

// A flow-control byte that arrives with no pending text is reported as a flow-control event.
TEST_P(ScreenParserFlowControl, ByteWithoutPendingTextIsFlowControl)
{
    screen_parser parser;
    const std::string byte(1, static_cast<char>(GetParam()));

    const auto events = feed(parser, byte);

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_EQ(screen_event::event_type::flow_control, events[0].type);
    EXPECT_EQ(byte, events[0].text);
}

INSTANTIATE_TEST_SUITE_P(FlowControlBytes, ScreenParserFlowControl, testing::Values(xmodem_c, xmodem_ack, xmodem_nak, xmodem_can));

// A flow-control byte right after a completed screen is reported separately from that screen.
TEST(ScreenParser, FlowControlBetweenScreens)
{
    screen_parser parser;

    const auto events = feed(parser, "begin upload\0C"s);

    ASSERT_EQ(expected_two_events, events.size());
    EXPECT_EQ(screen_event::event_type::screen, events[0].type);
    EXPECT_EQ(screen_event::event_type::flow_control, events[1].type);
    EXPECT_EQ("C", events[1].text);
}

// A byte equal to a flow-control byte inside pending text belongs to the text.
TEST(ScreenParser, FlowControlByteInsideTextIsText)
{
    screen_parser parser;

    const auto events = feed(parser, "AC\x06Z\0"s);

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_EQ(screen_event::event_type::screen, events[0].type);
    EXPECT_EQ("AC\x06Z", events[0].text);
}

// The error line keeps the code that follows the NUL, and the screen ends after the CRLF.
TEST(ScreenParser, BlockErrorLineKeepsCode)
{
    screen_parser parser;

    const auto events = feed(parser, block_error_prefix + '\0' + error_code_digits + crlf);

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_EQ(screen_event::event_type::screen, events[0].type);
    EXPECT_EQ(block_error_prefix + error_code_digits, events[0].text);
}

// A CRLF before the error line, as the bootloader prints it, is not part of the reported line.
TEST(ScreenParser, LeadingCrlfIsRemoved)
{
    screen_parser parser;

    const auto events = feed(parser, crlf + block_error_prefix + '\0' + error_code_digits + crlf);

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_EQ(block_error_prefix + error_code_digits, events[0].text);
}

// The same for a file error line.
TEST(ScreenParser, FileErrorLineKeepsCode)
{
    screen_parser parser;

    const auto events = feed(parser, file_error_prefix + '\0' + error_code_digits + crlf);

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_EQ(file_error_prefix + error_code_digits, events[0].text);
}

// The error line split in every part (prefix, NUL, code digit by digit, CRLF) is reported only when complete.
TEST(ScreenParser, BlockErrorLineSplitAcrossReads)
{
    screen_parser parser;

    EXPECT_TRUE(feed(parser, block_error_prefix).empty());
    EXPECT_TRUE(feed(parser, "\0"s).empty());
    EXPECT_TRUE(feed(parser, error_code_digits.substr(0, 1)).empty());
    EXPECT_TRUE(feed(parser, error_code_digits.substr(1)).empty());
    const auto events = feed(parser, crlf);

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_EQ(block_error_prefix + error_code_digits, events[0].text);
}

// The same split for a file error line.
TEST(ScreenParser, FileErrorLineSplitAcrossReads)
{
    screen_parser parser;

    EXPECT_TRUE(feed(parser, file_error_prefix).empty());
    EXPECT_TRUE(feed(parser, "\0"s).empty());
    EXPECT_TRUE(feed(parser, error_code_digits).empty());
    const auto events = feed(parser, crlf);

    ASSERT_EQ(expected_one_event, events.size());
    EXPECT_EQ(file_error_prefix + error_code_digits, events[0].text);
}

// After an error line the parser is back to normal: the following menu is its own screen.
TEST(ScreenParser, MenuAfterErrorLineIsSeparateScreen)
{
    screen_parser parser;

    const auto events = feed(parser, block_error_prefix + '\0' + error_code_digits + crlf + menu_text + '\0');

    ASSERT_EQ(expected_two_events, events.size());
    EXPECT_EQ(block_error_prefix + error_code_digits, events[0].text);
    EXPECT_TRUE(is_menu(events[1].text));
}
