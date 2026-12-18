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
#include "scripted_transport.hpp"
#include "zwave_crc16.h"

#include <algorithm>
#include <functional>

using namespace std::literals;
using namespace gecko_btl;
using namespace gecko_btl::test;

namespace
{
    // Menu commands are single bytes, without newline.
    const std::string upload_command = "1";
    const std::string run_command    = "2";

    // XMODEM control bytes.
    constexpr uint8_t soh_byte = 0x01;
    constexpr uint8_t eot_byte = 0x04;
    const std::string ack      = "\x06"s;
    const std::string nak      = "\x15"s;
    const std::string can      = "\x18"s;
    const std::string c_byte   = "C"s;
    const std::string eot      = std::string(1, static_cast<char>(eot_byte));

    // The bootloader sends CAN three times when it aborts.
    const std::string cans = can + can + can;

    // Block layout: SOH, block number, its complement, 128 data bytes, CRC16 big endian.
    constexpr size_t block_data_size    = 128;
    constexpr size_t block_header_size  = 3;
    constexpr size_t block_crc_size     = 2;
    constexpr size_t block_size         = block_header_size + block_data_size + block_crc_size;
    constexpr uint8_t padding_byte      = 0xFF;
    constexpr uint16_t xmodem_crc_init  = 0x0000;
    constexpr uint8_t block_number_mask = 0xFF;

    // Screens as the bootloader prints them: text, then a NUL.
    const std::string menu_screen            = "\r\nGecko Bootloader v2.0.0\r\n1. upload gbl\r\n2. run\r\n3. ebl info\r\nBL > "s + '\0';
    const std::string begin_upload_screen    = "\r\nbegin upload\r\n"s + '\0';
    const std::string upload_complete_screen = "\r\nupload complete\r\n"s + '\0';
    const std::string aborted_screen         = "\r\nSerial upload aborted\r\n"s + '\0';

    // An error line has its NUL before the code and no NUL after it, e.g. "block error 0x" NUL "21" CRLF.
    std::string error_line_on_wire(const std::string &kind, const std::string &hex_code)
    {
        return "\r\n" + kind + " error 0x" + '\0' + hex_code + "\r\n";
    }

    // CAN x3, "Serial upload aborted", the error line, then the menu.
    std::string abort_sequence(const std::string &error_line)
    {
        return cans + aborted_screen + error_line + menu_screen;
    }

    // Image whose bytes differ from block to block, so a block sent twice or swapped is noticed.
    constexpr size_t pattern_multiplier = 7;
    std::vector<uint8_t> make_image(size_t size)
    {
        std::vector<uint8_t> image(size);
        for (size_t i = 0; i < size; i++) {
            image[i] = static_cast<uint8_t>((i * pattern_multiplier) + 1);
        }
        return image;
    }

    // The block the bootloader must receive for the block with this index (0 is the first block).
    std::string expected_block(const std::vector<uint8_t> &image, size_t index)
    {
        const uint8_t number = static_cast<uint8_t>((index + 1) & block_number_mask);
        std::vector<uint8_t> data(image.begin() + index * block_data_size, image.begin() + std::min(image.size(), (index + 1) * block_data_size));
        data.resize(block_data_size, padding_byte);
        const uint16_t crc = zwave_crc16(xmodem_crc_init, data.data(), data.size());

        std::string block = {static_cast<char>(soh_byte), static_cast<char>(number), static_cast<char>(block_number_mask - number)};
        block.append(data.begin(), data.end());
        block += static_cast<char>(crc >> 8);
        block += static_cast<char>(crc & 0xFF);
        return block;
    }

    constexpr size_t one_block_size = block_data_size;

    // Slack for the time that passes between computing a deadline and the read() call.
    constexpr std::chrono::milliseconds read_slack(100);

    // An upload against a scripted transport, with the progress callback recorded.
    class UploadFixture
    {
        protected:
            scripted_transport transport;
            std::unique_ptr<gecko_btl::bootloader> bootloader = make_gecko_bootloader(transport);
            std::vector<std::pair<size_t, size_t>> progress;

            result upload(const std::vector<uint8_t> &image)
            {
                return bootloader->upload(image, [this](size_t sent, size_t total) { progress.emplace_back(sent, total); });
            }

            void feed_begin_upload()
            {
                transport.feed(begin_upload_screen + c_byte);
            }

            void feed_acks(size_t count)
            {
                for (size_t i = 0; i < count; i++) {
                    transport.feed(ack);
                }
            }

