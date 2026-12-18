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

#ifndef OTW_STOP_HPP
#define OTW_STOP_HPP
#include "sl_status.h"
namespace otw
{
    // Process-lifetime, signal-safe admission/stop arbitration. No object capture.
    bool try_begin_update() noexcept;
    void end_update() noexcept;
    bool update_running() noexcept;
    bool stop_requested() noexcept;
    bool forced_stop_requested() noexcept;
    bool stop_now() noexcept;
    sl_status_t setup_stop_signals();
    // Main-thread polling performs logging and kill-switch activation outside signals.
    void poll_stop_signals();
}  // namespace otw
#endif
