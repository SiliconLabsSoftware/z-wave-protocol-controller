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

#ifndef GECKO_BTL_SCREEN_PARSER_HPP
#define GECKO_BTL_SCREEN_PARSER_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace gecko_btl
{
    inline constexpr uint8_t xmodem_ack = 0x06;
    inline constexpr uint8_t xmodem_nak = 0x15;
    inline constexpr uint8_t xmodem_can = 0x18;
    inline constexpr uint8_t xmodem_c   = 'C';

    struct screen_event {
            enum class event_type {
                screen,       ///< NUL-terminated text, or an error line, without leading and trailing CR and LF.
                flow_control  ///< A single flow-control byte, stored in text.
            };

            event_type type;
            std::string text;
    };

    /// Splits the bootloader byte stream into screens and flow-control bytes. Tolerates partial reads.
    class screen_parser
    {
        public:
            std::vector<screen_event> feed(const uint8_t *data, size_t length);

        private:
            void end_screen(std::vector<screen_event> &events);

            std::string text_;
            bool error_line_open_ = false;
    };

    bool is_menu(const std::string &screen);
}  // namespace gecko_btl

#endif