            // The bootloader's answer to EOT: ACK, "upload complete", then the menu.
            void feed_finish()
            {
                transport.feed(ack + upload_complete_screen + menu_screen);
            }

            void feed_successful_upload(size_t blocks)
            {
                feed_begin_upload();
                feed_acks(blocks);
                feed_finish();
            }

            // Scripts the same failed attempt for every upload attempt. The attempt ends in the menu; the pause between attempts stays silent.
            void feed_attempts(size_t attempts, const std::function<void()> &failed_attempt)
            {
                for (size_t i = 0; i < attempts; i++) {
                    failed_attempt();
                    transport.feed(io_status::timeout);
                }
            }

            size_t count_writes(const std::string &bytes) const
            {
                return std::count(transport.writes.begin(), transport.writes.end(), bytes);
            }
    };

    class UploadTest : public UploadFixture, public testing::Test
    {};

    void expect_timeout_near(std::chrono::milliseconds actual, std::chrono::milliseconds expected)
    {
        EXPECT_LE(actual, expected);
        EXPECT_GT(actual, expected - read_slack);
    }
}  // namespace

// The upload starts by writing exactly the byte `1`, without newline.
TEST_F(UploadTest, UploadCommandIsTheSingleByteOne)
{
    feed_successful_upload(1);

    upload(make_image(one_block_size));

    ASSERT_FALSE(transport.writes.empty());
    EXPECT_EQ(upload_command, transport.writes.front());
}

// "begin upload" and `C` arriving in one read are both consumed.
TEST_F(UploadTest, BeginUploadAndCInOneReadSucceeds)
{
    feed_successful_upload(1);

    EXPECT_EQ(result_status::success, upload(make_image(one_block_size)).status);
}

// "begin upload" and `C` arriving in separate reads are both consumed.
TEST_F(UploadTest, BeginUploadAndCInSeparateReadsSucceeds)
{
    transport.feed(begin_upload_screen);
    transport.feed(c_byte);
    feed_acks(1);
    feed_finish();

    EXPECT_EQ(result_status::success, upload(make_image(one_block_size)).status);
}

// Other events before "begin upload" (here the menu and a stray ACK) are ignored.
TEST_F(UploadTest, OtherEventsBeforeBeginUploadAreIgnored)
{
    transport.feed(menu_screen + ack);
    feed_successful_upload(1);

    EXPECT_EQ(result_status::success, upload(make_image(one_block_size)).status);
}

// Without "begin upload" the upload ends with timeout, after the return to the menu.
TEST_F(UploadTest, MissingBeginUploadIsTimeout)
{
    feed_attempts(max_upload_attempts, [&] {
        transport.feed(io_status::timeout);
        transport.feed(menu_screen);
    });

    EXPECT_EQ(result_status::timeout, upload(make_image(one_block_size)).status);
}

// "begin upload" without `C` ends with timeout, and no block is written.
TEST_F(UploadTest, MissingFlowControlIsTimeout)
{
    feed_attempts(max_upload_attempts, [&] {
        transport.feed(begin_upload_screen);
        transport.feed(io_status::timeout);
        transport.feed(menu_screen);
    });

    EXPECT_EQ(result_status::timeout, upload(make_image(one_block_size)).status);
    EXPECT_EQ(0U, std::count_if(transport.writes.begin(), transport.writes.end(), [](const std::string &bytes) { return bytes.size() == block_size; }));
}

// The written block is SOH, number, complement, 128 data bytes and the big endian CRC16 computed with zwave_crc16 from 0.
TEST_F(UploadTest, BlockFormatAndCrc)
{
    const auto image = make_image(one_block_size);
    feed_successful_upload(1);

    upload(image);

    ASSERT_EQ(3U, transport.writes.size());
    EXPECT_EQ(expected_block(image, 0), transport.writes[1]);
    EXPECT_EQ(block_size, transport.writes[1].size());
}

// CRC16-CCITT (init 0) of the bytes 0x00..0x7F is 0xE80A (independently computed), sent as 0xE8 0x0A.
TEST_F(UploadTest, BlockCrcMatchesKnownValue)
{
    constexpr uint8_t expected_crc_high = 0xE8;
    constexpr uint8_t expected_crc_low  = 0x0A;
    std::vector<uint8_t> image(block_data_size);
    for (size_t i = 0; i < image.size(); i++) {
        image[i] = static_cast<uint8_t>(i);
    }
    feed_successful_upload(1);

    upload(image);

    const std::string &block = transport.writes[1];
    EXPECT_EQ(expected_crc_high, static_cast<uint8_t>(block[block_size - 2]));
    EXPECT_EQ(expected_crc_low, static_cast<uint8_t>(block[block_size - 1]));
}

