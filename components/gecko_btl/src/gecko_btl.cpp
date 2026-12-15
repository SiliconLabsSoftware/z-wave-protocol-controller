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

#include "gecko_btl.hpp"
#include "screen_parser.hpp"
#include "log.h"
#include "zwave_crc16.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>

namespace gecko_btl
{
    namespace
    {
        constexpr std::string_view LOG_TAG = "gecko_btl";

        constexpr std::array<uint8_t, 4> gbl_header_tag = {0xEB, 0x17, 0xA6, 0x03};
        constexpr size_t read_buffer_size               = 256;

        // Menu commands are single bytes, without newline.
        constexpr uint8_t upload_command = '1';
        constexpr uint8_t run_command    = '2';

        constexpr uint8_t xmodem_soh = 0x01;
        constexpr uint8_t xmodem_eot = 0x04;

        // Block: SOH, block number, its complement, data, CRC16 (big endian).
        constexpr size_t block_data_size   = 128;
        constexpr size_t block_header_size = 3;
        constexpr size_t block_crc_size    = 2;
        constexpr size_t block_size        = block_header_size + block_data_size + block_crc_size;
        constexpr uint8_t block_padding    = 0xFF;

        // The block number and its complement add up to this value.
        constexpr uint8_t block_number_sum = 0xFF;

        // The XMODEM CRC starts at 0, not at the CRC16_INIT_VALUE of the Z-Wave frames.
        constexpr uint16_t xmodem_crc_init = 0x0000;

        constexpr std::string_view begin_upload_text    = "begin upload";
        constexpr std::string_view upload_complete_text = "upload complete";
        constexpr std::string_view block_error_prefix   = "block error 0x";
        constexpr std::string_view file_error_prefix    = "file error 0x";

        // The bootloader answers a byte that is not the start of a block with this block error.
        constexpr uint8_t block_header_error_code = 0x21;

        bool is_flow_control(const screen_event &event, uint8_t byte)
        {
            return event.type == screen_event::event_type::flow_control && event.text[0] == static_cast<char>(byte);
        }

        bool is_screen_containing(const screen_event &event, std::string_view text)
        {
            return event.type == screen_event::event_type::screen && event.text.find(text) != std::string::npos;
        }

        // The error line may share its screen with the text before it, so it is searched anywhere in the screen.
        std::optional<result> parse_error_line(const std::string &screen)
        {
            for (const auto &[prefix, status]: {std::pair {block_error_prefix, result_status::block_error}, std::pair {file_error_prefix, result_status::file_error}}) {
                const size_t start = screen.find(prefix);
                if (start != std::string::npos) {
                    uint8_t code = 0;
                    if (std::from_chars(screen.data() + start + prefix.size(), screen.data() + screen.size(), code, 16).ec == std::errc()) {
                        return result {status, code, screen.substr(start)};
                    }
                }
            }
            return std::nullopt;
        }

        result_status to_result_status(io_status status)
        {
            switch (status) {
                case io_status::ok:
                    return result_status::success;
                case io_status::timeout:
                    return result_status::timeout;
                case io_status::error:
                    return result_status::transport_error;
                case io_status::stopped:
                    break;
            }
            return result_status::stopped;
        }

        bool is_retryable(const result &outcome)
        {
            return outcome.status == result_status::timeout || outcome.status == result_status::retry_limit || (outcome.status == result_status::block_error && outcome.code == block_header_error_code);
        }
    }  // namespace

    class gecko_bootloader final : public bootloader
    {
        public:
            explicit gecko_bootloader(transport &byte_transport) : transport_(byte_transport) {}

            bool is_gbl_image(const std::vector<uint8_t> &image) const override;
            result wait_for_menu() override;
            result upload(const std::vector<uint8_t> &image, const progress_callback &progress) override;
            result run() override;

        private:
            using deadline_t    = std::chrono::steady_clock::time_point;
            using event_matcher = std::function<bool(const screen_event &)>;

            result_status next_event(deadline_t deadline, screen_event &event);
            result_status await_event(deadline_t deadline, const event_matcher &matches, screen_event &matched);
            result_status write_bytes(const uint8_t *data, size_t length);
            result await_menu(deadline_t deadline);
            result_status return_to_menu();
            result_status pause(std::chrono::milliseconds duration);
            result upload_attempt(const std::vector<uint8_t> &image, const progress_callback &progress);
            result begin_upload();
            result send_image(const std::vector<uint8_t> &image, const progress_callback &progress);
            result send_block(const uint8_t *block, size_t length);
            result finish_upload();
            result handle_abort();

