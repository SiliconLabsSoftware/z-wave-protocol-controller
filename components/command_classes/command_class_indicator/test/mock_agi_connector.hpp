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
#ifndef MOCK_AGI_CONNECTOR_INDICATOR_HPP
#define MOCK_AGI_CONNECTOR_INDICATOR_HPP

#include <gmock/gmock.h>

#include "command_class_association_grp_info_events.hpp"
#include "command_class_association_grp_info_types.hpp"
#include "component_connector.hpp"

namespace zwave_command_class::test
{
    namespace agi = command_class_association_grp_info_types;

    class MockIndicatorAgiConnector
    {
        public:
            MOCK_METHOD(sl_status_t, get_lifeline_destinations, (const agi::component_connector_agi_empty_payload_t &, agi::component_connector_agi_lifeline_destinations_t &));

            sl_status_t lifeline_status = SL_STATUS_FAIL;
            agi::component_connector_agi_lifeline_destinations_t lifeline_destinations;

            void connect_events(component_connector &event_registry)
            {
                event_registry.connect_typed<command_class_association_grp_info_events_t, agi::component_connector_agi_empty_payload_t, agi::component_connector_agi_lifeline_destinations_t>(command_class_association_grp_info_events_t::COMMAND_CLASS_ASSOCIATION_GRP_INFO_GET_LIFELINE_DESTINATIONS,
                                                                                                                                                                                              [this](const auto &payload, auto &result) { return get_lifeline_destinations(payload, result); });
            }

            void reset_defaults()
            {
                testing::Mock::VerifyAndClear(this);
                lifeline_status       = SL_STATUS_OK;
                lifeline_destinations = {};
                ON_CALL(*this, get_lifeline_destinations(testing::_, testing::_)).WillByDefault([this](const auto &, auto &result) {
                    result = lifeline_destinations;
                    return lifeline_status;
                });
            }
    };
}  // namespace zwave_command_class::test

#endif  // MOCK_AGI_CONNECTOR_INDICATOR_HPP