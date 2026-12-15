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

#include <algorithm>
#include <array>

namespace gecko_btl
{
    namespace
    {
        constexpr std::array<uint8_t, 4> gbl_header_tag = {0xEB, 0x17, 0xA6, 0x03};
        constexpr size_t read_buffer_size               = 256;
    }  // namespace

    gecko_bootloader::gecko_bootloader(transport &byte_transport) : transport_(byte_transport) {}

    bool gecko_bootloader::is_gbl_image(const std::vector<uint8_t> &image) const
    {
        return image.size() >= gbl_header_tag.size() && std::equal(gbl_header_tag.begin(), gbl_header_tag.end(), image.begin());
    }

    result gecko_bootloader::wait_for_menu()
    {
        const auto deadline = std::chrono::steady_clock::now() + menu_timeout;
        screen_parser parser;
        std::array<uint8_t, read_buffer_size> buffer;

        while (true) {
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
            if (remaining <= std::chrono::milliseconds::zero()) {
                return {result_status::no_menu};
            }

            size_t received = 0;
            switch (transport_.read(buffer.data(), buffer.size(), remaining, received)) {
                case io_status::ok:
                    break;
                case io_status::timeout:
                    return {result_status::no_menu};
                case io_status::error:
                    return {result_status::transport_error};
                case io_status::stopped:
                    return {result_status::stopped};
            }

            for (auto &event: parser.feed(buffer.data(), received)) {
                if (event.type == screen_event::event_type::screen && is_menu(event.text)) {
                    return {result_status::success, 0, std::move(event.text)};
                }
            }
        }
    }
}  // namespace gecko_btl
