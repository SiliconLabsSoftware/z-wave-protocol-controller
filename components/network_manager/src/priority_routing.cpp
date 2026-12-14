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

#include "priority_routing_impl.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <exception>
#include <string_view>
#include <tuple>
#include <vector>

#include "log.h"
#include "zwapi_protocol_controller.h"
#include "zwave_command_class_mqtt_utils.hpp"
#include "zwave_node_id_definitions.h"

using nlohmann::json;
using zwave_command_class::command_class_mqtt_utils;
using request_t = zwave_network_management_return_route_request_t;

namespace zwave_component
{
    namespace
    {
        constexpr const char *LOG_TAG = "priority_routing";

        // Values of the "status" field of a report.
        constexpr std::string_view STATUS_SUCCESS = "success";
        constexpr std::string_view STATUS_FAIL    = "fail";

        // Values of the "reason" field of a failed report.
        constexpr const char *REASON_INVALID_PARAMETER = "invalid_parameter";
        constexpr const char *REASON_NODE_NOT_FOUND    = "node_not_found";
        constexpr const char *REASON_NOT_SUPPORTED     = "not_supported";
        constexpr const char *REASON_BUSY              = "busy";
        constexpr const char *REASON_TIMEOUT           = "timeout";
        constexpr const char *REASON_OPERATION_FAILED  = "operation_failed";
        constexpr const char *REASON_ROUTE_NOT_APPLIED = "route_not_applied";
        constexpr const char *REASON_SUPERSEDED        = "superseded";

        // Values of the "type" field of a route report.
        constexpr const char *TYPE_APPLICATION          = "application";
        constexpr const char *TYPE_LAST_WORKING         = "last_working";
        constexpr const char *TYPE_NEXT_TO_LAST_WORKING = "next_to_last_working";
        constexpr const char *TYPE_NONE                 = "none";

        // The route type the chip answers when it holds no route for the node.
        constexpr uint8_t ROUTE_TYPE_NONE = 0;

        // Values of the "speed" field, and the Serial API speeds they stand for.
        constexpr const char *SPEED_9600_TEXT    = "9.6k";
        constexpr const char *SPEED_40K_TEXT     = "40k";
        constexpr const char *SPEED_100K_TEXT    = "100k";
        constexpr const char *SPEED_UNKNOWN_TEXT = "unknown";

        constexpr size_t MAX_ROUTE_REPEATERS = ROUTECACHE_LINE_SIZE - ROUTECACHE_LINE_CONF_SIZE;

        // The route as the Serial API holds it: four repeaters, then the speed.
        using route_t = priority_route_t;
        static_assert(std::tuple_size_v<route_t> == ROUTECACHE_LINE_SIZE, "The Serial API route and the interface route differ in size");

        // Why a request is refused. Thrown while a request is checked and done.
        struct request_error {
                const char *reason;
        };

        const char *reason_of(sl_status_t status)
        {
            switch (status) {
                case SL_STATUS_TIMEOUT:
                    return REASON_TIMEOUT;
                case SL_STATUS_NOT_SUPPORTED:
                    return REASON_NOT_SUPPORTED;
                case SL_STATUS_BUSY:
                    return REASON_BUSY;
                default:
                    return REASON_OPERATION_FAILED;
            }
        }

        // Throws if a Serial API call failed.
        void check(sl_status_t status)
        {
            if (status != SL_STATUS_OK) {
                throw request_error {reason_of(status)};
            }
        }

        // Set and Clear on a controller in 16-bit node ID mode have no result from the chip.
        // That is not a failure: the route read back from the chip tells what happened.
        bool result_is_known(sl_status_t status)
        {
            if (status == SL_STATUS_NOT_AVAILABLE) {
                return false;
            }
            check(status);
            return true;
        }

        ///////////////////////////////////////////////////////////////////////
        // Reading the payload
        ///////////////////////////////////////////////////////////////////////

        json parse_object(const std::string &message)
        {
            json payload = json::parse(message);
            if (!payload.is_object()) {
                throw request_error {REASON_INVALID_PARAMETER};
            }
            return payload;
        }

        // A node ID is a number, a decimal string or a "0x" hex string.
        zwave_node_id_t read_node_id(const json &payload, const char *key)
        {
            const auto it = payload.find(key);
            if (it == payload.end()) {
                throw request_error {REASON_INVALID_PARAMETER};
            }
            return command_class_mqtt_utils::parse_numeric<zwave_node_id_t>(*it);
        }