// The last block is padded with 0xFF up to 128 data bytes.
TEST_F(UploadTest, LastBlockIsPaddedWithFF)
{
    constexpr size_t last_block_data = 2;
    const auto image                 = make_image(block_data_size + last_block_data);
    feed_successful_upload(2);

    upload(image);

    const std::string &last_block = transport.writes[2];
    EXPECT_EQ(expected_block(image, 1), last_block);
    const auto padding_start = last_block.begin() + block_header_size + last_block_data;
    EXPECT_TRUE(std::all_of(padding_start, last_block.end() - block_crc_size, [](char byte) { return static_cast<uint8_t>(byte) == padding_byte; }));
}

// An image whose size is a multiple of 128 gets no extra padding block: "1", two blocks, EOT.
TEST_F(UploadTest, ExactMultipleOf128HasNoExtraBlock)
{
    constexpr size_t blocks = 2;
    const auto image        = make_image(blocks * block_data_size);
    feed_successful_upload(blocks);

    EXPECT_EQ(result_status::success, upload(image).status);

    const std::vector<std::string> expected = {upload_command, expected_block(image, 0), expected_block(image, 1), eot};
    EXPECT_EQ(expected, transport.writes);
}

// After block 255 comes block 0 (wrap modulo 256), then block 1.
TEST_F(UploadTest, BlockNumberWrapsAfter255)
{
    constexpr size_t blocks                = 257;
    constexpr size_t block_255_write_index = 255;  // writes[0] is the upload command, block n is writes[n]
    constexpr uint8_t number_index         = 1;
    constexpr uint8_t complement_index     = 2;
    const auto image                       = make_image(blocks * block_data_size);
    feed_successful_upload(blocks);

    EXPECT_EQ(result_status::success, upload(image).status);

    // Block 255 has number 0xFF and complement 0x00, block 256 wraps to 0x00 and 0xFF, block 257 has 0x01 and 0xFE.
    const auto &writes = transport.writes;
    EXPECT_EQ(0xFF, static_cast<uint8_t>(writes[block_255_write_index][number_index]));
    EXPECT_EQ(0x00, static_cast<uint8_t>(writes[block_255_write_index][complement_index]));
    EXPECT_EQ(0x00, static_cast<uint8_t>(writes[block_255_write_index + 1][number_index]));
    EXPECT_EQ(0xFF, static_cast<uint8_t>(writes[block_255_write_index + 1][complement_index]));
    EXPECT_EQ(0x01, static_cast<uint8_t>(writes[block_255_write_index + 2][number_index]));
    EXPECT_EQ(0xFE, static_cast<uint8_t>(writes[block_255_write_index + 2][complement_index]));
    EXPECT_EQ(expected_block(image, block_255_write_index + 1), writes[block_255_write_index + 2]);
}

// A NAK makes the same block go out again, and the upload then continues.
TEST_F(UploadTest, NakResendsTheSameBlock)
{
    const auto image = make_image(one_block_size);
    feed_begin_upload();
    transport.feed(nak);
    feed_acks(1);
    feed_finish();

    EXPECT_EQ(result_status::success, upload(image).status);

    EXPECT_EQ(2U, count_writes(expected_block(image, 0)));
    EXPECT_EQ(1U, progress.size());
}

// No answer within the block timeout makes the same block go out again.
TEST_F(UploadTest, NoAnswerResendsTheSameBlock)
{
    const auto image = make_image(one_block_size);
    feed_begin_upload();
    transport.feed(io_status::timeout);
    feed_acks(1);
    feed_finish();

    EXPECT_EQ(result_status::success, upload(image).status);

    EXPECT_EQ(2U, count_writes(expected_block(image, 0)));
}

// Extra `C` and text screens while waiting for the answer are ignored.
TEST_F(UploadTest, ExtraCAndTextWhileWaitingForAckAreIgnored)
{
    const auto image = make_image(one_block_size);
    feed_begin_upload();
    transport.feed(c_byte + c_byte);
    transport.feed(menu_screen);
    feed_acks(1);
    feed_finish();

    EXPECT_EQ(result_status::success, upload(image).status);

    EXPECT_EQ(1U, count_writes(expected_block(image, 0)));
}

