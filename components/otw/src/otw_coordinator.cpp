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

#include "otw_coordinator.hpp"
#include "component_connector_types.hpp"
#include "log.h"

#include <thread>
#include <variant>

namespace otw
{
    namespace
    {
        constexpr char log_tag[] = "otw";
        constexpr std::chrono::milliseconds wait_slice {20};

        template<typename T> std::optional<T> wait_for(std::future<T> future, const stop_callback &stopped)
        {
            while (!stopped()) {
                if (future.wait_for(wait_slice) == std::future_status::ready) {
                    return future.get();
                }
            }
            return {};
        }
    }  // namespace

    coordinator::coordinator(zwave_component::ncp_link &link, std::function<coordinator_settings()> settings, std::function<bool()> network_busy, std::function<void()> connection_lost, bootloader_factory make_bootloader) :
      threading::threading("NCP firmware update"), link_(link), settings_(std::move(settings)), network_busy_(std::move(network_busy)), connection_lost_(std::move(connection_lost)), transport_(link_, [this] { return stopped(); }), make_bootloader_(std::move(make_bootloader))
    {}

    coordinator::~coordinator()
    {
        stop();
    }

    sl_status_t coordinator::initialize()
    {
        const auto config = settings_();
        image_directory_  = config.image_directory;
        images_.emplace(image_directory_, config.max_image_size);
        mqtt_api_.emplace(*images_, *this);
        update_info();

        using payload = zwave_command_class::component_connector_tx_queue_flush_complete_payload_t;
        connector_.connect_typed<event, payload>(event::COMPONENT_CONNECTOR_TX_QUEUE_FLUSH_COMPLETE, [report = std::weak_ptr(flush_)](const payload &event_report) {
            if (const auto state = report.lock()) {
                std::lock_guard lock(state->mutex);
                if (state->waiting) {
                    state->sessions_remained = event_report.sessions_remained;
                    state->ready.notify_one();
                }
            }
            return SL_STATUS_OK;
        });
        mqtt_api_->setup_mqtt_api();
        return SL_STATUS_OK;
    }

    int coordinator::shutdown()
    {
        stop();
        return 0;
    }

    std::string coordinator::name() const
    {
        return "NCP firmware update";
    }

    bool coordinator::stopped() const
    {
        return should_stop() || threading::threading::is_kill_switch_activated();
    }

    std::optional<ncp_info> coordinator::info()
    {
        std::lock_guard lock(info_mutex_);
        return info_;
    }

    std::optional<ncp_info> coordinator::update_info()
    {
        ncp_info snapshot;
        const auto status = link_.info(snapshot.chip, snapshot.protocol);
        std::lock_guard lock(info_mutex_);
        info_ = status == SL_STATUS_OK ? std::optional(snapshot) : std::nullopt;
        return info_;
    }

    void coordinator::request_start(std::string image_name, std::function<void(admission_status)> reply)
    {
        if (stopped() || request_pending_.exchange(true)) {
            return;
        }
        requests_.push({std::move(image_name), std::move(reply)});
    }

    void coordinator::run()
    {
        if (const auto request = requests_.pop(wait_slice.count()); request && !stopped()) {
            const auto completion = update(*request);
            request_pending_      = false;
            if (completion.reopen_mqtt && !stopped()) {
                disable_filter();
            }
            if (completion.refusal && !stopped()) {
                request->reply(*completion.refusal);
            }
        }
    }

    std::optional<bool> coordinator::query(event request)
    {
        if (stopped()) {
            return {};
        }
        auto reply = wait_for(connector_.fire_event_async<std::monostate, bool>(static_cast<uint32_t>(request), {}), [this] { return stopped(); });
        if (reply && reply->first == SL_STATUS_OK) {
            return reply->second;
        }
        return {};
    }

    std::optional<sl_status_t> coordinator::send(event request)
    {
        if (stopped()) {
            return {};
        }
        return wait_for(connector_.fire_event_async(static_cast<uint32_t>(request), std::monostate {}), [this] { return stopped(); });
    }

    admission_status coordinator::check_activity()
    {
        const auto ota_active = query(event::COMPONENT_CONNECTOR_OTA_HAS_ACTIVE_SESSION);
        if (ota_active.value_or(false)) {
            sl_log_warning(log_tag, "NCP firmware update refused. Abort the end-node OTA via OTA/Abort first.");
            return admission_status::ota_in_progress;
        }
        return ota_active && !network_busy_() ? admission_status::accepted : admission_status::network_busy;
    }

    bool coordinator::enable_filter()
    {
        while (!stopped()) {
            const auto enabled = query(event::COMPONENT_CONNECTOR_MQTT_REQUEST_FILTER_ON);
            if (!enabled || *enabled) {
                return enabled.value_or(false);
            }
            std::this_thread::sleep_for(wait_slice);
        }
        return false;
    }

    void coordinator::disable_filter()
    {
        if (const auto status = send(event::COMPONENT_CONNECTOR_MQTT_REQUEST_FILTER_OFF); status && *status != SL_STATUS_OK) {
            sl_log_error(log_tag, "Could not reopen MQTT request dispatch.");
            threading::threading::kill_switch_activate();
        }
    }