        bool is_classic_node_id(zwave_node_id_t node_id)
        {
            return IS_ZWAVE_NODE_ID(node_id);
        }

        // Up to four repeaters, none of them one of the ends of the route.
        std::vector<uint8_t> read_repeaters(const json &payload, std::initializer_list<zwave_node_id_t> ends)
        {
            const auto it = payload.find("repeaters");
            if (it == payload.end() || !it->is_array() || it->size() > MAX_ROUTE_REPEATERS) {
                throw request_error {REASON_INVALID_PARAMETER};
            }
            std::vector<uint8_t> repeaters;
            for (const json &element: *it) {
                const auto repeater = command_class_mqtt_utils::parse_numeric<zwave_node_id_t>(element);
                // A repeater is a classic node. 0 marks the end of the route on the chip.
                if (!is_classic_node_id(repeater) || std::find(ends.begin(), ends.end(), repeater) != ends.end()) {
                    throw request_error {REASON_INVALID_PARAMETER};
                }
                repeaters.push_back(static_cast<uint8_t>(repeater));
            }
            return repeaters;
        }

        uint8_t read_speed(const json &payload)
        {
            const auto it = payload.find("speed");
            if (it == payload.end() || !it->is_string()) {
                throw request_error {REASON_INVALID_PARAMETER};
            }
            const std::string speed = it->get<std::string>();
            if (speed == SPEED_9600_TEXT) {
                return ZW_PRIORITY_ROUTE_SPEED_9600;
            }
            if (speed == SPEED_40K_TEXT) {
                return ZW_PRIORITY_ROUTE_SPEED_40K;
            }
            if (speed == SPEED_100K_TEXT) {
                return ZW_PRIORITY_ROUTE_SPEED_100K;
            }
            throw request_error {REASON_INVALID_PARAMETER};
        }

        ///////////////////////////////////////////////////////////////////////
        // Checking the nodes
        ///////////////////////////////////////////////////////////////////////

        // Long Range nodes have no repeaters, so there is nothing to route.
        void require_classic(zwave_node_id_t node_id)
        {
            if (IS_ZWAVE_EXTENDED_NODE_ID(node_id)) {
                throw request_error {REASON_NOT_SUPPORTED};
            }
            if (!is_classic_node_id(node_id)) {
                throw request_error {REASON_INVALID_PARAMETER};
            }
        }

        ///////////////////////////////////////////////////////////////////////
        // Building the reports
        ///////////////////////////////////////////////////////////////////////

        route_t make_route(const std::vector<uint8_t> &repeaters, uint8_t speed)
        {
            route_t route = {};
            std::copy(repeaters.begin(), repeaters.end(), route.begin());
            route[ROUTECACHE_LINE_CONF_INDEX] = speed;
            return route;
        }

        json repeaters_of(const uint8_t *route)
        {
            json repeaters = json::array();
            for (size_t i = 0; i < MAX_ROUTE_REPEATERS && route[i] != 0; i++) {
                repeaters.push_back(route[i]);
            }
            return repeaters;
        }

        // The chip may add flags to the speed, for example for beams. Only the speed itself is reported.
        const char *speed_text(uint8_t speed)
        {
            switch (speed & ZW_RF_SPEED_MASK) {
                case ZW_PRIORITY_ROUTE_SPEED_9600:
                    return SPEED_9600_TEXT;
                case ZW_PRIORITY_ROUTE_SPEED_40K:
                    return SPEED_40K_TEXT;
                case ZW_PRIORITY_ROUTE_SPEED_100K:
                    return SPEED_100K_TEXT;
                default:
                    return SPEED_UNKNOWN_TEXT;
            }
        }

        std::optional<const char *> route_type_text(uint8_t route_type)
        {
            switch (route_type) {
                case ZW_PRIORITY_ROUTE_APP_PR:
                    return TYPE_APPLICATION;
                case ZW_PRIORITY_ROUTE_ZW_LWR:
                    return TYPE_LAST_WORKING;
                case ZW_PRIORITY_ROUTE_ZW_NLWR:
                    return TYPE_NEXT_TO_LAST_WORKING;
                case ROUTE_TYPE_NONE:
                    return TYPE_NONE;
                default:
                    return std::nullopt;
            }
        }