// Three sends of a block without ACK end with retry_limit, after the return to the menu.
TEST_F(UploadTest, ThreeSendsWithoutAckIsRetryLimit)
{
    const auto image = make_image(one_block_size);
    feed_attempts(max_upload_attempts, [&] {
        feed_begin_upload();
        for (size_t i = 0; i < max_block_sends; i++) {
            transport.feed(nak);
        }
        transport.feed(menu_screen);
    });

    EXPECT_EQ(result_status::retry_limit, upload(image).status);
    EXPECT_EQ(max_block_sends * max_upload_attempts, count_writes(expected_block(image, 0)));
}

// Each line of the error mapping table, as sent by the bootloader after a CAN, with the expected result.
struct abort_case {
        std::string kind;
        std::string hex_code;
        uint8_t code;
        result_status status;
        bool retried;
};

class AbortLineTest : public UploadFixture, public testing::TestWithParam<abort_case>
{};

// The bootloader aborts during a block: its error line becomes status, code and raw line; the menu is awaited without CAN; only block error 0x21 is retried.
TEST_P(AbortLineTest, AbortDuringBlockIsDecoded)
{
    const abort_case &param = GetParam();
    const std::string raw   = param.kind + " error 0x" + param.hex_code;
    feed_attempts(max_upload_attempts, [&] {
        feed_begin_upload();
        transport.feed(abort_sequence(error_line_on_wire(param.kind, param.hex_code)));
    });

    const result outcome = upload(make_image(one_block_size));

    EXPECT_EQ(param.status, outcome.status);
    EXPECT_EQ(param.code, outcome.code);
    EXPECT_EQ(raw, outcome.line);
    EXPECT_EQ(0U, count_writes(can));
    EXPECT_EQ(param.retried ? max_upload_attempts : 1U, count_writes(upload_command));
}

INSTANTIATE_TEST_SUITE_P(MappingTable,
                         AbortLineTest,
                         testing::Values(abort_case {"block", "21", 0x21, result_status::block_error, true},
                                         abort_case {"block", "18", 0x18, result_status::block_error, false},
                                         abort_case {"file", "41", 0x41, result_status::file_error, false},
                                         abort_case {"file", "43", 0x43, result_status::file_error, false},
                                         abort_case {"file", "44", 0x44, result_status::file_error, false},
                                         abort_case {"file", "45", 0x45, result_status::file_error, false},
                                         abort_case {"file", "4f", 0x4f, result_status::file_error, false},
                                         abort_case {"file", "50", 0x50, result_status::file_error, false},
                                         abort_case {"file", "18", 0x18, result_status::file_error, false},
                                         abort_case {"block", "99", 0x99, result_status::block_error, false},
                                         abort_case {"file", "99", 0x99, result_status::file_error, false}),
                         [](const testing::TestParamInfo<abort_case> &info) { return info.param.kind + "_" + info.param.hex_code; });

// The abort sequence arriving in several reads is decoded the same way.
TEST_F(UploadTest, AbortInSeveralReadsIsDecoded)
{
    feed_begin_upload();
    transport.feed(cans);
    transport.feed(aborted_screen);
    transport.feed(error_line_on_wire("file", "43"));
    transport.feed(menu_screen);

    const result outcome = upload(make_image(one_block_size));

    EXPECT_EQ(result_status::file_error, outcome.status);
    EXPECT_EQ(0x43, outcome.code);
    EXPECT_EQ("file error 0x43", outcome.line);
}

// If "Serial upload aborted" is not NUL-terminated, it shares its screen with the error line: the code is kept and the line starts at the error text.
TEST_F(UploadTest, ErrorLineInTheSameScreenAsAbortedTextIsDecoded)
{
    feed_begin_upload();
    transport.feed(cans + "\r\nSerial upload aborted\r\n" + error_line_on_wire("file", "43") + menu_screen);

    const result outcome = upload(make_image(one_block_size));

    EXPECT_EQ(result_status::file_error, outcome.status);
    EXPECT_EQ(0x43, outcome.code);
    EXPECT_EQ("file error 0x43", outcome.line);
}

// More than three CAN bytes do no harm: the extra ones are ignored.
TEST_F(UploadTest, ExtraCansAreIgnored)
{
    feed_begin_upload();
    transport.feed(cans + cans + aborted_screen + error_line_on_wire("block", "18") + menu_screen);

    const result outcome = upload(make_image(one_block_size));

    EXPECT_EQ(result_status::block_error, outcome.status);
    EXPECT_EQ(0x18, outcome.code);
}

