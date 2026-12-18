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

#include "otw_stop.hpp"
#include "threading.hpp"
#include <gtest/gtest.h>
#include <csignal>
#include <cstdlib>
#include <thread>
#include <unistd.h>

// Real installed handlers handle either idle signal without allowing later admission.
TEST(StopSignals, IdleSignalStops)
{
    for (const int signal: {SIGINT, SIGTERM}) {
        EXPECT_EXIT(
          {
              if (otw::setup_stop_signals() != SL_STATUS_OK)
                  _exit(1);
              raise(signal);
              otw::poll_stop_signals();
              std::exit(otw::stop_requested() && !otw::try_begin_update() && threading::threading::is_kill_switch_activated() ? 0 : 1);
          },
          testing::ExitedWithCode(0),
          "");
    }
}
// First signal defers through completion, blocks new work and then requests normal shutdown.
TEST(StopSignals, FirstSignalDefersUntilCompletion)
{
    for (const int signal: {SIGINT, SIGTERM}) {
        EXPECT_EXIT(
          {
              if (otw::setup_stop_signals() != SL_STATUS_OK || !otw::try_begin_update())
                  _exit(1);
              raise(signal);
              otw::poll_stop_signals();
              if (!otw::update_running() || threading::threading::is_kill_switch_activated() || otw::try_begin_update())
                  _exit(1);
              otw::end_update();
              otw::poll_stop_signals();
              std::exit(!otw::update_running() && threading::threading::is_kill_switch_activated() ? 0 : 1);
          },
          testing::ExitedWithCode(0),
          "");
    }
}
// Mixed signals before a poll preserve deferral evidence and force immediate abandonment.
TEST(StopSignals, SecondSignalForcesStop)
{
    for (const int signal: {SIGINT, SIGTERM}) {
        EXPECT_EXIT(
          {
              if (otw::setup_stop_signals() != SL_STATUS_OK || !otw::try_begin_update())
                  _exit(1);
              raise(signal);
              raise(signal == SIGINT ? SIGTERM : SIGINT);
              otw::poll_stop_signals();
              std::exit(otw::forced_stop_requested() && threading::threading::is_kill_switch_activated() ? 0 : 1);
          },
          testing::ExitedWithCode(0),
          "");
    }
}
// Admission and signal transitions cannot both treat the process as idle.
TEST(StopSignals, SignalRacesAdmission)
{
    EXPECT_EXIT(
      {
          if (otw::setup_stop_signals() != SL_STATUS_OK)
              _exit(1);
          bool admitted = false;
          std::thread contender([&] { admitted = otw::try_begin_update(); });
          raise(SIGTERM);
          contender.join();
          if (!otw::stop_requested() || otw::try_begin_update())
              _exit(1);
          if (admitted) {
              if (otw::forced_stop_requested())
                  _exit(1);
              otw::end_update();
          } else if (!otw::forced_stop_requested())
              _exit(1);
          otw::poll_stop_signals();
          std::exit(threading::threading::is_kill_switch_activated() ? 0 : 1);
      },
      testing::ExitedWithCode(0),
      "");
}