        // Adds what the chip holds for a node. A node without a route has no repeaters or speed to tell.
        void add_route_fields(json &report, uint8_t route_type, const route_t &route)
        {
            const auto type = route_type_text(route_type);
            if (!type) {
                return;
            }
            report["type"] = *type;
            if (route_type != ROUTE_TYPE_NONE) {
                report["repeaters"] = repeaters_of(route.data());
                report["speed"]     = speed_text(route[ROUTECACHE_LINE_CONF_INDEX]);
            }
        }
    }  // namespace

    PriorityRouting::PriorityRouting(ZwaveNetworkInterface &zwave_network, AttributeStoreInterface &attribute_store, ReturnRouteRequestsInterface &return_route_requests, PriorityReturnRouteRecordsInterface &records) :
      network_(zwave_network), store_(attribute_store), requests_(return_route_requests), records_(records)
    {}

    json PriorityRouting::failure_report(const char *reason, std::optional<zwave_node_id_t> node_id) const
    {
        json report = {{"status", STATUS_FAIL}, {"reason", reason}};
        if (node_id) {
            report["node_id"] = *node_id;
        }
        if (std::string_view(reason) == REASON_BUSY) {
            report["activity"] = network_.current_activity();
        }
        return report;
    }

    void PriorityRouting::require_in_network(zwave_node_id_t node_id) const
    {
        if (store_.node_id_node(node_id) == ATTRIBUTE_STORE_INVALID_NODE) {
            throw request_error {REASON_NODE_NOT_FOUND};
        }
    }

    // The node of a command: another node of the network, not ZPC.
    void PriorityRouting::require_other_node(zwave_node_id_t node_id) const
    {
        require_classic(node_id);
        if (node_id == network_.own_node_id()) {
            throw request_error {REASON_INVALID_PARAMETER};
        }
        require_in_network(node_id);
    }

    // The destination of a return route: ZPC, or another node of the network.
    void PriorityRouting::require_destination(zwave_node_id_t destination, zwave_node_id_t node_id) const
    {
        require_classic(destination);
        if (destination == node_id) {
            throw request_error {REASON_INVALID_PARAMETER};
        }
        if (destination != network_.own_node_id()) {
            require_in_network(destination);
        }
    }

    // Runs a command: a payload that cannot be read is invalid, the other refusals say why.
    template<typename Command> json PriorityRouting::run(zwave_node_id_t &node_id_for_report, bool &node_id_known, Command command) const
    {
        const char *reason = REASON_INVALID_PARAMETER;
        try {
            return command();
        } catch (const request_error &error) {
            reason = error.reason;
        } catch (const std::exception &error) {
            sl_log_warning(LOG_TAG, "Payload cannot be read: %s", error.what());
        }
        // The node ID is in the report only once it was read from the payload.
        return failure_report(reason, node_id_known ? std::optional<zwave_node_id_t>(node_id_for_report) : std::nullopt);
    }

    // Hands a request to the layer that holds or queues it.
    // Returns the failure report if it is refused.
    std::optional<json> PriorityRouting::submit(const request_t &request) const
    {
        const sl_status_t status = requests_.submit(request);
        switch (status) {
            case SL_STATUS_OK:
                return std::nullopt;
            case SL_STATUS_NOT_FOUND:
                return failure_report(REASON_NODE_NOT_FOUND, request.node_id);
            case SL_STATUS_BUSY:
                return failure_report(REASON_BUSY, request.node_id);
            default:
                return failure_report(REASON_OPERATION_FAILED, request.node_id);
        }
    }

    ///////////////////////////////////////////////////////////////////////////
    // Controller priority route
    ///////////////////////////////////////////////////////////////////////////

