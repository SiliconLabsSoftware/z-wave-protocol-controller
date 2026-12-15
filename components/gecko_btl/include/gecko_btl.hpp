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

/**
 * @file gecko_btl.hpp
 * @brief Gecko bootloader protocol over a caller-provided byte transport.
 */

#ifndef GECKO_BTL_HPP
#define GECKO_BTL_HPP

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace gecko_btl
{
    /// Time to wait for the bootloader menu after the Serial API reboot request.
    inline constexpr std::chrono::milliseconds menu_timeout = std::chrono::seconds(5);

    enum class io_status {
        ok,
        timeout,  ///< The whole timeout elapsed without a byte.
        error,    ///< Read or write failure, for example a hung-up port.
        stopped   ///< ZPC is being stopped.
    };

    /**
     * @brief Byte transport to the bootloader, implemented by the caller.
     */
    class transport
    {
        public:
            virtual ~transport() = default;

            virtual io_status write(const uint8_t *data, size_t length) = 0;

            /**
             * @brief Read up to @p size bytes.
             * @param received Number of bytes stored in @p buffer, valid when ok is returned.
             */
            virtual io_status read(uint8_t *buffer, size_t size, std::chrono::milliseconds timeout, size_t &received) = 0;
    };

    enum class result_status {
        success,
        no_menu,          ///< The bootloader menu did not appear in time.
        transport_error,  ///< The transport reported a read or write error.
        stopped           ///< The transport reported that ZPC is being stopped.
    };

    struct result {
            result_status status;
            uint8_t code = 0;  ///< Error code of the bootloader, when the bootloader reported one.
            std::string line;  ///< Raw bootloader text that ended the call.
    };

    class bootloader
    {
        public:
            virtual ~bootloader() = default;

            /// @return true if the image starts with the GBL header tag.
            virtual bool is_gbl_image(const std::vector<uint8_t> &image) const = 0;

            /// Wait for the bootloader menu. Writes nothing to the transport.
            virtual result wait_for_menu() = 0;
    };

    class gecko_bootloader : public bootloader
    {
        public:
            explicit gecko_bootloader(transport &byte_transport);

            bool is_gbl_image(const std::vector<uint8_t> &image) const override;
            result wait_for_menu() override;

        private:
            transport &transport_;
    };
}  // namespace gecko_btl

#endif
