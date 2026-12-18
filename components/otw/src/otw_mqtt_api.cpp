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

#include "otw_mqtt_api.hpp"
#include "nlohmann/json.hpp"
namespace otw
{
    using nlohmann::json;
    namespace
    {
        json versions_json(const ncp_info &info)
        {
            const auto &chip     = info.chip;
            const auto &protocol = info.protocol;
            return {{"chip_type", chip.chip_type},
                    {"chip_revision", chip.chip_revision},
                    {"application_version", std::to_string(chip.version_major) + "." + std::to_string(chip.version_minor)},
                    {"protocol_version", std::to_string(protocol.major_version) + "." + std::to_string(protocol.minor_version) + "." + std::to_string(protocol.revision_version)},
                    {"protocol_build_number", protocol.build_number},
                    {"manufacturer_id", chip.manufacturer_id},
                    {"product_type", chip.product_type},
                    {"product_id", chip.product_id}};
        }
        const char *reason_name(reason status)
        {
            switch (status) {
                case reason::success:
                    return "success";
                case reason::ota_in_progress:
                    return "ota_in_progress";
                case reason::network_busy:
                    return "network_busy";
                case reason::already_running:
                    return "already_running";
                case reason::resume_failed:
                    return "resume_failed";
                case reason::invalid_image:
                    return "invalid_image";
                case reason::not_supported:
                    return "not_supported";
                case reason::serial_error:
                    return "serial_error";
                case reason::stopped:
                    return "stopped";
                case reason::no_bootloader:
                    return "no_bootloader";
                case reason::timeout:
                    return "timeout";
                case reason::retry_limit:
                    return "retry_limit";
                case reason::stuck_in_bootloader:
                    return "stuck_in_bootloader";
                case reason::application_not_started:
                    return "application_not_started";
                case reason::block_header_error:
                    return "block_header_error";
                case reason::transfer_cancelled:
                    return "transfer_cancelled";
                case reason::gbl_version_unsupported:
                    return "gbl_version_unsupported";
                case reason::image_checksum_error:
                    return "image_checksum_error";
                case reason::image_unparsable:
                    return "image_unparsable";
                case reason::signature_mismatch:
                    return "signature_mismatch";
                case reason::no_key:
                    return "no_key";
                case reason::image_rejected:
                    return "image_rejected";
                case reason::unknown_block_error:
                    return "unknown_block_error";
                case reason::unknown_file_error:
                    return "unknown_file_error";
            }
            return "serial_error";
        }
        const char *admission_reason(admission_status status)
        {
            switch (status) {
                case admission_status::accepted:
                    return "accepted";
                case admission_status::already_running:
                    return "already_running";
                case admission_status::image_not_found:
                    return "image_not_found";
                case admission_status::invalid_image:
                    return "invalid_image";
                case admission_status::not_supported:
                    return "not_supported";
                case admission_status::ota_in_progress:
                    return "ota_in_progress";
                case admission_status::network_busy:
                    return "network_busy";
                case admission_status::serial_error:
                    return "serial_error";
            }
            return "invalid_image";
        }
        json admission_report(admission_status status)
        {
            if (status == admission_status::accepted) {
                return {{"status", "success"}};
            }
            json response {{"status", "fail"}, {"reason", admission_reason(status)}};
            if (status == admission_status::ota_in_progress) {
                response["detail"] = "Abort the end-node OTA via OTA/Abort first.";
            }
            return response;
        }
        json completion_report(const result &outcome, const std::optional<ncp_info> &versions)
        {
            json response {{"status", outcome.status == reason::success ? "success" : "fail"}};
            if (outcome.status == reason::success) {
                if (versions) {
                    const auto fields = versions_json(*versions);
                    for (const auto *key: {"application_version", "protocol_version", "protocol_build_number"}) {
                        response[key] = fields[key];
                    }
                }
            } else {
                response["reason"] = reason_name(outcome.status);
                response["detail"] = outcome.detail;
                if (!outcome.bootloader_error.empty()) {
                    response["bootloader_error"] = outcome.bootloader_error;
                }
            }
            if (outcome.ncp_in_bootloader) {
                response["ncp_in_bootloader"] = true;
            }
            return response;
        }
        json report(image_status status)
        {
            if (status == image_status::success) {
                return {{"status", "success"}};
            }
            const char *reason = "write_failed";
            switch (status) {
                case image_status::invalid_image_name:
                    reason = "invalid_image_name";
                    break;
                case image_status::image_too_large:
                    reason = "image_too_large";
                    break;
                case image_status::image_not_found:
                    reason = "image_not_found";
                    break;
                default:
                    break;
            }
            return {{"status", "fail"}, {"reason", reason}};
        }
    }  // namespace
    void OTWMqttApi::setup_mqtt_api()
    {
        subscribe_topic("OTW/Info", [this](const auto &, const auto &) { on_info(); });
        subscribe_topic("OTW/Start", [this](const auto &, const auto &message) { on_start(message); });
        subscribe_topic("OTW/UploadImage", [this](const auto &t, const auto &m) { on_upload_image(t, m); });
        subscribe_topic("OTW/ListImages", [this](const auto &t, const auto &m) { on_list_images(t, m); });
        subscribe_topic("OTW/RemoveImage", [this](const auto &t, const auto &m) { on_remove_image(t, m); });
    }
    void OTWMqttApi::on_upload_image(const std::string & /*topic*/, const std::string &message)
    {
        auto status = image_status::write_failed;
        try {
            auto payload = json::parse(message);
            if (!payload.is_object() || !payload.contains("image_name") || !payload["image_name"].is_string() || !image_store::valid_name(payload["image_name"].get<std::string>())) {
                status = image_status::invalid_image_name;
            } else if (payload.contains("data") && payload["data"].is_array()) {
                const auto &data = payload["data"];
                if (data.size() > images.max_image_size()) {
                    status = image_status::image_too_large;
                } else {
                    bool valid = true;
                    for (const auto &byte: data) {
                        if (!byte.is_number_integer() || byte < 0 || byte > 255) {
                            valid = false;
                            break;
                        }
                    }
                    if (valid && !data.empty()) {
                        status = images.store(payload["image_name"].get<std::string>(), data.get<std::vector<uint8_t>>());
                    }
                }
            }
        } catch (const json::exception &) {
        }
        publish_report("OTW/UploadImage/Report", report(status).dump(), false);
    }
    void OTWMqttApi::on_list_images(const std::string & /*topic*/, const std::string & /*message*/)
    {
        publish_report("OTW/ListImages/Report", json {{"images", images.list()}}.dump(), false);
    }
    void OTWMqttApi::on_remove_image(const std::string & /*topic*/, const std::string &message)
    {
        auto status = image_status::invalid_image_name;
        try {
            auto payload = json::parse(message);
            if (payload.is_object() && payload.contains("image_name") && payload["image_name"].is_string()) {
                status = images.remove(payload["image_name"].get<std::string>());
            }
        } catch (const json::exception &) {
        }
        publish_report("OTW/RemoveImage/Report", report(status).dump(), false);
    }
    void OTWMqttApi::on_info()
    {
        const auto snapshot = requests_.info();
        json response       = snapshot ? versions_json(*snapshot) : json {{"status", "fail"}, {"reason", "info_unavailable"}};
        {
            std::lock_guard lock(outcome_mutex_);
            response["last_outcome"] = last_outcome_ ? completion_report(*last_outcome_, last_versions_) : json(nullptr);
        }
        publish_report("OTW/Info/Report", response.dump(-1, ' ', false, json::error_handler_t::replace), false);
    }

