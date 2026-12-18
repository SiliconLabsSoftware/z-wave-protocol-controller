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

#ifndef OTW_COORDINATOR_HPP
#define OTW_COORDINATOR_HPP

#include "component_connector.hpp"
#include "component_connector_common_events.hpp"
#include "otw_mqtt_api.hpp"
#include <condition_variable>
#include <chrono>

namespace otw
{
    struct coordinator_settings {
            std::filesystem::path image_directory;
            size_t max_image_size;
            bool auto_update = false;
            std::filesystem::path image_path;
            std::chrono::seconds auto_update_delay {20};
    };

    class coordinator final : public Initializable, public threading::threading, public update_requests
    {
        public:
            using bootloader_factory = std::function<std::unique_ptr<gecko_btl::bootloader>(gecko_btl::transport &)>;
            coordinator(zwave_component::ncp_link &link,
                        std::function<coordinator_settings()> settings,
                        std::function<bool()> network_busy,
                        std::function<void()> connection_lost,
                        bootloader_factory make_bootloader                         = gecko_btl::make_gecko_bootloader,
                        std::function<std::chrono::steady_clock::time_point()> now = std::chrono::steady_clock::now);
            ~coordinator() override;

            sl_status_t initialize() override;
            int shutdown() override;
            std::string name() const override;
            std::optional<ncp_info> info() override;
            void request_start(std::string image_name, std::function<void(admission_status)> reply) override;

        private:
            using event = zwave_command_class::component_connector_common_events_t;

            struct start_request {
                    std::string image_name;
                    std::function<void(admission_status)> reply;
                    bool automatic = false;
            };

            struct flush_report {
                    std::mutex mutex;
                    std::condition_variable ready;
                    bool waiting = false;
                    std::optional<bool> sessions_remained;
            };

            struct request_completion {
                    std::optional<admission_status> refusal;
                    bool reopen_mqtt = false;
            };

            void run() override;
            void check_auto_update();
            void publish_outcome(bool automatic, const result &outcome, const std::optional<ncp_info> &versions = {});
            coordinator_settings config_;
            bool auto_armed_ = false;
            std::optional<std::chrono::steady_clock::time_point> auto_deadline_;
            bool stopped() const;
            void handle_request(const start_request &request);
            void finish_request(const start_request &request, const request_completion &completion, bool &owns_pending);
            request_completion update(const start_request &request);
            admission_status check_activity();
            std::optional<bool> query(event request);
            std::optional<sl_status_t> send(event request);
            bool enable_filter();
            void disable_filter();
            std::optional<bool> flush_tx();
            std::optional<ncp_info> update_info();

            zwave_component::ncp_link &link_;
            std::function<coordinator_settings()> settings_;
            std::function<bool()> network_busy_;
            std::function<void()> connection_lost_;
            component_connector connector_;
            std::shared_ptr<flush_report> flush_ = std::make_shared<flush_report>();
            ncp_transport transport_;
            bootloader_factory make_bootloader_;
            std::function<std::chrono::steady_clock::time_point()> now_;
            std::optional<filesystem_image_store> images_;
            std::optional<OTWMqttApi> mqtt_api_;
            ::threading::safe_queue<start_request> requests_;
            bool filter_may_be_enabled_ = false;  // Owned by the worker.
            bool admitted_              = false;  // Owned by the worker.
            std::atomic<bool> request_pending_ {false};
            std::mutex info_mutex_;
            std::optional<ncp_info> info_;
    };

    std::unique_ptr<Initializable> make_coordinator();
}  // namespace otw

#endif  // OTW_COORDINATOR_HPP
