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
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace gecko_btl
{
    /// Time to wait for the bootloader menu after the Serial API reboot request.
    inline constexpr std::chrono::milliseconds menu_timeout = std::chrono::seconds(5);

    /// Time to wait for "begin upload" after the upload command.
    inline constexpr std::chrono::milliseconds begin_upload_timeout = std::chrono::seconds(5);

    /// Time to wait for the XMODEM-CRC request `C` after "begin upload".
    inline constexpr std::chrono::milliseconds flow_control_timeout = std::chrono::seconds(1);

    /// Time to wait for the response to each block.
    inline constexpr std::chrono::milliseconds block_response_timeout = std::chrono::seconds(5);

    /// Number of times a block is sent before the upload gives up.
    inline constexpr size_t max_block_sends = 3;

    /// Time to wait for "upload complete" and the menu after the end of the transfer.
    inline constexpr std::chrono::milliseconds finish_timeout = std::chrono::seconds(1);

    /// Number of times `CAN` is sent to return to the menu.
    inline constexpr size_t max_cancel_attempts = 3;

    /// Time to wait for the menu after the bootloader aborted or after each `CAN`.
    inline constexpr std::chrono::milliseconds cancel_menu_timeout = std::chrono::seconds(4);

    /// Number of times the whole upload is attempted.
    inline constexpr size_t max_upload_attempts = 3;

    /// Pause between two upload attempts.
    inline constexpr std::chrono::milliseconds upload_retry_pause = std::chrono::milliseconds(250);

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
        no_menu,              ///< The bootloader menu did not appear in time.
        timeout,              ///< The bootloader did not answer in time.
        retry_limit,          ///< A block was not acknowledged after the maximum number of sends.
        stuck_in_bootloader,  ///< The menu did not return after the maximum number of `CAN`.
        block_error,          ///< The bootloader reported a block error, see code.
        file_error,           ///< The bootloader reported a file error, see code.
        transport_error,      ///< The transport reported a read or write error.
        stopped               ///< The transport reported that ZPC is being stopped.
    };

    struct result {
            result_status status;
            uint8_t code = 0;  ///< Error code of the bootloader, when the bootloader reported one.
            std::string line;  ///< Raw bootloader text that ended the call.
    };

    /// Called after each acknowledged block with the acknowledged and total image bytes.
    using progress_callback = std::function<void(size_t sent_bytes, size_t total_bytes)>;

    class bootloader
    {
        public:
            virtual ~bootloader() = default;

            /// @return true if the image starts with the GBL header tag.
            virtual bool is_gbl_image(const std::vector<uint8_t> &image) const = 0;

            /// Wait for the bootloader menu. Writes nothing to the transport.
            virtual result wait_for_menu() = 0;

            /// Upload the image from the menu, with the return to the menu and the whole-upload retries.
            virtual result upload(const std::vector<uint8_t> &image, const progress_callback &progress) = 0;

            /// Send the run command. Writes only the command byte.
            virtual result run() = 0;
    };

    /// Create the Gecko bootloader protocol implementation on top of the given transport.
    std::unique_ptr<bootloader> make_gecko_bootloader(transport &byte_transport);
}  // namespace gecko_btl

#endif
