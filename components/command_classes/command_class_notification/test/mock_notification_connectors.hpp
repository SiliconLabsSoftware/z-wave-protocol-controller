/******************************************************************************
 * # License
 * <b>Copyright 2026 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and governed by the
 * sections of the MSLA applicable to Source Code.
 *
 ******************************************************************************/
#ifndef MOCK_NOTIFICATION_CONNECTORS_HPP
#define MOCK_NOTIFICATION_CONNECTORS_HPP

#include "command_class_association_events.hpp"
#include "command_class_association_grp_info_events.hpp"
#include "command_class_association_grp_info_types.hpp"
#include "command_class_association_types.hpp"
#include "component_connector.hpp"

namespace zwave_command_class::test
{
    namespace agi = command_class_association_grp_info_types;

    class MockNotificationAgiConnector
    {
        public:
            bool command_in_group_list      = false;
            size_t check_command_requests   = 0;
            component_connector *event_sink = nullptr;

            void connect_events(component_connector &event_registry)
            {
                event_sink = &event_registry;
                event_registry.connect_typed<command_class_association_grp_info_events_t, agi::component_connector_agi_check_command_list_payload_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_CHECK_COMMAND_IN_GROUP_LIST,
                                                                                                                                                     [this](const agi::component_connector_agi_check_command_list_payload_t &request) { return on_check_command(request); });
            }

            void reset_defaults()
            {
                command_in_group_list  = false;
                check_command_requests = 0;
            }

        private:
            sl_status_t on_check_command(const agi::component_connector_agi_check_command_list_payload_t &request)
            {
                ++check_command_requests;
                if (event_sink == nullptr) {
                    return SL_STATUS_FAIL;
                }
                agi::component_connector_agi_check_command_list_result_t result;
                result.device_endpoint_node = request.device_endpoint_node;
                result.found                = command_in_group_list;
                event_sink->fire_event(static_cast<uint32_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_CHECK_COMMAND_IN_GROUP_LIST_RESULT), result);
                return SL_STATUS_OK;
            }
    };

    class MockNotificationAssociationConnector
    {
        public:
            size_t association_set_count = 0;

            void connect_events(component_connector &event_registry)
            {
                event_registry.connect_typed<command_class_association_events_t, component_connector_association_set_payload_t>(command_class_association_events_t::COMMAND_CLASS_ASSOCIATION_SET, [this](const component_connector_association_set_payload_t &) {
                    ++association_set_count;
                    return SL_STATUS_OK;
                });
            }

            void reset_defaults()
            {
                association_set_count = 0;
            }
    };
}  // namespace zwave_command_class::test

#endif  // MOCK_NOTIFICATION_CONNECTORS_HPP