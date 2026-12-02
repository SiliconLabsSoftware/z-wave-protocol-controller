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

#include "zwave_lr_channel_config.h"

#include <stddef.h>
#include <strings.h>

typedef struct {
        const char *config_name;
        zwave_lr_channel_t channel;
} zwave_lr_channel_config_entry_t;

static const zwave_lr_channel_config_entry_t zwave_lr_channel_config_table[] = {
  {"A", ZWAVE_LONG_RANGE_CHANNEL_A},
  {"B", ZWAVE_LONG_RANGE_CHANNEL_B},
  {"auto", ZWAVE_LONG_RANGE_CHANNEL_AUTO},
};

static const size_t zwave_lr_channel_config_table_count = sizeof(zwave_lr_channel_config_table) / sizeof(zwave_lr_channel_config_table[0]);

sl_status_t zwave_lr_channel_config_from_string(const char *channel_string, zwave_lr_channel_t *out_channel)
{
    if (channel_string == NULL || out_channel == NULL) {
        return SL_STATUS_FAIL;
    }
    for (size_t i = 0; i < zwave_lr_channel_config_table_count; i++) {
        if (strcasecmp(channel_string, zwave_lr_channel_config_table[i].config_name) == 0) {
            *out_channel = zwave_lr_channel_config_table[i].channel;
            return SL_STATUS_OK;
        }
    }
    return SL_STATUS_FAIL;
}

const char *zwave_lr_channel_config_to_string(zwave_lr_channel_t channel)
{
    for (size_t i = 0; i < zwave_lr_channel_config_table_count; i++) {
        if (zwave_lr_channel_config_table[i].channel == channel) {
            return zwave_lr_channel_config_table[i].config_name;
        }
    }
    return NULL;
}
