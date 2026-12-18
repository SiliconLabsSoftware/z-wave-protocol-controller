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

#include "screen_parser.hpp"

#include <string_view>

namespace gecko_btl
{
    namespace
    {
        constexpr std::string_view menu_prompt = "BL >";
        constexpr char line_break[]            = "\r\n";

        // The bootloader prints "block error 0x" and "file error 0x", then a NUL, then the code and CRLF.
        constexpr std::string_view error_code_prefix = "error 0x";

        bool is_flow_control(uint8_t byte)
        {
            return byte == xmodem_c || byte == xmodem_ack || byte == xmodem_nak || byte == xmodem_can;
        }
    }  // namespace

    std::vector<screen_event> screen_parser::feed(const uint8_t *data, size_t length)
    {
        std::vector<screen_event> events;
        for (size_t i = 0; i < length; i++) {
            const uint8_t byte = data[i];
            if (byte == 0) {
                if (text_.ends_with(error_code_prefix)) {
                    error_line_open_ = true;
                } else {
                    end_screen(events);
                }
            } else if (text_.empty() && is_flow_control(byte)) {
                events.push_back({screen_event::event_type::flow_control, std::string(1, static_cast<char>(byte))});
            } else {
                text_ += static_cast<char>(byte);
                if (error_line_open_ && byte == '\n') {
                    end_screen(events);
                }
            }
        }
        return events;
    }

    void screen_parser::end_screen(std::vector<screen_event> &events)
    {
        error_line_open_ = false;
        const auto first = text_.find_first_not_of(line_break);
        if (first != std::string::npos) {
            events.push_back({screen_event::event_type::screen, text_.substr(first, text_.find_last_not_of(line_break) - first + 1)});
        }
        text_.clear();
    }

    bool is_menu(const std::string &screen)
    {
        return screen.find(menu_prompt) != std::string::npos;
    }
}  // namespace gecko_btl
