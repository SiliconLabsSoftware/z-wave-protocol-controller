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

#ifndef OTW_SESSION_HPP
#define OTW_SESSION_HPP

#include "gecko_btl.hpp"
#include "zwave_rx_ncp_link.hpp"
#include <filesystem>

namespace otw
{
    inline constexpr std::chrono::milliseconds application_start_timeout {1000};
    using stop_callback = std::function<bool()>;

    enum class reason {
        success,
        ota_in_progress,
        network_busy,
        already_running,
        resume_failed,
        invalid_image,
        not_supported,
        serial_error,
        stopped,
        no_bootloader,
        timeout,
        retry_limit,
        stuck_in_bootloader,
        application_not_started,
        block_header_error,
        transfer_cancelled,
        gbl_version_unsupported,
        image_checksum_error,
        image_unparsable,
        signature_mismatch,
        no_key,
        image_rejected,
        unknown_block_error,
        unknown_file_error
    };

    struct result {
            reason status = reason::success;
            std::string bootloader_error;
            std::string detail;
            bool ncp_in_bootloader = false;
    };

    class ncp_transport final : public gecko_btl::transport
    {
        public:
            ncp_transport(zwave_component::ncp_link &link, stop_callback stopped);
            gecko_btl::io_status write(const uint8_t *data, size_t length) override;
            gecko_btl::io_status read(uint8_t *buffer, size_t size, std::chrono::milliseconds timeout, size_t &received) override;
            bool stopped() const;

        private:
            zwave_component::ncp_link &link_;
            stop_callback stopped_;
    };

    class session
    {
        public:
            session(zwave_component::ncp_link &link, gecko_btl::bootloader &bootloader, ncp_transport &transport);
            // Prechecks are separate so admission can finish before suspending traffic.
            result prepare(const std::filesystem::path &path, std::vector<uint8_t> &image);
            result execute(const std::vector<uint8_t> &image, const gecko_btl::progress_callback &progress = {}, const std::function<void()> &starting_application = {});

        private:
            result await_application();
            zwave_component::ncp_link &link_;
            gecko_btl::bootloader &bootloader_;
            ncp_transport &transport_;
    };
}  // namespace otw
#endif
