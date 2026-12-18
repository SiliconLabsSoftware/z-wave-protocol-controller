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

#include "otw_session.hpp"
#include "zwapi_func_ids.h"
#include "zwapi_session.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <limits>

namespace otw
{
    static result map_result(const gecko_btl::result &outcome)
    {
        using s            = gecko_btl::result_status;
        reason status      = reason::serial_error;
        const char *detail = "The bootloader returned an unexpected status.";
        switch (outcome.status) {
            case s::success:
                return {};
            case s::no_menu:
                status = reason::no_bootloader;
                detail = "The bootloader menu did not appear.";
                break;
            case s::timeout:
                status = reason::timeout;
                detail = "The bootloader did not answer in time.";
                break;
            case s::retry_limit:
                status = reason::retry_limit;
                detail = "The block retry limit was reached.";
                break;
            case s::stuck_in_bootloader:
                return {reason::stuck_in_bootloader, {}, "The bootloader menu did not return.", true};
            case s::transport_error:
                status = reason::serial_error;
                detail = "Serial communication failed.";
                break;
            case s::stopped:
                status = reason::stopped;
                detail = "The update was stopped.";
                break;
            case s::block_error:
                switch (outcome.code) {
                    case 0x21:
                        status = reason::block_header_error;
                        detail = "The block header was invalid.";
                        break;
                    case 0x18:
                        status = reason::transfer_cancelled;
                        detail = "The transfer was cancelled or the image was incomplete.";
                        break;
                    default:
                        status = reason::unknown_block_error;
                        detail = "The bootloader reported an unknown block error.";
                        break;
                }
                break;
            case s::file_error:
                switch (outcome.code) {
                    case 0x41:
                        status = reason::gbl_version_unsupported;
                        detail = "The GBL format version is unsupported.";
                        break;
                    case 0x43:
                        status = reason::image_checksum_error;
                        detail = "The image checksum failed.";
                        break;
                    case 0x44:
                        status = reason::image_unparsable;
                        detail = "The image could not be parsed.";
                        break;
                    case 0x45:
                        status = reason::signature_mismatch;
                        detail = "The image signature does not match the controller key.";
                        break;
                    case 0x4f:
                        status = reason::invalid_image;
                        detail = "The file is not a valid upgrade image.";
                        break;
                    case 0x50:
                        status = reason::no_key;
                        detail = "The bootloader has no valid key for the image.";
                        break;
                    case 0x18:
                        status = reason::image_rejected;
                        detail = "The bootloader rejected the image.";
                        break;
                    default:
                        status = reason::unknown_file_error;
                        detail = "The bootloader reported an unknown file error.";
                        break;
                }
                break;
        }
        return {status, outcome.status == s::block_error || outcome.status == s::file_error ? outcome.line : std::string {}, detail};
    }

    ncp_transport::ncp_transport(zwave_component::ncp_link &link, stop_callback stopped) : link_(link), stopped_(std::move(stopped)) {}
    bool ncp_transport::stopped() const
    {
        return stopped_ && stopped_();
    }

    gecko_btl::io_status ncp_transport::write(const uint8_t *data, size_t length)
    {
        if (stopped()) {
            return gecko_btl::io_status::stopped;
        }
        const auto status = link_.write(data, length);
        if (stopped()) {
            return gecko_btl::io_status::stopped;
        }
        return status == SL_STATUS_OK ? gecko_btl::io_status::ok : gecko_btl::io_status::error;
    }

