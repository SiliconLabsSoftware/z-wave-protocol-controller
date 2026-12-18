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

#ifndef OTW_MQTT_API_HPP
#define OTW_MQTT_API_HPP

#include "mqtt_api_base.hpp"
#include "otw_image_store.hpp"
#include "otw_session.hpp"
#include <mutex>
#include <optional>

namespace otw
{
    struct ncp_info {
            zwapi_chip_data_t chip {};
            zwapi_protocol_version_information_t protocol {};
    };

    enum class admission_status { accepted, already_running, image_not_found, invalid_image, not_supported, ota_in_progress, network_busy, serial_error };
    class update_requests
    {
        public:
            virtual ~update_requests() = default;
            // No hardware I/O: return a snapshot maintained by the coordinator.
            virtual std::optional<ncp_info> info() = 0;
            // Enqueue admission/prechecks on the worker and return immediately.
            // Resolve the validated filename within the configured store. Invoke
            // reply exactly once before progress or completion. Reply already_running
            // if another request holds the reservation. Stopped requests are dropped.
            // The incoming MQTT filter drops commands before this boundary.
            // Admission replies do not capture the API; report callbacks must
            // not outlive the API.
            virtual void request_start(std::string image_name, std::function<void(admission_status)> reply) = 0;
    };
    enum class update_state { suspending_zwave_api, entering_bootloader, uploading, starting_application, resuming_zwave_api };

    // The owner must outlive subscriptions, as for the other component MQTT APIs.
    class OTWMqttApi : public zwave_command_class::MqttApiBase
    {
        public:
            OTWMqttApi(image_store &store, update_requests &requests) : images(store), requests_(requests) {}
            void setup_mqtt_api() override;
            static void publish_progress(update_state state, size_t sent_bytes, size_t total_bytes);
            // Publish attempted updates after the reconnect attempt. Auto-update
            // admission refusals may publish immediately without reconnect. The API
            // remembers the same outcome exposed by Info until process restart.
            void publish_completion(const result &outcome, const std::optional<ncp_info> &versions = {});

        private:
            void on_upload_image(const std::string &topic, const std::string &message);
            void on_list_images(const std::string &topic, const std::string &message);
            void on_remove_image(const std::string &topic, const std::string &message);
            void on_info();
            void on_start(const std::string &message);
            image_store &images;
            update_requests &requests_;
            std::mutex outcome_mutex_;
            std::optional<result> last_outcome_;
            std::optional<ncp_info> last_versions_;
    };
}  // namespace otw

#endif  // OTW_MQTT_API_HPP
