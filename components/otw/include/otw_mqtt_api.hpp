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

namespace otw
{
    // The owner must outlive subscriptions, as for the other component MQTT APIs.
    class OTWMqttApi : public zwave_command_class::MqttApiBase
    {
        public:
            explicit OTWMqttApi(image_store &store) : images(store) {}
            void setup_mqtt_api() override;

        private:
            void on_upload_image(const std::string &topic, const std::string &message);
            void on_list_images(const std::string &topic, const std::string &message);
            void on_remove_image(const std::string &topic, const std::string &message);
            image_store &images;
    };
}  // namespace otw

#endif  // OTW_MQTT_API_HPP