// The menu without an error line (not expected from the bootloader) gives block_error with code 0 and an empty line.
TEST_F(UploadTest, AbortWithMenuButWithoutErrorLineIsBlockErrorZero)
{
    feed_begin_upload();
    transport.feed(cans + aborted_screen + menu_screen);

    const result outcome = upload(make_image(one_block_size));

    EXPECT_EQ(result_status::block_error, outcome.status);
    EXPECT_EQ(0, outcome.code);
    EXPECT_TRUE(outcome.line.empty());
}

// The abort without menu within the cancel wait: ZPC sends one CAN, the menu comes, and the decoded error is returned.
TEST_F(UploadTest, AbortWithoutMenuSendsCan)
{
    const auto image = make_image(one_block_size);
    feed_begin_upload();
    transport.feed(cans + aborted_screen + error_line_on_wire("block", "18"));
    transport.feed(io_status::timeout);
    transport.feed(menu_screen);

    const result outcome = upload(image);

    EXPECT_EQ(result_status::block_error, outcome.status);
    EXPECT_EQ(0x18, outcome.code);
    const std::vector<std::string> expected = {upload_command, expected_block(image, 0), can};
    EXPECT_EQ(expected, transport.writes);
}

// The abort without menu and a menu that never returns after the CANs gives stuck_in_bootloader.
TEST_F(UploadTest, AbortWithoutMenuAndNoMenuAfterCansIsStuck)
{
    feed_begin_upload();
    transport.feed(cans + aborted_screen + error_line_on_wire("block", "18"));

    EXPECT_EQ(result_status::stuck_in_bootloader, upload(make_image(one_block_size)).status);
    EXPECT_EQ(max_cancel_attempts, count_writes(can));
}

// EOT is written as the single byte 0x04, after the last block.
TEST_F(UploadTest, FinishWritesEotAfterTheLastBlock)
{
    feed_successful_upload(1);

    upload(make_image(one_block_size));

    EXPECT_EQ(eot, transport.writes.back());
}

// "upload complete" and the menu in separate reads, in this order, give success.
TEST_F(UploadTest, UploadCompleteThenMenuSucceeds)
{
    feed_begin_upload();
    feed_acks(1);
    transport.feed(ack);
    transport.feed(upload_complete_screen);
    transport.feed(menu_screen);

    EXPECT_EQ(result_status::success, upload(make_image(one_block_size)).status);
}

// The menu before "upload complete" gives success too.
TEST_F(UploadTest, MenuThenUploadCompleteSucceeds)
{
    feed_begin_upload();
    feed_acks(1);
    transport.feed(menu_screen);
    transport.feed(upload_complete_screen);

    EXPECT_EQ(result_status::success, upload(make_image(one_block_size)).status);
}

// ACK, "upload complete" and the menu in a single read give success (done by every successful upload), and the menu is consumed.
TEST_F(UploadTest, FinishInOneReadSucceeds)
{
    feed_successful_upload(1);

    EXPECT_EQ(result_status::success, upload(make_image(one_block_size)).status);
    EXPECT_EQ(1U, count_writes(upload_command));
}

// CAN after EOT with "block error 0x18" gives block_error 0x18 and is not retried.
TEST_F(UploadTest, CanAfterEotIsBlockError0x18NotRetried)
{
    const auto image = make_image(one_block_size);
    feed_begin_upload();
    feed_acks(1);
    transport.feed(abort_sequence(error_line_on_wire("block", "18")));

    const result outcome = upload(image);

    EXPECT_EQ(result_status::block_error, outcome.status);
    EXPECT_EQ(0x18, outcome.code);
    EXPECT_EQ("block error 0x18", outcome.line);
    const std::vector<std::string> expected = {upload_command, expected_block(image, 0), eot};
    EXPECT_EQ(expected, transport.writes);
}

// Nothing after EOT gives timeout.
TEST_F(UploadTest, NothingAfterEotIsTimeout)
{
    feed_attempts(max_upload_attempts, [&] {
        feed_begin_upload();
        feed_acks(1);
        transport.feed(io_status::timeout);
        transport.feed(menu_screen);
    });

    EXPECT_EQ(result_status::timeout, upload(make_image(one_block_size)).status);
}