    gecko_btl::io_status ncp_transport::read(uint8_t *buffer, size_t size, std::chrono::milliseconds timeout, size_t &received)
    {
        received            = 0;
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        auto budget         = timeout;
        do {
            if (stopped()) {
                return gecko_btl::io_status::stopped;
            }
            const auto remaining = std::min(budget, std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()));
            if (remaining.count() <= 0) {
                return gecko_btl::io_status::timeout;
            }
            const auto slice = std::min(remaining, std::chrono::milliseconds(100));
            const int count  = link_.read(buffer, size, static_cast<uint32_t>(slice.count()));
            if (stopped()) {
                return gecko_btl::io_status::stopped;
            }
            if (count < 0 || static_cast<size_t>(count) > size) {
                return gecko_btl::io_status::error;
            }
            if (count > 0) {
                received = static_cast<size_t>(count);
                return gecko_btl::io_status::ok;
            }
            budget -= slice;
        } while (true);
    }

    session::session(zwave_component::ncp_link &link, gecko_btl::bootloader &bootloader, ncp_transport &transport) : link_(link), bootloader_(bootloader), transport_(transport) {}

    result session::prepare(const std::filesystem::path &path, std::vector<uint8_t> &image)
    {
        image.clear();
        if (transport_.stopped()) {
            return map_result({gecko_btl::result_status::stopped});
        }
        std::error_code error;
        if (path.extension() != ".gbl" || !std::filesystem::is_regular_file(path, error)) {
            return {reason::invalid_image, {}, "The image must be a regular GBL file."};
        }
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        if (!file) {
            return {reason::invalid_image, {}, "The image could not be opened."};
        }
        const auto length = file.tellg();
        if (length <= 0 || static_cast<uintmax_t>(length) > std::numeric_limits<size_t>::max() || length > std::numeric_limits<std::streamsize>::max()) {
            return {reason::invalid_image, {}, "The image is empty or unreadable."};
        }
        std::vector<uint8_t> candidate(static_cast<size_t>(length));
        file.seekg(0);
        file.read(reinterpret_cast<char *>(candidate.data()), length);
        if (!file || !bootloader_.is_gbl_image(candidate)) {
            return {reason::invalid_image, {}, "The image is empty, unreadable or has no GBL header."};
        }
        zwapi_chip_data_t chip {};
        zwapi_protocol_version_information_t protocol {};
        const auto status = link_.info(chip, protocol);
        if (transport_.stopped()) {
            return map_result({gecko_btl::result_status::stopped});
        }
        if (status != SL_STATUS_OK) {
            return {reason::serial_error, {}, "Controller information could not be read."};
        }
        if (chip.chip_type < 7) {
            return {reason::not_supported, {}, "The controller does not support Gecko OTW updates."};
        }
        image = std::move(candidate);
        return {};
    }

    result session::execute(const std::vector<uint8_t> &image, const gecko_btl::progress_callback &progress, const std::function<void()> &starting_application)
    {
        using s = gecko_btl::result_status;
        if (transport_.stopped()) {
            return map_result({s::stopped});
        }
        const auto entered = link_.enter_bootloader();
        if (transport_.stopped()) {
            return map_result({s::stopped});
        }
        if (entered != SL_STATUS_OK) {
            return {entered == SL_STATUS_NOT_SUPPORTED ? reason::not_supported : reason::serial_error, {}, "Could not enter the bootloader."};
        }
        const auto menu = bootloader_.wait_for_menu();
        if (menu.status != s::success) {
            return map_result(menu);
        }
        const gecko_btl::progress_callback observer = progress ? progress : [](size_t, size_t) {
        };
        auto outcome                                = map_result(bootloader_.upload(image, observer));
        if (outcome.status == reason::stopped || outcome.status == reason::serial_error || outcome.status == reason::stuck_in_bootloader || outcome.status == reason::no_bootloader) {
            return outcome;
        }
        if (starting_application) {
            starting_application();
        }
        const auto run = map_result(bootloader_.run());
        if (run.status == reason::stopped) {
            return run;
        }
        if (run.status != reason::success) {
            return outcome.status == reason::success ? run : outcome;
        }
        const auto application = await_application();
        if (application.status == reason::stopped) {
            return application;
        }
        if (outcome.status == reason::success) {
            return application;
        }
        outcome.ncp_in_bootloader = application.ncp_in_bootloader;
        return outcome;
    }

    result session::await_application()
    {
        const auto deadline = std::chrono::steady_clock::now() + application_start_timeout;
        std::vector<uint8_t> frame;
        std::string prompt;
        std::array<uint8_t, 256> buffer {};
        while (true) {
            const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
            if (remaining.count() <= 0) {
                return {};
            }
            size_t received   = 0;
            const auto status = transport_.read(buffer.data(), buffer.size(), remaining, received);
            if (status == gecko_btl::io_status::timeout) {
                // Silence leaves application recovery to the coordinator reconnect.
                return {};
            }
            if (status != gecko_btl::io_status::ok) {
                return map_result({status == gecko_btl::io_status::stopped ? gecko_btl::result_status::stopped : gecko_btl::result_status::transport_error});
            }
            for (size_t i = 0; i < received; ++i) {
                const auto byte = buffer[i];
                if (frame.empty() && byte != SOF) {
                    prompt += static_cast<char>(byte);
                    if (prompt.size() > 4) {
                        prompt.erase(0, 1);
                    }
                    if (prompt == "BL >") {
                        return {reason::application_not_started, {}, "The application returned to the bootloader.", true};
                    }
                    continue;
                }
                prompt.clear();
                frame.push_back(byte);
                if (frame.size() == 2 && byte < 3) {
                    frame.clear();
                    continue;
                }
                if (frame.size() < 2 || frame.size() != static_cast<size_t>(frame[1]) + 2) {
                    continue;
                }
                uint8_t checksum = 0xff;
                for (size_t j = 1; j < frame.size(); ++j) {
                    checksum ^= frame[j];
                }
                const bool started = frame[2] == FRAME_TYPE_REQUEST && frame[3] == FUNC_ID_SERIAL_API_STARTED;
                if (started) {
                    const uint8_t response = checksum == 0 ? ACK : NAK;
                    const auto written     = transport_.write(&response, 1);
                    if (written != gecko_btl::io_status::ok) {
                        return map_result({written == gecko_btl::io_status::stopped ? gecko_btl::result_status::stopped : gecko_btl::result_status::transport_error});
                    }
                    if (checksum == 0) {
                        return {};
                    }
                }
                frame.clear();
            }
        }
    }
}  // namespace otw
