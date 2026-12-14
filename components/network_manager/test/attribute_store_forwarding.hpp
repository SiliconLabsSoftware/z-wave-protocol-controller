/******************************************************************************
 * # License
 * <b>Copyright 2026 Silicon Laboratories Inc. www.silabs.com</b>
 ******************************************************************************
 * The licensor of this software is Silicon Laboratories Inc. Your use of this
 * software is governed by the terms of the Silicon Labs Master Software License
 * Agreement (MSLA) available at
 * www.silabs.com/about-us/legal/master-software-license-agreement. This
 * software is distributed to you in Source Code format and governed by the
 * sections of the MSLA applicable to Source Code.
 *
 ******************************************************************************/

#ifndef ATTRIBUTE_STORE_FORWARDING_HPP
#define ATTRIBUTE_STORE_FORWARDING_HPP

#include <gmock/gmock.h>

#include "attribute_store.h"
#include "attribute_store_defined_attribute_types.h"
#include "attribute_store_helper.h"
#include "network_manager_mocks.hpp"

namespace zwave_component
{
    /**
     * @brief Makes a mock of the attribute store work on the real attribute store of the test.
     *
     * A test then overrides only the call whose failure it wants to see. The real
     * node lookup of ZPC depends on the Home ID of the controller, so the lookup
     * here goes through the given Home ID.
     */
    inline void forward_to_attribute_store(::testing::NiceMock<MockAttributeStore> &store, zwave_home_id_t home_id)
    {
        using ::testing::_;
        ON_CALL(store, root()).WillByDefault([]() { return attribute_store_get_root(); });
        ON_CALL(store, node_id_node(_)).WillByDefault([home_id](zwave_node_id_t node_id) {
            const attribute_store_node_t home = attribute_store_get_node_child_by_value(attribute_store_get_root(), ATTRIBUTE_HOME_ID, REPORTED_ATTRIBUTE, reinterpret_cast<const uint8_t *>(&home_id), sizeof(home_id), 0);
            return attribute_store_get_node_child_by_value(home, ATTRIBUTE_NODE_ID, REPORTED_ATTRIBUTE, reinterpret_cast<const uint8_t *>(&node_id), sizeof(node_id), 0);
        });
        ON_CALL(store, add_node(_, _)).WillByDefault([](attribute_store_type_t type, attribute_store_node_t parent) { return attribute_store_add_node(type, parent); });
        ON_CALL(store, delete_node(_)).WillByDefault([](attribute_store_node_t node) { return attribute_store_delete_node(node); });
        ON_CALL(store, get_reported(_, _, _)).WillByDefault([](attribute_store_node_t node, void *value, std::size_t size) { return attribute_store_get_reported(node, value, size); });
        ON_CALL(store, set_reported(_, _, _)).WillByDefault([](attribute_store_node_t node, const void *value, std::size_t size) { return attribute_store_set_reported(node, value, size); });
        ON_CALL(store, get_child_reported(_, _, _, _)).WillByDefault([](attribute_store_node_t parent, attribute_store_type_t type, void *value, std::size_t size) { return attribute_store_get_child_reported(parent, type, value, size); });
        ON_CALL(store, child_count(_, _)).WillByDefault([](attribute_store_node_t parent, attribute_store_type_t type) { return attribute_store_get_node_child_count_by_type(parent, type); });
        ON_CALL(store, child(_, _, _)).WillByDefault([](attribute_store_node_t parent, attribute_store_type_t type, std::uint32_t index) { return attribute_store_get_node_child_by_type(parent, type, index); });
        ON_CALL(store, first_parent_with_type(_, _)).WillByDefault([](attribute_store_node_t node, attribute_store_type_t type) { return attribute_store_get_first_parent_with_type(node, type); });
        ON_CALL(store, is_type_registered(_)).WillByDefault([](attribute_store_type_t type) { return attribute_store_is_type_registered(type); });
        ON_CALL(store, register_type(_, _, _, _)).WillByDefault([](attribute_store_type_t type, const char *name, attribute_store_type_t parent_type, attribute_store_storage_type_t storage_type) { return attribute_store_register_type(type, name, parent_type, storage_type); });
        ON_CALL(store, register_callback_by_type(_, _)).WillByDefault([](attribute_store_node_changed_callback_t callback, attribute_store_type_t type) { return attribute_store_register_callback_by_type(callback, type); });
        ON_CALL(store, register_callback_by_type_and_state(_, _, _)).WillByDefault([](attribute_store_node_changed_callback_t callback, attribute_store_type_t type, attribute_store_node_value_state_t state) { return attribute_store_register_callback_by_type_and_state(callback, type, state); });
    }
}  // namespace zwave_component

#endif  // ATTRIBUTE_STORE_FORWARDING_HPP