    std::optional<bool> coordinator::flush_tx()
    {
        {
            std::lock_guard lock(flush_->mutex);
            flush_->waiting = true;
            flush_->sessions_remained.reset();
        }
        const auto queued = send(event::COMPONENT_CONNECTOR_TX_QUEUE_FLUSH_REQUESTED);
        std::unique_lock lock(flush_->mutex);
        if (queued == SL_STATUS_OK) {
            // The dispatch acknowledgement only means TX queued the work.
            // Keep this request outstanding until its worker reports completion.
            while (!flush_->sessions_remained && !stopped()) {
                flush_->ready.wait_for(lock, wait_slice);
            }
        }
        flush_->waiting = false;
        return flush_->sessions_remained;
    }

    coordinator::request_completion coordinator::update(const start_request &request)
    {
        auto admission  = check_activity();
        auto bootloader = make_bootloader_(transport_);
        session update_session(link_, *bootloader, transport_);
        std::vector<uint8_t> image;
        if (admission == admission_status::accepted) {
            if (!image_store::valid_name(request.image_name)) {
                admission = admission_status::invalid_image;
            } else {
                const auto path = image_directory_ / request.image_name;
                std::error_code error;
                const auto type = std::filesystem::symlink_status(path, error).type();
                if (type == std::filesystem::file_type::not_found) {
                    admission = admission_status::image_not_found;
                } else if (type != std::filesystem::file_type::regular) {
                    admission = admission_status::invalid_image;
                } else {
                    const auto prepared = update_session.prepare(path, image);
                    switch (prepared.status) {
                        case reason::success:
                            break;
                        case reason::not_supported:
                            admission = admission_status::not_supported;
                            break;
                        case reason::serial_error:
                            admission = admission_status::serial_error;
                            break;
                        default:
                            admission = admission_status::invalid_image;
                            break;
                    }
                }
            }
        }
        if (stopped()) {
            return {};
        }
        if (admission != admission_status::accepted) {
            return {admission};
        }

        if (!enable_filter()) {
            return {admission_status::network_busy};
        }
        // An MQTT command can pass the first check while the image is staged.
        // Check again once dispatch is quiescent, before changing the TX queue.
        admission = check_activity();
        if (stopped()) {
            return {};
        }
        if (admission != admission_status::accepted) {
            return {admission, true};
        }

        request.reply(admission_status::accepted);
        OTWMqttApi::publish_progress(update_state::suspending_zwave_api, 0, image.size());
        const auto sessions_remained = flush_tx();
        if (stopped()) {
            sl_log_warning(log_tag, "NCP firmware update abandoned during shutdown.");
            return {};
        }
        if (!sessions_remained) {
            mqtt_api_->publish_completion({reason::resume_failed, {}, "Could not request the Z-Wave TX queue flush."});
            return {{}, true};
        }
        if (*sessions_remained) {
            sl_log_warning(log_tag, "Some Z-Wave TX sessions remained after the flush. Continuing the NCP firmware update.");
        }

        size_t sent = 0;
        OTWMqttApi::publish_progress(update_state::entering_bootloader, sent, image.size());
        result outcome;
        try {
            outcome = update_session.execute(
              image,
              [&sent](size_t sent_bytes, size_t total_bytes) {
                  sent = sent_bytes;
                  OTWMqttApi::publish_progress(update_state::uploading, sent_bytes, total_bytes);
              },
              [&sent, &image] { OTWMqttApi::publish_progress(update_state::starting_application, sent, image.size()); });
        } catch (const std::exception &error) {
            outcome = {reason::serial_error, {}, error.what()};
        }
        if (stopped() || outcome.status == reason::stopped) {
            sl_log_warning(log_tag, "NCP firmware update abandoned during shutdown.");
            return {};
        }

        OTWMqttApi::publish_progress(update_state::resuming_zwave_api, sent, image.size());
        const auto reconnected = link_.reconnect();
        if (stopped()) {
            return {};
        }
        if (reconnected != SL_STATUS_OK) {
            {
                std::lock_guard lock(info_mutex_);
                info_.reset();
            }
            if (outcome.status == reason::success) {
                outcome = {reason::resume_failed, {}, "Could not reconnect to the Z-Wave NCP.", outcome.ncp_in_bootloader};
            }
            mqtt_api_->publish_completion(outcome);
            connection_lost_();
            return {};
        }

        const auto versions  = update_info();
        const auto refreshed = send(event::COMPONENT_CONNECTOR_NETWORK_INFORMATION_REFRESH_REQUESTED);
        if (stopped()) {
            return {};
        }
        const auto reopened = send(event::COMPONENT_CONNECTOR_TX_QUEUE_REOPEN_REQUESTED);
        if (stopped()) {
            return {};
        }
        if ((refreshed != SL_STATUS_OK || reopened != SL_STATUS_OK) && outcome.status == reason::success) {
            outcome = {reason::resume_failed, {}, "Could not restore Z-Wave network operation.", outcome.ncp_in_bootloader};
        }
        mqtt_api_->publish_completion(outcome, versions);
        if (reopened != SL_STATUS_OK) {
            sl_log_error(log_tag, "Could not reopen the Z-Wave TX queue.");
            threading::threading::kill_switch_activate();
            return {};
        }
        return {{}, true};
    }
}  // namespace otw
