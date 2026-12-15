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

#ifndef ATTRIBUTE_STORE_INTERFACE_HPP
#define ATTRIBUTE_STORE_INTERFACE_HPP

#include <cstddef>
#include <cstdint>

#include "attribute_store.h"
#include "attribute_store_type_registration.h"
#include "sl_status.h"
#include "zwave_node_id_definitions.h"

namespace zwave_component
{
    /**
     * @brief The attribute store calls that the return route components make.
     *
     * The components use this instead of the C API, so that a unit test can make
     * any call fail and can see what was stored.
     */
    class AttributeStoreInterface
    {
        public:
            virtual ~AttributeStoreInterface() = default;

            /// @return The root of the attribute store.
            virtual attribute_store_node_t root() const = 0;

            /// @return The NodeID attribute of a node of the network, or ATTRIBUTE_STORE_INVALID_NODE if it is not in the network.
            virtual attribute_store_node_t node_id_node(zwave_node_id_t node_id) const = 0;

            /// @return The attribute that was added, or ATTRIBUTE_STORE_INVALID_NODE.
            virtual attribute_store_node_t add_node(attribute_store_type_t type, attribute_store_node_t parent) = 0;

            /// @return SL_STATUS_OK if the attribute and its children are deleted.
            virtual sl_status_t delete_node(attribute_store_node_t node) = 0;

            /// @return SL_STATUS_OK if the reported value has exactly expected_size bytes and was copied to value.
            virtual sl_status_t get_reported(attribute_store_node_t node, void *value, std::size_t expected_size) const = 0;

            /// @return SL_STATUS_OK if the reported value is stored.
            virtual sl_status_t set_reported(attribute_store_node_t node, const void *value, std::size_t size) = 0;

            /// @return The reported value of the first child of the given type, with the semantics of get_reported.
            virtual sl_status_t get_child_reported(attribute_store_node_t parent, attribute_store_type_t type, void *value, std::size_t expected_size) const = 0;

            /// @return The number of children of the given type.
            virtual std::size_t child_count(attribute_store_node_t parent, attribute_store_type_t type) const = 0;

            /// @return The child of the given type at the given index among the children of that type, or ATTRIBUTE_STORE_INVALID_NODE.
            virtual attribute_store_node_t child(attribute_store_node_t parent, attribute_store_type_t type, std::uint32_t index) const = 0;

            /// @return The closest ancestor of the given type, or ATTRIBUTE_STORE_INVALID_NODE.
            virtual attribute_store_node_t first_parent_with_type(attribute_store_node_t node, attribute_store_type_t type) const = 0;

            /// @return Whether the given attribute type is already registered.
            virtual bool is_type_registered(attribute_store_type_t type) const = 0;

            /// Registers an attribute type with its name, mandatory parent type and storage type.
            virtual sl_status_t register_type(attribute_store_type_t type, const char *name, attribute_store_type_t parent_type, attribute_store_storage_type_t storage_type) = 0;

            /// Calls back when an attribute of the given type changes.
            virtual sl_status_t register_callback_by_type(attribute_store_node_changed_callback_t callback, attribute_store_type_t type) = 0;

            /// Calls back when an attribute of the given type changes its value of the given state.
            virtual sl_status_t register_callback_by_type_and_state(attribute_store_node_changed_callback_t callback, attribute_store_type_t type, attribute_store_node_value_state_t value_state) = 0;
    };

    /**
     * @brief Get the shared implementation, built on the attribute store of ZPC.
     * @return Reference to a single instance that lives until the program exits.
     */
    AttributeStoreInterface &default_attribute_store();
}  // namespace zwave_component

#endif  // ATTRIBUTE_STORE_INTERFACE_HPP