// "upload complete" without the menu gives timeout.
TEST_F(UploadTest, UploadCompleteWithoutMenuIsTimeout)
{
    feed_attempts(max_upload_attempts, [&] {
        feed_begin_upload();
        feed_acks(1);
        transport.feed(ack + upload_complete_screen);
        transport.feed(io_status::timeout);
        transport.feed(menu_screen);
    });

    EXPECT_EQ(result_status::timeout, upload(make_image(one_block_size)).status);
}

// run() writes exactly the byte `2` and succeeds.
TEST_F(UploadTest, RunWritesTheSingleByteTwo)
{
    EXPECT_EQ(result_status::success, bootloader->run().status);
    EXPECT_EQ(std::vector<std::string> {run_command}, transport.writes);
}

// A write error in run() gives transport_error.
TEST_F(UploadTest, RunWriteErrorIsTransportError)
{
    transport.fail_write(0, io_status::error);

    EXPECT_EQ(result_status::transport_error, bootloader->run().status);
}

// A stopped write in run() gives stopped.
TEST_F(UploadTest, RunWriteStoppedIsStopped)
{
    transport.fail_write(0, io_status::stopped);

    EXPECT_EQ(result_status::stopped, bootloader->run().status);
}

class CancelAttemptTest : public UploadFixture, public testing::TestWithParam<size_t>
{};

// After a timeout the menu returns after the 1st, 2nd or 3rd CAN, which are written one by one.
TEST_P(CancelAttemptTest, MenuReturnsAfterTheNthCan)
{
    const size_t cans_needed = GetParam();
    feed_attempts(max_upload_attempts, [&] {
        transport.feed(io_status::timeout);
        for (size_t i = 1; i < cans_needed; i++) {
            transport.feed(io_status::timeout);
        }
        transport.feed(menu_screen);
    });

    EXPECT_EQ(result_status::timeout, upload(make_image(one_block_size)).status);
    EXPECT_EQ(cans_needed * max_upload_attempts, count_writes(can));
}

INSTANTIATE_TEST_SUITE_P(Cans, CancelAttemptTest, testing::Values(1U, 2U, max_cancel_attempts), [](const testing::TestParamInfo<size_t> &info) { return "Can" + std::to_string(info.param); });

// A menu that never returns gives stuck_in_bootloader at once: three CANs, no further attempt.
TEST_F(UploadTest, MenuNeverReturningIsStuckInBootloader)
{
    const std::vector<std::string> expected = {upload_command, can, can, can};

    EXPECT_EQ(result_status::stuck_in_bootloader, upload(make_image(one_block_size)).status);
    EXPECT_EQ(expected, transport.writes);
}

// The failures that are retried.
enum class retryable_failure { block_error_0x21, begin_upload_timeout, retry_limit };

class RetryTest : public UploadFixture, public testing::TestWithParam<retryable_failure>
{
    protected:
        // One attempt that fails the given way and ends in the menu.
        void feed_failed_attempt()
        {
            switch (GetParam()) {
                case retryable_failure::block_error_0x21:
                    feed_begin_upload();
                    transport.feed(abort_sequence(error_line_on_wire("block", "21")));
                    break;
                case retryable_failure::begin_upload_timeout:
                    transport.feed(io_status::timeout);
                    transport.feed(menu_screen);
                    break;
                case retryable_failure::retry_limit:
                    feed_begin_upload();
                    for (size_t i = 0; i < max_block_sends; i++) {
                        transport.feed(nak);
                    }
                    transport.feed(menu_screen);
                    break;
            }
        }

        static result_status expected_status()
        {
            switch (GetParam()) {
                case retryable_failure::block_error_0x21:
                    return result_status::block_error;
                case retryable_failure::begin_upload_timeout:
                    return result_status::timeout;
                case retryable_failure::retry_limit:
                    break;
            }
            return result_status::retry_limit;
        }
};

// A failed first attempt is retried from the menu with `1`, the second attempt succeeds, and `2` is never written.
TEST_P(RetryTest, FailedAttemptIsRetriedFromTheMenu)
{
    feed_failed_attempt();
    transport.feed(io_status::timeout);
    feed_successful_upload(1);

    EXPECT_EQ(result_status::success, upload(make_image(one_block_size)).status);
    EXPECT_EQ(2U, count_writes(upload_command));
    EXPECT_EQ(0U, count_writes(run_command));
}

// After the maximum number of attempts the failure of the last attempt is returned, and `2` is never written.
TEST_P(RetryTest, AttemptsAreLimited)
{
    feed_attempts(max_upload_attempts, [&] { feed_failed_attempt(); });

    EXPECT_EQ(expected_status(), upload(make_image(one_block_size)).status);
    EXPECT_EQ(max_upload_attempts, count_writes(upload_command));
    EXPECT_EQ(0U, count_writes(run_command));
}