    json PriorityRouting::set_route(const std::string &message)
    {
        zwave_node_id_t node_id = 0;
        bool node_id_known      = false;
        return run(node_id, node_id_known, [&]() {
            const json payload = parse_object(message);
            node_id            = read_node_id(payload, "node_id");
            node_id_known      = true;
            require_other_node(node_id);
            const route_t route = make_route(read_repeaters(payload, {node_id, network_.own_node_id()}), read_speed(payload));
            if (!network_.supports_priority_route()) {
                throw request_error {REASON_NOT_SUPPORTED};
            }

            // An application route the node already has is put back if the chip does not take the new one.
            route_t previous                 = {};
            uint8_t previous_type            = ROUTE_TYPE_NONE;
            const bool had_application_route = network_.get_priority_route(node_id, previous_type, previous) == SL_STATUS_OK && previous_type == ZW_PRIORITY_ROUTE_APP_PR;

            // The route is read back below, so a result that the chip did not tell is not an obstacle.
            result_is_known(network_.set_priority_route(node_id, route));

            // Report what the chip stored, not what was asked: it may change the speed.
            route_t stored      = {};
            uint8_t stored_type = ROUTE_TYPE_NONE;
            check(network_.get_priority_route(node_id, stored_type, stored));

            // The speed is the chip's to choose, the repeaters are not. A route that is not
            // the application priority route is a refused one: the chip then answers with
            // a route it learned, which for a direct route has the same repeaters.
            const bool applied = stored_type == ZW_PRIORITY_ROUTE_APP_PR && std::equal(route.begin(), route.begin() + MAX_ROUTE_REPEATERS, stored.begin());
            if (!applied) {
                // Take the half-applied route off: put the previous application route back,
                // or else clear it so that the chip learns the routes again.
                if (had_application_route) {
                    // Set takes the speed only, the chip adds its flags again.
                    previous[ROUTECACHE_LINE_CONF_INDEX] &= ZW_RF_SPEED_MASK;
                    const sl_status_t restore_status = network_.set_priority_route(node_id, previous);
                    sl_log_warning(LOG_TAG, "Priority route of NodeID %d was not applied by the chip, restoring the previous one: %d", node_id, restore_status);
                } else {
                    const sl_status_t clear_status = network_.clear_priority_route(node_id);
                    sl_log_warning(LOG_TAG, "Priority route of NodeID %d was not applied by the chip, clearing it: %d", node_id, clear_status);
                }

                // Report what the chip holds after that, if it tells.
                json report = failure_report(REASON_ROUTE_NOT_APPLIED, node_id);
                if (network_.get_priority_route(node_id, stored_type, stored) == SL_STATUS_OK) {
                    add_route_fields(report, stored_type, stored);
                }
                return report;
            }

            json report = {{"status", STATUS_SUCCESS}, {"node_id", node_id}};
            add_route_fields(report, stored_type, stored);
            return report;
        });
    }

    json PriorityRouting::get_route(const std::string &message)
    {
        zwave_node_id_t node_id = 0;
        bool node_id_known      = false;
        return run(node_id, node_id_known, [&]() {
            const json payload = parse_object(message);
            node_id            = read_node_id(payload, "node_id");
            node_id_known      = true;
            require_other_node(node_id);
            if (!network_.supports_priority_route()) {
                throw request_error {REASON_NOT_SUPPORTED};
            }

            route_t route      = {};
            uint8_t route_type = ROUTE_TYPE_NONE;
            check(network_.get_priority_route(node_id, route_type, route));
            if (!route_type_text(route_type)) {
                sl_log_warning(LOG_TAG, "The chip answered an unknown route type 0x%02X for NodeID %d", route_type, node_id);
                throw request_error {REASON_OPERATION_FAILED};
            }

            json report = {{"status", STATUS_SUCCESS}, {"node_id", node_id}};
            add_route_fields(report, route_type, route);
            return report;
        });
    }

    json PriorityRouting::clear_route(const std::string &message)
    {
        zwave_node_id_t node_id = 0;
        bool node_id_known      = false;
        return run(node_id, node_id_known, [&]() {
            const json payload = parse_object(message);
            node_id            = read_node_id(payload, "node_id");
            node_id_known      = true;
            require_other_node(node_id);
            if (!network_.supports_priority_route()) {
                throw request_error {REASON_NOT_SUPPORTED};
            }

            if (!result_is_known(network_.clear_priority_route(node_id))) {
                // The chip did not tell: the priority route is gone if the chip no longer holds it.
                route_t route      = {};
                uint8_t route_type = ROUTE_TYPE_NONE;
                check(network_.get_priority_route(node_id, route_type, route));
                if (route_type == ZW_PRIORITY_ROUTE_APP_PR) {
                    throw request_error {REASON_OPERATION_FAILED};
                }
            }
            return json {{"status", STATUS_SUCCESS}, {"node_id", node_id}};
        });
    }

    ///////////////////////////////////////////////////////////////////////////
    // Return routes of end devices
    ///////////////////////////////////////////////////////////////////////////

