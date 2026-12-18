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

#ifndef ZWAVE_RX_NCP_LINK_HPP
#define ZWAVE_RX_NCP_LINK_HPP

#include "zwapi_init.h"
#include "sl_status.h"
#include <cstddef>
#include <cstdint>

namespace zwave_component
{
    class ncp_link
    {
        public:
            virtual ~ncp_link() = default;

            virtual sl_status_t info(zwapi_chip_data_t &chip, zwapi_protocol_version_information_t &protocol) = 0;
            /// Sends the auto programming command, then makes Z-Wave RX release the port.
            virtual sl_status_t enter_bootloader()                        = 0;
            virtual sl_status_t write(const uint8_t *data, size_t length) = 0;
            /// @returns the number of bytes read, 0 on timeout, -1 on error or hang-up.
            virtual int read(uint8_t *buffer, size_t size, uint32_t timeout_ms) = 0;
            /// Reopens the Z-Wave API and resumes Z-Wave RX. Must run on the thread that called enter_bootloader().
            virtual sl_status_t reconnect() = 0;
    };

    ncp_link &get_ncp_link();
}  // namespace zwave_component

#endif  // ZWAVE_RX_NCP_LINK_HPP
