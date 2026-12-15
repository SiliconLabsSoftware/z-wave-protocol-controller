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

#include "attribute_store_interface.hpp"

#include "attribute_store_helper.h"
#include "zpc_attribute_store_network_helper.h"

namespace zwave_component
{
    namespace
    {
        class DefaultAttributeStore : public AttributeStoreInterface
        {
            public:
                attribute_store_node_t root() const override
                {
                    return attribute_store_get_root();
                }

                attribute_store_node_t node_id_node(zwave_node_id_t node_id) const override
                {
                    return attribute_store_network_helper_get_zwave_node_id_node(node_id);
                }

                attribute_store_node_t add_node(attribute_store_type_t type, attribute_store_node_t parent) override
                {
                    return attribute_store_add_node(type, parent);
                }

                sl_status_t delete_node(attribute_store_node_t node) override
                {
                    return attribute_store_delete_node(node);
                }

                sl_status_t get_reported(attribute_store_node_t node, void *value, std::size_t expected_size) const override
                {
                    return attribute_store_get_reported(node, value, expected_size);
                }

                sl_status_t set_reported(attribute_store_node_t node, const void *value, std::size_t size) override
                {
                    return attribute_store_set_reported(node, value, size);
                }

                sl_status_t get_child_reported(attribute_store_node_t parent, attribute_store_type_t type, void *value, std::size_t expected_size) const override
                {
                    return attribute_store_get_child_reported(parent, type, value, expected_size);
                }

                std::size_t child_count(attribute_store_node_t parent, attribute_store_type_t type) const override
                {
                    return attribute_store_get_node_child_count_by_type(parent, type);
                }

                attribute_store_node_t child(attribute_store_node_t parent, attribute_store_type_t type, std::uint32_t index) const override
                {
                    return attribute_store_get_node_child_by_type(parent, type, index);
                }

                attribute_store_node_t first_parent_with_type(attribute_store_node_t node, attribute_store_type_t type) const override
                {
                    return attribute_store_get_first_parent_with_type(node, type);
                }

                bool is_type_registered(attribute_store_type_t type) const override
                {
                    return attribute_store_is_type_registered(type);
                }

                sl_status_t register_type(attribute_store_type_t type, const char *name, attribute_store_type_t parent_type, attribute_store_storage_type_t storage_type) override
                {
                    return attribute_store_register_type(type, name, parent_type, storage_type);
                }

                sl_status_t register_callback_by_type(attribute_store_node_changed_callback_t callback, attribute_store_type_t type) override
                {
                    return attribute_store_register_callback_by_type(callback, type);
                }

                sl_status_t register_callback_by_type_and_state(attribute_store_node_changed_callback_t callback, attribute_store_type_t type, attribute_store_node_value_state_t value_state) override
                {
                    return attribute_store_register_callback_by_type_and_state(callback, type, value_state);
                }
        };
    }  // namespace

    AttributeStoreInterface &default_attribute_store()
    {
        static DefaultAttributeStore instance;
        return instance;
    }
}  // namespace zwave_component
