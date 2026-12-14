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

#ifndef NETWORK_MANAGEMENT_ACTIVITY_HPP
#define NETWORK_MANAGEMENT_ACTIVITY_HPP

#include <string_view>

#include "zwave_network_management.h"

namespace zwave_component
{
    /// The text of the `activity` field of the MQTT reports that fail with busy.
    inline std::string_view nm_activity_to_string(zwave_network_management_activity_t activity)
    {
        switch (activity) {
            case ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_INCLUSION_ONGOING:
                return "inclusion";
            case ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_EXCLUSION_ONGOING:
                return "exclusion";
            case ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_LEARNING_ONGOING:
                return "learning";
            case ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_INTERNAL_ONGOING:
                return "internal";
            case ZWAVE_NETWORK_MANAGEMENT_ACTIVITY_IDLE:
                return "idle";
            default:
                return "unknown";
        }
    }
}  // namespace zwave_component

#endif  // NETWORK_MANAGEMENT_ACTIVITY_HPP
