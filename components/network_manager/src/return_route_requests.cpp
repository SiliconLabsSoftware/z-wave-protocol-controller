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

#include "return_route_requests_impl.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <utility>

#include "attribute_store_defined_attribute_types.h"
#include "command_class_wake_up_events.hpp"
#include "command_class_wake_up_types.hpp"
#include "component_connector.hpp"
#include "log.h"
#include "network_manager_attribute_store.hpp"
#include "network_monitor_attribute_store.hpp"
#include "network_monitor_network_status.h"

using namespace zwave_command_class::command_class_wake_up_types;

namespace zwave_component
{
    namespace
    {
        constexpr const char *LOG_TAG = "return_route_requests";

        // Layout of a held request, which is the value of its attribute:
        //   operation (1 byte), destination node ID (2 bytes, native order), priority route (5 bytes).
        // The source node ID is the NodeID the attribute sits under.
        constexpr size_t OPERATION_OFFSET   = 0;
        constexpr size_t OPERATION_SIZE     = sizeof(uint8_t);
        constexpr size_t DESTINATION_OFFSET = OPERATION_OFFSET + OPERATION_SIZE;
        constexpr size_t DESTINATION_SIZE   = sizeof(uint16_t);
        constexpr size_t ROUTE_OFFSET       = DESTINATION_OFFSET + DESTINATION_SIZE;
        constexpr size_t ROUTE_SIZE         = ZWAVE_NETWORK_MANAGEMENT_PRIORITY_ROUTE_SIZE;
        constexpr size_t HELD_REQUEST_SIZE  = ROUTE_OFFSET + ROUTE_SIZE;

        using held_request_bytes_t = std::array<uint8_t, HELD_REQUEST_SIZE>;
        using request_t            = zwave_network_management_return_route_request_t;

        // The instance that the attribute store and Wake Up callbacks, which carry no context, are handed to.
        std::atomic<ReturnRouteRequests *> active_instance {nullptr};

        // Set while this module deletes held attributes, to collect the requests they held
        // instead of reporting them as removed with their node. The attribute store calls
        // the delete callback once, on the thread whose deletion goes through, so a held
        // request that its node removal is already deleting is not collected here.
        thread_local std::vector<request_t> *requests_deleted_by_this_module = nullptr;

        held_request_bytes_t encode(const request_t &request)
        {
            held_request_bytes_t bytes = {};
            bytes[OPERATION_OFFSET]    = static_cast<uint8_t>(request.operation);
            std::memcpy(&bytes[DESTINATION_OFFSET], &request.destination_node_id, DESTINATION_SIZE);
            std::memcpy(&bytes[ROUTE_OFFSET], request.priority_route, ROUTE_SIZE);
            return bytes;
        }

        void held_request_changed(attribute_store_node_t held_node, attribute_store_change_t change)
        {
            if (auto *instance = active_instance.load()) {
                instance->on_held_request_changed(held_node, change);
            }
        }

        void network_status_changed(attribute_store_node_t network_status_node, attribute_store_change_t change)
        {
            if (auto *instance = active_instance.load()) {
                instance->on_network_status_changed(network_status_node, change);
            }
        }

        sl_status_t wake_up_notification(const wake_up_notification_payload_t &payload)
        {
            if (auto *instance = active_instance.load()) {
                instance->on_wake_up_notification(payload.device_endpoint_node);
            }
            return SL_STATUS_OK;
        }
    }  // namespace

    ReturnRouteRequests::ReturnRouteRequests(AttributeStoreInterface &attribute_store, ZwaveNetworkInterface &zwave_network) : store_(attribute_store), network_(zwave_network) {}

    ReturnRouteRequests::~ReturnRouteRequests()
    {
        ReturnRouteRequests *self = this;
        active_instance.compare_exchange_strong(self, nullptr);
    }

    // Reads a held request. Returns nothing if the value is not a valid request.
    std::optional<request_t> ReturnRouteRequests::read_held_request(attribute_store_node_t held_node) const
    {
        held_request_bytes_t bytes = {};
        if (SL_STATUS_OK != store_.get_reported(held_node, bytes.data(), bytes.size())) {
            return std::nullopt;
        }
        if (bytes[OPERATION_OFFSET] > static_cast<uint8_t>(ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE_SUC)) {
            return std::nullopt;
        }

        request_t request = {};
        request.operation = static_cast<zwave_network_management_return_route_operation_t>(bytes[OPERATION_OFFSET]);
        std::memcpy(&request.destination_node_id, &bytes[DESTINATION_OFFSET], DESTINATION_SIZE);
        std::memcpy(request.priority_route, &bytes[ROUTE_OFFSET], ROUTE_SIZE);

        attribute_store_node_t node_id_node = store_.first_parent_with_type(held_node, ATTRIBUTE_NODE_ID);
        zwave_node_id_t node_id             = 0;
        if (SL_STATUS_OK != store_.get_reported(node_id_node, &node_id, sizeof(node_id))) {
            return std::nullopt;
        }
        request.node_id = node_id;
        return request;
    }

