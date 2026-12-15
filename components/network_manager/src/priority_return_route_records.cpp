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

#include "priority_return_route_records_impl.hpp"

#include <array>
#include <atomic>
#include <cstring>

#include "attribute_store_defined_attribute_types.h"
#include "log.h"
#include "network_manager_attribute_store.hpp"

namespace zwave_component
{
    namespace
    {
        constexpr const char *LOG_TAG = "priority_return_route_records";

        // Layout of a record, which is the value of its attribute:
        //   destination node ID (2 bytes, native order), priority route (5 bytes).
        // The source node ID is the NodeID the attribute sits under.
        constexpr size_t DESTINATION_OFFSET = 0;
        constexpr size_t DESTINATION_SIZE   = sizeof(uint16_t);
        constexpr size_t ROUTE_OFFSET       = DESTINATION_OFFSET + DESTINATION_SIZE;
        constexpr size_t ROUTE_SIZE         = ZWAVE_NETWORK_MANAGEMENT_PRIORITY_ROUTE_SIZE;
        constexpr size_t RECORD_SIZE        = ROUTE_OFFSET + ROUTE_SIZE;

        using record_bytes_t = std::array<uint8_t, RECORD_SIZE>;

        // The instance that the Z-Wave controller callbacks, which carry no context, are handed to.
        std::atomic<PriorityReturnRouteRecords *> active_instance {nullptr};

        void return_route_request_completed(const zwave_network_management_return_route_request_t *request, sl_status_t status)
        {
            if (auto *instance = active_instance.load()) {
                instance->on_return_route_request_completed(*request, status);
            }
        }

        void return_routes_changed_by_zpc(zwave_node_id_t node_id)
        {
            if (auto *instance = active_instance.load()) {
                instance->remove_all_records(node_id);
            }
        }

        void node_id_assigned(zwave_node_id_t node_id, [[maybe_unused]] bool included_by_us, [[maybe_unused]] zwave_protocol_t inclusion_protocol)
        {
            return_routes_changed_by_zpc(node_id);
        }

        void node_deleted(zwave_node_id_t node_id)
        {
            return_routes_changed_by_zpc(node_id);
        }

        const zwave_controller_callbacks_t callbacks = {
          .on_node_id_assigned               = &node_id_assigned,
          .on_node_deleted                   = &node_deleted,
          .on_return_route_request_completed = &return_route_request_completed,
          .on_return_routes_changed_by_zpc   = &return_routes_changed_by_zpc,
        };
    }  // namespace

    PriorityReturnRouteRecords::PriorityReturnRouteRecords(AttributeStoreInterface &attribute_store, ZwaveNetworkInterface &zwave_network) : store_(attribute_store), network_(zwave_network) {}

    PriorityReturnRouteRecords::~PriorityReturnRouteRecords()
    {
        PriorityReturnRouteRecords *self = this;
        active_instance.compare_exchange_strong(self, nullptr);
    }

    std::optional<priority_return_route_record_t> PriorityReturnRouteRecords::read_record(attribute_store_node_t record_node) const
    {
        record_bytes_t bytes = {};
        if (SL_STATUS_OK != store_.get_reported(record_node, bytes.data(), bytes.size())) {
            return std::nullopt;
        }
        priority_return_route_record_t record = {};
        std::memcpy(&record.destination_node_id, &bytes[DESTINATION_OFFSET], DESTINATION_SIZE);
        std::memcpy(record.priority_route, &bytes[ROUTE_OFFSET], ROUTE_SIZE);
        return record;
    }

    // Deletes the records of a node for which the predicate holds. A value that
    // is not a record, for example from a damaged database, is always deleted.
    template<typename Predicate> void PriorityReturnRouteRecords::remove_records(zwave_node_id_t node_id, Predicate should_remove)
    {
        const attribute_store_node_t node_id_node = store_.node_id_node(node_id);
        if (node_id_node == ATTRIBUTE_STORE_INVALID_NODE) {
            return;
        }

        std::lock_guard<std::mutex> lock(records_mutex_);
        // Walk backwards: deleting a record shifts the ones after it.
        for (size_t i = store_.child_count(node_id_node, network_manager_attributes_t::priority_return_route_record); i > 0; i--) {
            const attribute_store_node_t record_node = store_.child(node_id_node, network_manager_attributes_t::priority_return_route_record, static_cast<uint32_t>(i - 1));
            const auto record                        = read_record(record_node);
            if (!record || should_remove(*record)) {
                store_.delete_node(record_node);
            }
        }
    }