            transport &transport_;
            screen_parser parser_;
            std::deque<screen_event> pending_events_;
    };

    std::unique_ptr<bootloader> make_gecko_bootloader(transport &byte_transport)
    {
        return std::make_unique<gecko_bootloader>(byte_transport);
    }

    bool gecko_bootloader::is_gbl_image(const std::vector<uint8_t> &image) const
    {
        return image.size() >= gbl_header_tag.size() && std::equal(gbl_header_tag.begin(), gbl_header_tag.end(), image.begin());
    }

    // Returns the oldest event not consumed yet, reading from the transport until the deadline when there is none.
    result_status gecko_bootloader::next_event(deadline_t deadline, screen_event &event)
    {
        std::array<uint8_t, read_buffer_size> buffer;

        while (pending_events_.empty()) {
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
            if (remaining <= std::chrono::milliseconds::zero()) {
                return result_status::timeout;
            }

            size_t received            = 0;
            const result_status status = to_result_status(transport_.read(buffer.data(), buffer.size(), remaining, received));
            if (status != result_status::success) {
                return status;
            }

            for (auto &parsed: parser_.feed(buffer.data(), received)) {
                pending_events_.push_back(std::move(parsed));
            }
        }

        event = std::move(pending_events_.front());
        pending_events_.pop_front();
        return result_status::success;
    }

    // Consumes events up to and including the first one that matches.
    result_status gecko_bootloader::await_event(deadline_t deadline, const event_matcher &matches, screen_event &matched)
    {
        result_status status;
        do {
            status = next_event(deadline, matched);
        } while (status == result_status::success && !matches(matched));
        return status;
    }

    result_status gecko_bootloader::write_bytes(const uint8_t *data, size_t length)
    {
        return to_result_status(transport_.write(data, length));
    }

    result gecko_bootloader::await_menu(deadline_t deadline)
    {
        screen_event menu;
        const result_status status = await_event(deadline, [](const screen_event &event) { return event.type == screen_event::event_type::screen && is_menu(event.text); }, menu);
        return {status, 0, std::move(menu.text)};
    }

    result gecko_bootloader::wait_for_menu()
    {
        result outcome = await_menu(std::chrono::steady_clock::now() + menu_timeout);
        if (outcome.status == result_status::timeout) {
            outcome.status = result_status::no_menu;
        }
        return outcome;
    }

    result gecko_bootloader::run()
    {
        return {write_bytes(&run_command, 1)};
    }

    // Step 6 for the case where ZPC gives up: the bootloader waits for blocks forever until it receives a CAN.
    result_status gecko_bootloader::return_to_menu()
    {
        for (size_t attempt = 0; attempt < max_cancel_attempts; attempt++) {
            sl_log_warning(LOG_TAG.data(), "Sending CAN to return to the bootloader menu (attempt %zu of %zu)", attempt + 1, max_cancel_attempts);
            const result_status written = write_bytes(&xmodem_can, 1);
            if (written != result_status::success) {
                return written;
            }

            const result_status status = await_menu(std::chrono::steady_clock::now() + cancel_menu_timeout).status;
            if (status != result_status::timeout) {
                return status;
            }
        }
        return result_status::stuck_in_bootloader;
    }

    // Reads and discards bytes for the duration, so that no sleep is needed.
    result_status gecko_bootloader::pause(std::chrono::milliseconds duration)
    {
        const auto deadline = std::chrono::steady_clock::now() + duration;
        screen_event ignored;
        result_status status;
        do {
            status = next_event(deadline, ignored);
        } while (status == result_status::success);
        return status == result_status::timeout ? result_status::success : status;
    }

    result gecko_bootloader::upload(const std::vector<uint8_t> &image, const progress_callback &progress)
    {
        for (size_t attempt = 1;; attempt++) {
            const result outcome = upload_attempt(image, progress);
            if (!is_retryable(outcome) || attempt == max_upload_attempts) {
                return outcome;
            }

            sl_log_warning(LOG_TAG.data(), "Upload attempt %zu of %zu failed, retrying", attempt, max_upload_attempts);
            const result_status paused = pause(upload_retry_pause);
            if (paused != result_status::success) {
                return {paused};
            }
        }
    }

    // Steps 2 to 4, then step 6 when ZPC gave up. A bootloader abort is handled where it is detected.
    result gecko_bootloader::upload_attempt(const std::vector<uint8_t> &image, const progress_callback &progress)
    {
        result outcome = begin_upload();
        if (outcome.status == result_status::success) {
            outcome = send_image(image, progress);
        }
        if (outcome.status == result_status::success) {
            outcome = finish_upload();
        }

        if (outcome.status == result_status::timeout || outcome.status == result_status::retry_limit) {
            const result_status menu = return_to_menu();
            if (menu != result_status::success) {
                return {menu};
            }
        }
        return outcome;
    }

