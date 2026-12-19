// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

constexpr unsigned NetPlayConnectionBars(int ping_ms)
{
  if (ping_ms <= 0)
    return 0;
  if (ping_ms <= 50)
    return 4;
  if (ping_ms <= 100)
    return 3;
  if (ping_ms <= 200)
    return 2;
  return 1;
}
