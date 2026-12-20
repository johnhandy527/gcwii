// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <thread>

#include <gtest/gtest.h>

#include "Core/Core.h"

TEST(HostThread, MarkerIsThreadLocal)
{
  EXPECT_FALSE(Core::IsHostThread());
  Core::DeclareAsHostThread();
  EXPECT_TRUE(Core::IsHostThread());

  bool worker_started_as_host = true;
  bool worker_declared_as_host = false;
  std::thread worker([&] {
    worker_started_as_host = Core::IsHostThread();
    Core::DeclareAsHostThread();
    worker_declared_as_host = Core::IsHostThread();
    Core::UndeclareAsHostThread();
  });
  worker.join();

  EXPECT_FALSE(worker_started_as_host);
  EXPECT_TRUE(worker_declared_as_host);
  EXPECT_TRUE(Core::IsHostThread());
  Core::UndeclareAsHostThread();
  EXPECT_FALSE(Core::IsHostThread());
}