    result gecko_bootloader::begin_upload()
    {
        const result_status written = write_bytes(&upload_command, 1);
        if (written != result_status::success) {
            return {written};
        }

        screen_event event;
        const result_status begun = await_event(std::chrono::steady_clock::now() + begin_upload_timeout, [](const screen_event &candidate) { return is_screen_containing(candidate, begin_upload_text); }, event);
        if (begun != result_status::success) {
            return {begun};
        }

        return {await_event(std::chrono::steady_clock::now() + flow_control_timeout, [](const screen_event &candidate) { return is_flow_control(candidate, xmodem_c); }, event)};
    }

    result gecko_bootloader::send_image(const std::vector<uint8_t> &image, const progress_callback &progress)
    {
        uint8_t block_number = 1;
        for (size_t offset = 0; offset < image.size(); offset += block_data_size) {
            std::array<uint8_t, block_size> block;
            block[0] = xmodem_soh;
            block[1] = block_number;
            block[2] = static_cast<uint8_t>(block_number_sum - block_number);

            const size_t data_size = std::min(block_data_size, image.size() - offset);
            uint8_t *const data    = block.data() + block_header_size;
            std::copy_n(image.begin() + offset, data_size, data);
            std::fill(data + data_size, data + block_data_size, block_padding);

            const uint16_t crc                 = zwave_crc16(xmodem_crc_init, data, block_data_size);
            block[block_size - block_crc_size] = static_cast<uint8_t>(crc >> 8);
            block[block_size - 1]              = static_cast<uint8_t>(crc);

            const result outcome = send_block(block.data(), block.size());
            if (outcome.status != result_status::success) {
                return outcome;
            }

            block_number++;
            progress(offset + data_size, image.size());
        }
        return {result_status::success};
    }

    result gecko_bootloader::send_block(const uint8_t *block, size_t length)
    {
        for (size_t sends = 0; sends < max_block_sends; sends++) {
            const result_status written = write_bytes(block, length);
            if (written != result_status::success) {
                return {written};
            }

            const auto deadline = std::chrono::steady_clock::now() + block_response_timeout;
            screen_event event;
            result_status status;
            // Text and extra C are ignored. A NAK leaves the loop with success, a timeout with timeout: both resend.
            while ((status = next_event(deadline, event)) == result_status::success) {
                if (is_flow_control(event, xmodem_ack)) {
                    return {result_status::success};
                }
                if (is_flow_control(event, xmodem_can)) {
                    return handle_abort();
                }
                if (is_flow_control(event, xmodem_nak)) {
                    break;
                }
            }
            if (status != result_status::success && status != result_status::timeout) {
                return {status};
            }
        }
        return {result_status::retry_limit};
    }

    result gecko_bootloader::finish_upload()
    {
        const result_status written = write_bytes(&xmodem_eot, 1);
        if (written != result_status::success) {
            return {written};
        }

        const auto deadline = std::chrono::steady_clock::now() + finish_timeout;
        bool complete       = false;
        bool menu           = false;
        screen_event event;
        while (!complete || !menu) {
            const result_status status = next_event(deadline, event);
            if (status != result_status::success) {
                return {status};
            }
            if (is_flow_control(event, xmodem_can)) {
                return handle_abort();
            }
            complete = complete || is_screen_containing(event, upload_complete_text);
            menu     = menu || (event.type == screen_event::event_type::screen && is_menu(event.text));
        }
        return {result_status::success};
    }

    // The bootloader sent CAN: its error line and its menu follow. Without the menu, recover as if ZPC gave up.
    result gecko_bootloader::handle_abort()
    {
        const auto deadline = std::chrono::steady_clock::now() + cancel_menu_timeout;
        result outcome {result_status::block_error};
        screen_event event;
        while (true) {
            const result_status status = next_event(deadline, event);
            if (status == result_status::timeout) {
                const result_status menu = return_to_menu();
                return menu == result_status::success ? outcome : result {menu};
            }
            if (status != result_status::success) {
                return {status};
            }
            if (event.type != screen_event::event_type::screen) {
                continue;
            }
            if (const auto error = parse_error_line(event.text)) {
                outcome = *error;
            } else if (is_menu(event.text)) {
                return outcome;
            }
        }
    }
}  // namespace gecko_btl