    void ReturnRouteRequests::notify_failure(const request_t &request, return_route_request_failure_t failure)
    {
        return_route_request_failure_handler_t handler;
        {
            std::lock_guard<std::mutex> lock(failure_handler_mutex_);
            handler = failure_handler_;
        }
        sl_log_info(LOG_TAG, "Held return route request for NodeID %d given up on, reason %d", request.node_id, static_cast<int>(failure));
        if (handler) {
            handler(request, failure);
        }
    }

    // Finds the request held for a node, operation and destination, or an invalid node.
    attribute_store_node_t ReturnRouteRequests::find_held_node(attribute_store_node_t node_id_node, const request_t &request) const
    {
        const size_t held_count = store_.child_count(node_id_node, network_manager_attributes_t::pending_return_route_request);
        for (size_t i = 0; i < held_count; i++) {
            attribute_store_node_t held_node = store_.child(node_id_node, network_manager_attributes_t::pending_return_route_request, static_cast<uint32_t>(i));
            const auto held                  = read_held_request(held_node);
            if (held && held->operation == request.operation && held->destination_node_id == request.destination_node_id) {
                return held_node;
            }
        }
        return ATTRIBUTE_STORE_INVALID_NODE;
    }

    // Deletes held attributes and returns the valid requests they held, in the given order.
    // An attribute that something else is already deleting is left to it.
    std::vector<request_t> ReturnRouteRequests::delete_held_nodes(const std::vector<attribute_store_node_t> &held_nodes)
    {
        std::vector<request_t> deleted;
        requests_deleted_by_this_module = &deleted;
        for (attribute_store_node_t held_node: held_nodes) {
            store_.delete_node(held_node);
        }
        requests_deleted_by_this_module = nullptr;
        return deleted;
    }

    // Holds a request. A request held for the same node, operation and destination is replaced and returned.
    // The new request goes after the other held requests, as they run in the order they were made.
    std::optional<request_t> ReturnRouteRequests::hold(attribute_store_node_t node_id_node, const request_t &request, sl_status_t &status)
    {
        std::lock_guard<std::mutex> lock(held_requests_mutex_);
        const held_request_bytes_t bytes = encode(request);

        const attribute_store_node_t replaced_node = find_held_node(node_id_node, request);
        const attribute_store_node_t held_node     = store_.add_node(network_manager_attributes_t::pending_return_route_request, node_id_node);
        status                                     = store_.set_reported(held_node, bytes.data(), bytes.size());
        if (status != SL_STATUS_OK) {
            delete_held_nodes({held_node});
            return std::nullopt;
        }

        const std::vector<request_t> replaced = delete_held_nodes({replaced_node});
        if (replaced.empty()) {
            return std::nullopt;
        }
        return replaced.front();
    }

    // Removes the held requests of a node from the attribute store and returns them, oldest first.
    std::vector<request_t> ReturnRouteRequests::take_held_requests(attribute_store_node_t node_id_node)
    {
        std::lock_guard<std::mutex> lock(held_requests_mutex_);

        std::vector<attribute_store_node_t> held_nodes;
        const size_t held_count = store_.child_count(node_id_node, network_manager_attributes_t::pending_return_route_request);
        for (size_t i = 0; i < held_count; i++) {
            held_nodes.push_back(store_.child(node_id_node, network_manager_attributes_t::pending_return_route_request, static_cast<uint32_t>(i)));
        }
        return delete_held_nodes(held_nodes);
    }

    // A held attribute was deleted: by this module, which collects its request, or with its node.
    void ReturnRouteRequests::on_held_request_changed(attribute_store_node_t held_node, attribute_store_change_t change)
    {
        if (change != ATTRIBUTE_DELETED) {
            return;
        }
        const auto held = read_held_request(held_node);
        if (!held) {
            return;
        }
        if (requests_deleted_by_this_module != nullptr) {
            requests_deleted_by_this_module->push_back(*held);
        } else {
            notify_failure(*held, return_route_request_failure_t::node_removed);
        }
    }

    // The network monitor gave up on a node that did not wake up.
    void ReturnRouteRequests::on_network_status_changed(attribute_store_node_t network_status_node, attribute_store_change_t change)
    {
        if (change != ATTRIBUTE_UPDATED) {
            return;
        }
        NetworkMonitorNetworkStatus status = NETWORK_MONITOR_NETWORK_STATUS_ONLINE_FUNCTIONAL;
        if (SL_STATUS_OK != store_.get_reported(network_status_node, &status, sizeof(status)) || status != NETWORK_MONITOR_NETWORK_STATUS_OFFLINE) {
            return;
        }
        fail(store_.first_parent_with_type(network_status_node, ATTRIBUTE_NODE_ID), return_route_request_failure_t::timeout);
    }

    void ReturnRouteRequests::on_wake_up_notification(attribute_store_node_t endpoint_node)
    {
        release(store_.first_parent_with_type(endpoint_node, ATTRIBUTE_NODE_ID));
    }