    std::optional<json> PriorityRouting::set_return_route(const std::string &message)
    {
        zwave_node_id_t node_id = 0;
        bool node_id_known      = false;
        std::optional<json> refusal;
        const json failure = run(node_id, node_id_known, [&]() {
            const json payload = parse_object(message);
            node_id            = read_node_id(payload, "node_id");
            node_id_known      = true;
            require_other_node(node_id);

            // Without a destination, the end device sends to ZPC, which is the SUC.
            const zwave_node_id_t destination = payload.contains("destination_node_id") ? read_node_id(payload, "destination_node_id") : network_.own_node_id();
            require_destination(destination, node_id);
            const route_t route = make_route(read_repeaters(payload, {node_id, destination}), read_speed(payload));
            if (!network_.supports_priority_return_route()) {
                throw request_error {REASON_NOT_SUPPORTED};
            }

            request_t request           = {};
            request.operation           = ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY;
            request.node_id             = node_id;
            request.destination_node_id = destination;
            std::memcpy(request.priority_route, route.data(), sizeof(request.priority_route));
            refusal = submit(request);
            return json::object();
        });
        // An accepted request leaves an empty object, a refused one the refusal, a bad payload the failure.
        if (!failure.empty()) {
            return failure;
        }
        return refusal;
    }

    std::optional<json> PriorityRouting::delete_return_route_request(const std::string &message, zwave_network_management_return_route_operation_t operation)
    {
        {
            zwave_node_id_t node_id = 0;
            bool node_id_known      = false;
            std::optional<json> refusal;
            const json failure = run(node_id, node_id_known, [&]() {
                const json payload = parse_object(message);
                node_id            = read_node_id(payload, "node_id");
                node_id_known      = true;
                require_other_node(node_id);

                request_t request = {};
                request.operation = operation;
                request.node_id   = node_id;
                refusal           = submit(request);
                return json::object();
            });
            if (!failure.empty()) {
                return failure;
            }
            return refusal;
        }
    }

    std::optional<json> PriorityRouting::delete_return_routes(const std::string &message)
    {
        return delete_return_route_request(message, ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE);
    }

    std::optional<json> PriorityRouting::delete_suc_return_route(const std::string &message)
    {
        return delete_return_route_request(message, ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE_SUC);
    }

    json PriorityRouting::get_return_route(const std::string &message)
    {
        zwave_node_id_t node_id = 0;
        bool node_id_known      = false;
        return run(node_id, node_id_known, [&]() {
            const json payload = parse_object(message);
            node_id            = read_node_id(payload, "node_id");
            node_id_known      = true;
            require_other_node(node_id);

            json routes = json::array();
            for (const priority_return_route_record_t &record: records_.get(node_id)) {
                routes.push_back({{"destination_node_id", record.destination_node_id}, {"repeaters", repeaters_of(record.priority_route)}, {"speed", speed_text(record.priority_route[ROUTECACHE_LINE_CONF_INDEX])}});
            }
            // The device does not report its routes: this is what ZPC assigned and remembers.
            return json {{"status", STATUS_SUCCESS}, {"node_id", node_id}, {"source", "zpc_record"}, {"routes", routes}};
        });
    }

    json PriorityRouting::return_route_completion_report(const request_t &request, sl_status_t status) const
    {
        if (status != SL_STATUS_OK) {
            return failure_report(REASON_OPERATION_FAILED, request.node_id);
        }
        json report = {{"status", STATUS_SUCCESS}, {"node_id", request.node_id}};
        if (request.operation == ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY) {
            report["destination_node_id"] = request.destination_node_id;
            report["repeaters"]           = repeaters_of(request.priority_route);
            report["speed"]               = speed_text(request.priority_route[ROUTECACHE_LINE_CONF_INDEX]);
        }
        return report;
    }

    json PriorityRouting::return_route_failure_report(const request_t &request, return_route_request_failure_t failure) const
    {
        switch (failure) {
            case return_route_request_failure_t::superseded:
                return failure_report(REASON_SUPERSEDED, request.node_id);
            case return_route_request_failure_t::timeout:
                return failure_report(REASON_TIMEOUT, request.node_id);
            case return_route_request_failure_t::node_removed:
                return failure_report(REASON_NODE_NOT_FOUND, request.node_id);
            case return_route_request_failure_t::busy:
                return failure_report(REASON_BUSY, request.node_id);
            case return_route_request_failure_t::operation_failed:
                break;
        }
        return failure_report(REASON_OPERATION_FAILED, request.node_id);
    }
}  // namespace zwave_component