std::string retry_test_name(const testing::TestParamInfo<retryable_failure> &info)
{
    switch (info.param) {
        case retryable_failure::block_error_0x21:
            return "BlockError0x21";
        case retryable_failure::begin_upload_timeout:
            return "BeginUploadTimeout";
        case retryable_failure::retry_limit:
            break;
    }
    return "RetryLimit";
}

INSTANTIATE_TEST_SUITE_P(Failures, RetryTest, testing::Values(retryable_failure::block_error_0x21, retryable_failure::begin_upload_timeout, retryable_failure::retry_limit), retry_test_name);

// Bytes that arrive during the pause between two attempts are discarded, then the next attempt starts.
TEST_F(UploadTest, BytesDuringThePauseAreDiscarded)
{
    transport.feed(io_status::timeout);
    transport.feed(menu_screen);
    transport.feed(c_byte);
    transport.feed(io_status::timeout);
    feed_successful_upload(1);

    EXPECT_EQ(result_status::success, upload(make_image(one_block_size)).status);
    EXPECT_EQ(2U, count_writes(upload_command));
}

// A flow-control byte before the menu that follows a CAN is ignored.
TEST_F(UploadTest, FlowControlBeforeTheMenuAfterCanIsIgnored)
{
    transport.feed(io_status::timeout);
    transport.feed(c_byte);
    transport.feed(menu_screen);
    transport.feed(io_status::timeout);
    feed_successful_upload(1);

    EXPECT_EQ(result_status::success, upload(make_image(one_block_size)).status);
    EXPECT_EQ(1U, count_writes(can));
}

// The progress of a new attempt starts again from the first block.
TEST_F(UploadTest, ProgressRestartsInANewAttempt)
{
    constexpr size_t blocks = 2;
    feed_begin_upload();
    feed_acks(1);
    transport.feed(abort_sequence(error_line_on_wire("block", "21")));
    transport.feed(io_status::timeout);
    feed_successful_upload(blocks);

    upload(make_image(blocks * block_data_size));

    const std::vector<std::pair<size_t, size_t>> expected = {{block_data_size, blocks * block_data_size}, {block_data_size, blocks * block_data_size}, {blocks * block_data_size, blocks * block_data_size}};
    EXPECT_EQ(expected, progress);
}

// The callback gets the acknowledged bytes, capped at the image size, and the total size after each ACK.
TEST_F(UploadTest, ProgressReportsSentAndTotalBytes)
{
    constexpr size_t image_size = (2 * block_data_size) + 44;
    feed_successful_upload(3);

    upload(make_image(image_size));

    const std::vector<std::pair<size_t, size_t>> expected = {{block_data_size, image_size}, {2 * block_data_size, image_size}, {image_size, image_size}};
    EXPECT_EQ(expected, progress);
}

// The waits of the upload are the protocol timeouts: begin upload 5 s, C 1 s, block answer 5 s, finish 1 s.
TEST_F(UploadTest, ReadsUseTheProtocolTimeouts)
{
    transport.feed(begin_upload_screen);
    transport.feed(c_byte);
    feed_acks(1);
    feed_finish();

    upload(make_image(one_block_size));

    ASSERT_EQ(4U, transport.read_timeouts.size());
    expect_timeout_near(transport.read_timeouts[0], begin_upload_timeout);
    expect_timeout_near(transport.read_timeouts[1], flow_control_timeout);
    expect_timeout_near(transport.read_timeouts[2], block_response_timeout);
    expect_timeout_near(transport.read_timeouts[3], finish_timeout);
}

// After a timeout the menu is awaited 4 s after each CAN, and the pause before the next attempt lasts 250 ms.
TEST_F(UploadTest, CancelAndPauseUseTheProtocolTimeouts)
{
    transport.feed(io_status::timeout);
    transport.feed(menu_screen);
    transport.feed(io_status::timeout);

    upload(make_image(one_block_size));

    ASSERT_GE(transport.read_timeouts.size(), 3U);
    expect_timeout_near(transport.read_timeouts[0], begin_upload_timeout);
    expect_timeout_near(transport.read_timeouts[1], cancel_menu_timeout);
    expect_timeout_near(transport.read_timeouts[2], upload_retry_pause);
}