    void OTWMqttApi::on_start(const std::string &message)
    {
        std::string name;
        try {
            const auto payload = json::parse(message);
            if (payload.is_object() && payload.contains("image_name") && payload["image_name"].is_string()) {
                name = payload["image_name"].get<std::string>();
            }
        } catch (const json::exception &) {
        }
        // Malformed/unsafe names are invalid_image; only the coordinator can
        // distinguish a valid missing filename from an unusable GBL image.
        if (!image_store::valid_name(name)) {
            publish_report("OTW/Start/Report", admission_report(admission_status::invalid_image).dump(), false);
            return;
        }
        requests_.request_start(std::move(name), [](admission_status status) { publish_report("OTW/Start/Report", admission_report(status).dump(), false); });
    }

    void OTWMqttApi::publish_progress(update_state state, size_t sent_bytes, size_t total_bytes)
    {
        const char *name = "uploading";
        switch (state) {
            case update_state::suspending_zwave_api:
                name = "suspending_zwave_api";
                break;
            case update_state::entering_bootloader:
                name = "entering_bootloader";
                break;
            case update_state::uploading:
                break;
            case update_state::starting_application:
                name = "starting_application";
                break;
            case update_state::resuming_zwave_api:
                name = "resuming_zwave_api";
                break;
        }
        // Convert before multiplying to avoid size_t overflow on large inputs.
        const auto percentage = total_bytes == 0 ? 0 : static_cast<unsigned>(100.0L * std::min(sent_bytes, total_bytes) / total_bytes);
        publish_report("OTW/Progress/Report", json {{"state", name}, {"sent_bytes", sent_bytes}, {"total_bytes", total_bytes}, {"percentage", percentage}}.dump(), false);
    }

    void OTWMqttApi::publish_completion(const result &outcome, const std::optional<ncp_info> &versions)
    {
        // A forced stop must not overwrite the previous outcome or emit a final report.
        if (outcome.status == reason::stopped) {
            return;
        }
        const auto serialized = completion_report(outcome, versions).dump(-1, ' ', false, json::error_handler_t::replace);
        {
            std::lock_guard lock(outcome_mutex_);
            last_outcome_  = outcome;
            last_versions_ = versions;
        }
        publish_report("OTW/Progress/Report", serialized, false);
    }
}  // namespace otw
