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
#ifndef MOCK_DEVICE_INTERVIEWER_CONNECTOR_HPP
#define MOCK_DEVICE_INTERVIEWER_CONNECTOR_HPP

#include <gmock/gmock.h>

#include "command_class_version_types.hpp"
#include "component_connector.hpp"
#include "device_interviewer_events.hpp"

namespace zwave_command_class::test
{
    namespace version_types = command_class_version_types;

    // Binds the device-interviewer events Version CC fires after a report.
    // The real interviewer is outside this component, so the test supplies the handlers.
    class MockDeviceInterviewerConnector
    {
        public:
            MOCK_METHOD(sl_status_t, on_version_cc_get, (const version_types::command_class_version_cc_get_payload_t &));
            MOCK_METHOD(sl_status_t, on_version_get_done, (const version_types::command_class_version_report_callback_payload_t &));
            MOCK_METHOD(sl_status_t, on_version_capabilities_done, (const version_types::command_class_version_capabilities_report_callback_payload_t &));
            MOCK_METHOD(sl_status_t, on_version_zwave_software_done, (const version_types::command_class_version_report_callback_payload_t &));

            void connect_events_once()
            {
                if (connected) {
                    return;
                }
                component_connector event_registry;
                event_registry.connect_typed<device_interviewer_events_t, version_types::command_class_version_cc_get_payload_t>(device_interviewer_events_t::DEVICE_INTERVIEWER_VERSION_CC_GET, [this](const auto &payload) { return on_version_cc_get(payload); });
                event_registry.connect_typed<device_interviewer_events_t, version_types::command_class_version_report_callback_payload_t>(device_interviewer_events_t::DEVICE_INTERVIEWER_VERSION_GET_DONE, [this](const auto &payload) { return on_version_get_done(payload); });
                event_registry.connect_typed<device_interviewer_events_t, version_types::command_class_version_capabilities_report_callback_payload_t>(device_interviewer_events_t::DEVICE_INTERVIEWER_VERSION_CAPABILITIES_DONE,
                                                                                                                                                       [this](const auto &payload) { return on_version_capabilities_done(payload); });
                event_registry.connect_typed<device_interviewer_events_t, version_types::command_class_version_report_callback_payload_t>(device_interviewer_events_t::DEVICE_INTERVIEWER_VERSION_ZWAVE_SOFTWARE_DONE, [this](const auto &payload) { return on_version_zwave_software_done(payload); });
                connected = true;
            }

        private:
            bool connected = false;
    };
}  // namespace zwave_command_class::test

#endif  // MOCK_DEVICE_INTERVIEWER_CONNECTOR_HPP
