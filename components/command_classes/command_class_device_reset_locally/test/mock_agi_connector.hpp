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
 ******************************************************************************/
#ifndef MOCK_AGI_CONNECTOR_HPP
#define MOCK_AGI_CONNECTOR_HPP

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <vector>

#include <gmock/gmock.h>

#include "command_class_association_grp_info_events.hpp"
#include "command_class_association_grp_info_types.hpp"
#include "component_connector.hpp"

namespace zwave_command_class::test
{
    namespace agi = command_class_association_grp_info_types;

    constexpr auto MOCK_AGI_NOTIFICATION_TIMEOUT = std::chrono::seconds(1);

    class MockAgiConnector
    {
        public:
            MOCK_METHOD(sl_status_t, add_lifeline_command, (const agi::component_connector_agi_lifeline_command_payload_t &));
            MOCK_METHOD(sl_status_t, get_lifeline_destinations, (const agi::component_connector_agi_empty_payload_t &, agi::component_connector_agi_lifeline_destinations_t &));

            sl_status_t destinations_status = SL_STATUS_OK;
            agi::component_connector_agi_lifeline_destinations_t destinations;
            std::vector<agi::component_connector_agi_lifeline_command_payload_t> recorded_lifeline_commands;
            std::mutex notification_mutex;
            std::condition_variable notification_condition;
            size_t notification_count = 0;

            void connect_events(component_connector &event_registry)
            {
                event_registry.connect_typed<command_class_association_grp_info_events_t, agi::component_connector_agi_lifeline_command_payload_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_ADD_LIFELINE_COMMAND,
                                                                                                                                                   [this](const auto &payload) { return add_lifeline_command(payload); });
                event_registry.connect_typed<command_class_association_grp_info_events_t, agi::component_connector_agi_empty_payload_t, agi::component_connector_agi_lifeline_destinations_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_GET_LIFELINE_DESTINATIONS,
                                                                                                                                                                                              [this](const auto &payload, auto &result) { return get_lifeline_destinations(payload, result); });
            }

            void reset_defaults()
            {
                testing::Mock::VerifyAndClear(this);
                destinations_status = SL_STATUS_OK;
                destinations        = {};
                recorded_lifeline_commands.clear();
                {
                    std::lock_guard<std::mutex> lock(notification_mutex);
                    notification_count = 0;
                }

                ON_CALL(*this, get_lifeline_destinations(testing::_, testing::_)).WillByDefault([this](const auto &, auto &result) {
                    result = destinations;
                    return destinations_status;
                });
                ON_CALL(*this, add_lifeline_command(testing::_)).WillByDefault([this](const auto &payload) {
                    recorded_lifeline_commands.push_back(payload);
                    return record_notification();
                });
            }

            bool wait_for_notification(size_t expected_count = 1)
            {
                std::unique_lock<std::mutex> lock(notification_mutex);
                return notification_condition.wait_for(lock, MOCK_AGI_NOTIFICATION_TIMEOUT, [this, expected_count] { return notification_count >= expected_count; });
            }

        private:
            sl_status_t record_notification()
            {
                {
                    std::lock_guard<std::mutex> lock(notification_mutex);
                    ++notification_count;
                }
                notification_condition.notify_one();
                return SL_STATUS_OK;
            }
    };
}  // namespace zwave_command_class::test

#endif  // MOCK_AGI_CONNECTOR_HPP