    // Whether the network monitor already considers a node offline. No status change will follow for it.
    bool ReturnRouteRequests::is_offline(attribute_store_node_t node_id_node) const
    {
        const attribute_store_node_t group = store_.child(node_id_node, network_monitor::network_monitor_attributes_t::NETWORK_MONITOR_GROUP, 0);
        NetworkMonitorNetworkStatus status = NETWORK_MONITOR_NETWORK_STATUS_ONLINE_FUNCTIONAL;
        return SL_STATUS_OK == store_.get_child_reported(group, network_monitor::network_monitor_attributes_t::network_status, &status, sizeof(status)) && status == NETWORK_MONITOR_NETWORK_STATUS_OFFLINE;
    }

    // Times out the requests held for nodes that are already offline, for example from before a restart.
    void ReturnRouteRequests::fail_held_requests_of_offline_nodes()
    {
        const attribute_store_node_t root = store_.root();
        const size_t home_count           = store_.child_count(root, ATTRIBUTE_HOME_ID);
        for (size_t h = 0; h < home_count; h++) {
            const attribute_store_node_t home_node = store_.child(root, ATTRIBUTE_HOME_ID, static_cast<uint32_t>(h));
            const size_t node_count                = store_.child_count(home_node, ATTRIBUTE_NODE_ID);
            for (size_t n = 0; n < node_count; n++) {
                const attribute_store_node_t node_id_node = store_.child(home_node, ATTRIBUTE_NODE_ID, static_cast<uint32_t>(n));
                if (is_offline(node_id_node)) {
                    fail(node_id_node, return_route_request_failure_t::timeout);
                }
            }
        }
    }

    sl_status_t ReturnRouteRequests::init(return_route_request_failure_handler_t failure_handler)
    {
        if (!store_.is_type_registered(network_manager_attributes_t::pending_return_route_request)) {
            const sl_status_t register_status = store_.register_type(network_manager_attributes_t::pending_return_route_request, "Pending return route request", ATTRIBUTE_NODE_ID, BYTE_ARRAY_STORAGE_TYPE);
            if (register_status != SL_STATUS_OK) {
                return register_status;
            }
        }

        {
            std::lock_guard<std::mutex> lock(failure_handler_mutex_);
            failure_handler_ = std::move(failure_handler);
        }
        active_instance.store(this);

        sl_status_t status = store_.register_callback_by_type(&held_request_changed, network_manager_attributes_t::pending_return_route_request);
        if (status != SL_STATUS_OK) {
            return status;
        }
        status = store_.register_callback_by_type_and_state(&network_status_changed, network_monitor::network_monitor_attributes_t::network_status, REPORTED_ATTRIBUTE);
        if (status != SL_STATUS_OK) {
            return status;
        }

        component_connector connector;
        status = connector.connect_typed<command_class_wake_up_events_t, wake_up_notification_payload_t>(command_class_wake_up_events_t::COMMAND_CLASS_WAKE_UP_NOTIFICATION_RECEIVED, &wake_up_notification);
        if (status == SL_STATUS_OK) {
            fail_held_requests_of_offline_nodes();
        }
        return status;
    }

    sl_status_t ReturnRouteRequests::submit(const request_t &request)
    {
        const attribute_store_node_t node_id_node = store_.node_id_node(request.node_id);
        if (node_id_node == ATTRIBUTE_STORE_INVALID_NODE) {
            return SL_STATUS_NOT_FOUND;
        }

        if (network_.operating_mode(request.node_id) != OPERATING_MODE_NL) {
            return network_.request_return_route(request);
        }

        sl_status_t status                      = SL_STATUS_OK;
        const std::optional<request_t> replaced = hold(node_id_node, request, status);
        if (replaced) {
            notify_failure(*replaced, return_route_request_failure_t::superseded);
        }
        if (status == SL_STATUS_OK && is_offline(node_id_node)) {
            fail(node_id_node, return_route_request_failure_t::timeout);
        }
        return status;
    }

    void ReturnRouteRequests::release(attribute_store_node_t node_id_node)
    {
        if (node_id_node == ATTRIBUTE_STORE_INVALID_NODE) {
            return;
        }
        for (const request_t &request: take_held_requests(node_id_node)) {
            const sl_status_t status = network_.request_return_route(request);
            if (status == SL_STATUS_BUSY) {
                notify_failure(request, return_route_request_failure_t::busy);
            } else if (status != SL_STATUS_OK) {
                notify_failure(request, return_route_request_failure_t::operation_failed);
            }
        }
    }

    void ReturnRouteRequests::fail(attribute_store_node_t node_id_node, return_route_request_failure_t failure)
    {
        if (node_id_node == ATTRIBUTE_STORE_INVALID_NODE) {
            return;
        }
        for (const request_t &request: take_held_requests(node_id_node)) {
            notify_failure(request, failure);
        }
    }
}  // namespace zwave_component
