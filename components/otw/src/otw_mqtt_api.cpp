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
}  // namespace otw
