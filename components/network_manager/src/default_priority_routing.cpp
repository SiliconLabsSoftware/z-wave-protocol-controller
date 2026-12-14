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

#include "priority_return_route_records_impl.hpp"
#include "priority_routing_impl.hpp"
#include "return_route_requests_impl.hpp"

namespace zwave_component
{
    ReturnRouteRequestsInterface &default_return_route_requests()
    {
        static ReturnRouteRequests instance(default_attribute_store(), default_zwave_network());
        return instance;
    }

    PriorityReturnRouteRecordsInterface &default_priority_return_route_records()
    {
        static PriorityReturnRouteRecords instance(default_attribute_store(), default_zwave_network());
        return instance;
    }

    PriorityRoutingInterface &default_priority_routing()
    {
        static PriorityRouting instance(default_zwave_network(), default_attribute_store(), default_return_route_requests(), default_priority_return_route_records());
        return instance;
    }
}  // namespace zwave_component