    void PriorityReturnRouteRecords::remove_all_records(zwave_node_id_t node_id)
    {
        remove_records(node_id, [](const priority_return_route_record_t &) { return true; });
    }

    void PriorityReturnRouteRecords::store_record(zwave_node_id_t node_id, const zwave_network_management_return_route_request_t &request)
    {
        const attribute_store_node_t node_id_node = store_.node_id_node(node_id);
        if (node_id_node == ATTRIBUTE_STORE_INVALID_NODE) {
            return;
        }

        record_bytes_t bytes = {};
        std::memcpy(&bytes[DESTINATION_OFFSET], &request.destination_node_id, DESTINATION_SIZE);
        std::memcpy(&bytes[ROUTE_OFFSET], request.priority_route, ROUTE_SIZE);

        std::lock_guard<std::mutex> lock(records_mutex_);
        const attribute_store_node_t record_node = store_.add_node(network_manager_attributes_t::priority_return_route_record, node_id_node);
        if (SL_STATUS_OK != store_.set_reported(record_node, bytes.data(), bytes.size())) {
            sl_log_warning(LOG_TAG, "Could not store the priority return route of NodeID %d", node_id);
        }
    }

    void PriorityReturnRouteRecords::on_return_route_request_completed(const zwave_network_management_return_route_request_t &request, sl_status_t status)
    {
        const zwave_node_id_t node_id = request.node_id;
        switch (request.operation) {
            case ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_ASSIGN_PRIORITY: {
                // Whatever the outcome, the route to this destination is not what was recorded before.
                const zwave_node_id_t destination = request.destination_node_id;
                remove_records(node_id, [destination](const priority_return_route_record_t &record) { return record.destination_node_id == destination; });
                if (status == SL_STATUS_OK) {
                    store_record(node_id, request);
                }
                break;
            }
            case ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE: {
                // Deletes every return route except the one to the SUC, which ZPC is.
                if (status == SL_STATUS_OK) {
                    const zwave_node_id_t suc_node_id = network_.own_node_id();
                    remove_records(node_id, [suc_node_id](const priority_return_route_record_t &record) { return record.destination_node_id != suc_node_id; });
                }
                break;
            }
            case ZWAVE_NETWORK_MANAGEMENT_RETURN_ROUTE_DELETE_SUC: {
                if (status == SL_STATUS_OK) {
                    const zwave_node_id_t suc_node_id = network_.own_node_id();
                    remove_records(node_id, [suc_node_id](const priority_return_route_record_t &record) { return record.destination_node_id == suc_node_id; });
                }
                break;
            }
        }
    }

    sl_status_t PriorityReturnRouteRecords::init()
    {
        if (!store_.is_type_registered(network_manager_attributes_t::priority_return_route_record)) {
            const sl_status_t register_status = store_.register_type(network_manager_attributes_t::priority_return_route_record, "Priority return route record", ATTRIBUTE_NODE_ID, BYTE_ARRAY_STORAGE_TYPE);
            if (register_status != SL_STATUS_OK) {
                return register_status;
            }
        }
        active_instance.store(this);
        return network_.register_controller_callbacks(&callbacks);
    }

    std::vector<priority_return_route_record_t> PriorityReturnRouteRecords::get(zwave_node_id_t node_id) const
    {
        std::vector<priority_return_route_record_t> records;
        const attribute_store_node_t node_id_node = store_.node_id_node(node_id);
        if (node_id_node == ATTRIBUTE_STORE_INVALID_NODE) {
            return records;
        }

        std::lock_guard<std::mutex> lock(records_mutex_);
        const size_t record_count = store_.child_count(node_id_node, network_manager_attributes_t::priority_return_route_record);
        for (size_t i = 0; i < record_count; i++) {
            const attribute_store_node_t record_node = store_.child(node_id_node, network_manager_attributes_t::priority_return_route_record, static_cast<uint32_t>(i));
            if (const auto record = read_record(record_node)) {
                records.push_back(*record);
            }
        }
        return records;
    }
}  // namespace zwave_component
