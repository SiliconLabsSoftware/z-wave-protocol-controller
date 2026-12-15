/******************************************************************************
 * # License
 * <b>Copyright 2026 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of the Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and is governed by the
 * sections of the MSLA applicable to Source Code.
 *
 *****************************************************************************/

#include "zwave_network_interface.hpp"

#include <tuple>

#include "network_management_activity.hpp"
#include "zwapi_protocol_controller.h"
#include "zwave_controller_callbacks.h"
#include "zwave_network_management.h"
#include "zwave_utils.h"

namespace zwave_component
{
    namespace
    {
        static_assert(ROUTECACHE_LINE_SIZE == std::tuple_size_v<priority_route_t>, "The Serial API route and the interface route differ in size");

        class DefaultZwaveNetwork : public ZwaveNetworkInterface
        {
            public:
                zwave_node_id_t own_node_id() const override
                {
                    return zwave_network_management_get_node_id();
                }

                zwave_operating_mode_t operating_mode(zwave_node_id_t node_id) const override
                {
                    return zwave_get_operating_mode(node_id);
                }

                std::string_view current_activity() const override
                {
                    return nm_activity_to_string(zwave_network_management_get_activity(zwave_network_management_get_state()));
                }

                bool supports_priority_route() const override
                {
                    return zwapi_supports_priority_route();
                }

                bool supports_priority_return_route() const override
                {
                    return zwapi_supports_priority_return_route();
                }

                sl_status_t get_priority_route(zwave_node_id_t node_id, std::uint8_t &route_type, priority_route_t &route) const override
                {
                    return zwapi_get_priority_route(node_id, &route_type, route.data());
                }

                sl_status_t set_priority_route(zwave_node_id_t node_id, const priority_route_t &route) override
                {
                    return zwapi_set_priority_route(node_id, route.data());
                }

                sl_status_t clear_priority_route(zwave_node_id_t node_id) override
                {
                    return zwapi_clear_priority_route(node_id);
                }

                sl_status_t request_return_route(const zwave_network_management_return_route_request_t &request) override
                {
                    return zwave_network_management_request_return_route(&request);
                }

                sl_status_t register_controller_callbacks(const zwave_controller_callbacks_t *callbacks) override
                {
                    return zwave_controller_register_callbacks(callbacks);
                }
        };
    }  // namespace

    ZwaveNetworkInterface &default_zwave_network()
    {
        static DefaultZwaveNetwork instance;
        return instance;
    }
}  // namespace zwave_component
