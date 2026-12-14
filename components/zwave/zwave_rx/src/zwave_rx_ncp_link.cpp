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

#include "zwave_rx_ncp_link.hpp"
#include "zwave_rx_process.hpp"
#include "zwapi_protocol_basis.h"
#include <sys/poll.h>
#include <unistd.h>
#include <errno.h>

extern zwave_component::zwave_rx_process *zwave_rx_process_instance;

namespace zwave_component
{
    namespace
    {
        class ncp_link_impl : public ncp_link
        {
            public:
                sl_status_t info(zwapi_chip_data_t &chip, zwapi_protocol_version_information_t &protocol) override
                {
                    zwapi_get_chip_data(&chip);
                    return zwapi_get_protocol_version(&protocol);
                }

                sl_status_t enter_bootloader() override
                {
                    if (zwave_rx_process_instance == nullptr) {
                        return SL_STATUS_FAIL;
                    }
                    sl_status_t status = zwapi_enable_auto_program_mode();
                    if (status != SL_STATUS_OK) {
                        return status;
                    }
                    return zwave_rx_process_instance->release_port();
                }

                sl_status_t write(const uint8_t *data, size_t length) override
                {
                    if (zwave_rx_process_instance == nullptr) {
                        return SL_STATUS_FAIL;
                    }
                    const int fd = zwave_rx_process_instance->connection_fd();
                    size_t done  = 0;
                    while (done < length) {
                        ssize_t written = ::write(fd, data + done, length - done);
                        if (written < 0) {
                            if (errno == EINTR) {
                                continue;
                            }
                            return SL_STATUS_FAIL;
                        }
                        done += written;
                    }
                    return SL_STATUS_OK;
                }

                int read(uint8_t *buffer, size_t size, uint32_t timeout_ms) override
                {
                    if (zwave_rx_process_instance == nullptr) {
                        return -1;
                    }
                    pollfd pfd = {zwave_rx_process_instance->connection_fd(), POLLIN, 0};
                    int result;
                    while ((result = poll(&pfd, 1, timeout_ms)) < 0) {
                        if (errno != EINTR) {
                            return -1;
                        }
                    }
                    if (result == 0) {
                        return 0;
                    }
                    if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) {
                        return -1;
                    }
                    ssize_t count;
                    while ((count = ::read(pfd.fd, buffer, size)) < 0) {
                        if (errno != EINTR) {
                            return -1;
                        }
                    }
                    return count;
                }

                sl_status_t reconnect() override
                {
                    if (zwave_rx_process_instance == nullptr) {
                        return SL_STATUS_FAIL;
                    }
                    return zwave_rx_process_instance->reconnect();
                }
        };
    }  // namespace

    ncp_link &get_ncp_link()
    {
        static ncp_link_impl instance;
        return instance;
    }
}  // namespace zwave_component
