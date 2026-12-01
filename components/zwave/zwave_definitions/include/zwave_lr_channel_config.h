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

/**
 * @defgroup zwave_lr_channel_config ZPC Long Range channel configuration mapping
 * @ingroup zwave_definitions
 * @brief Maps ZPC config strings (zpc.lr_channel) to @ref zwave_lr_channel_t values.
 * @{
 */

#if !defined(ZWAVE_LR_CHANNEL_CONFIG_H)
#define ZWAVE_LR_CHANNEL_CONFIG_H

#include "sl_status.h"

#ifdef __cplusplus
extern "C" {
#endif

/// Z-Wave Long Range Channel values, as encoded in the Set/Get Z-Wave Long Range Channel commands
typedef enum {
    ZWAVE_LONG_RANGE_CHANNEL_NOT_SUPPORTED = 0x00,  ///< Z-Wave LR is not supported (Get only)
    ZWAVE_LONG_RANGE_CHANNEL_A             = 0x01,  ///< Z-Wave Long Range Channel A
    ZWAVE_LONG_RANGE_CHANNEL_B             = 0x02,  ///< Z-Wave Long Range Channel B
    ZWAVE_LONG_RANGE_CHANNEL_AUTO          = 0xFF   ///< Channel automatically selected by the Z-Wave algorithm (Set only)
} zwave_lr_channel_t;

/**
 * @brief Parse a ZPC Long Range channel config string ("A", "B" or "auto").
 *
 * @param channel_string Value from zpc.lr_channel or an MQTT payload. Matching is case-insensitive.
 * @param out_channel Parsed channel on success.
 * @return SL_STATUS_OK if recognized, SL_STATUS_FAIL otherwise.
 */
sl_status_t zwave_lr_channel_config_from_string(const char *channel_string, zwave_lr_channel_t *out_channel);

/**
 * @brief Config string for a channel ("A", "B" or "auto").
 *
 * @return The string, or NULL if @p channel has no config string.
 */
const char *zwave_lr_channel_config_to_string(zwave_lr_channel_t channel);

#ifdef __cplusplus
}
#endif

#endif  // ZWAVE_LR_CHANNEL_CONFIG_H
/** @} end zwave_lr_channel_config */