// The constants of the protocol: attempts and sends are 3, the menu is 5 s, the cancel wait 4 s.
TEST(GeckoBootloaderUploadConstants, MatchTheProtocol)
{
    EXPECT_EQ(std::chrono::seconds(5), begin_upload_timeout);
    EXPECT_EQ(std::chrono::seconds(1), flow_control_timeout);
    EXPECT_EQ(std::chrono::seconds(5), block_response_timeout);
    EXPECT_EQ(3U, max_block_sends);
    EXPECT_EQ(std::chrono::seconds(1), finish_timeout);
    EXPECT_EQ(3U, max_cancel_attempts);
    EXPECT_EQ(std::chrono::seconds(4), cancel_menu_timeout);
    EXPECT_EQ(3U, max_upload_attempts);
    EXPECT_EQ(std::chrono::milliseconds(250), upload_retry_pause);
}

// A read or write failure at each step of the upload ends it at once, without CAN, menu wait, pause or retry.
class TransportFailureTest : public UploadFixture, public testing::TestWithParam<io_status>
{
    protected:
        static result_status expected_status()
        {
            return GetParam() == io_status::stopped ? result_status::stopped : result_status::transport_error;
        }

        void expect_ended_at_once(size_t expected_writes)
        {
            EXPECT_EQ(expected_status(), upload(make_image(one_block_size)).status);
            EXPECT_EQ(expected_writes, transport.writes.size());
            EXPECT_EQ(0U, count_writes(can));
        }
};

// The write of the upload command fails.
TEST_P(TransportFailureTest, BeginUploadWrite)
{
    transport.fail_write(0, GetParam());

    expect_ended_at_once(1);
}

// The read of "begin upload" fails.
TEST_P(TransportFailureTest, BeginUploadRead)
{
    transport.feed(GetParam());

    expect_ended_at_once(1);
}

// The read of `C` fails.
TEST_P(TransportFailureTest, FlowControlRead)
{
    transport.feed(begin_upload_screen);
    transport.feed(GetParam());

    expect_ended_at_once(1);
}

// The write of a block fails.
TEST_P(TransportFailureTest, BlockWrite)
{
    feed_begin_upload();
    transport.fail_write(1, GetParam());

    expect_ended_at_once(2);
}

// The read of the answer to a block fails.
TEST_P(TransportFailureTest, BlockRead)
{
    feed_begin_upload();
    transport.feed(GetParam());

    expect_ended_at_once(2);
}

// The write of EOT fails.
TEST_P(TransportFailureTest, EotWrite)
{
    feed_begin_upload();
    feed_acks(1);
    transport.fail_write(2, GetParam());

    expect_ended_at_once(3);
}

// The read after EOT fails.
TEST_P(TransportFailureTest, EotRead)
{
    feed_begin_upload();
    feed_acks(1);
    transport.feed(GetParam());

    expect_ended_at_once(3);
}

// The read of the bootloader abort fails.
TEST_P(TransportFailureTest, AbortRead)
{
    feed_begin_upload();
    transport.feed(cans);
    transport.feed(GetParam());

    expect_ended_at_once(2);
}

// The write of the CAN fails after a timeout.
TEST_P(TransportFailureTest, CancelWrite)
{
    transport.feed(io_status::timeout);
    transport.fail_write(1, GetParam());

    EXPECT_EQ(expected_status(), upload(make_image(one_block_size)).status);
    EXPECT_EQ(2U, transport.writes.size());
    EXPECT_EQ(1U, count_writes(can));
}

// The read of the menu after the CAN fails: no second CAN.
TEST_P(TransportFailureTest, CancelRead)
{
    transport.feed(io_status::timeout);
    transport.feed(GetParam());

    EXPECT_EQ(expected_status(), upload(make_image(one_block_size)).status);
    EXPECT_EQ(2U, transport.writes.size());
    EXPECT_EQ(1U, count_writes(can));
}

// The read during the pause between two attempts fails: no new attempt.
TEST_P(TransportFailureTest, PauseRead)
{
    transport.feed(io_status::timeout);
    transport.feed(menu_screen);
    transport.feed(GetParam());

    EXPECT_EQ(expected_status(), upload(make_image(one_block_size)).status);
    EXPECT_EQ(2U, transport.writes.size());
    EXPECT_EQ(1U, count_writes(upload_command));
}

INSTANTIATE_TEST_SUITE_P(Statuses, TransportFailureTest, testing::Values(io_status::error, io_status::stopped), [](const testing::TestParamInfo<io_status> &info) { return info.param == io_status::stopped ? "Stopped" : "Error"; });
