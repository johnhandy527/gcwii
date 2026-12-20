// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>
#include <cstddef>
#include <cstring>

#include <gtest/gtest.h>

#include "Common/ChunkFile.h"

TEST(ChunkFile, PointerOffsetsAreBoundedWhenLoading)
{
  std::array<u8, 4> buffer{};
  for (const ptrdiff_t offset : {ptrdiff_t{-1}, ptrdiff_t{5}})
  {
    std::array<u8, sizeof(offset)> data{};
    std::memcpy(data.data(), &offset, sizeof(offset));
    u8* cursor = data.data();
    u8* target = buffer.data();
    PointerWrap reader(&cursor, data.size(), PointerWrap::Mode::Read);
    EXPECT_FALSE(reader.DoPointer(target, buffer.data(), buffer.size()));
    EXPECT_TRUE(reader.IsMeasureMode());
    EXPECT_EQ(target, buffer.data());
  }

  const ptrdiff_t offset = 4;
  std::array<u8, sizeof(offset)> data{};
  std::memcpy(data.data(), &offset, sizeof(offset));
  u8* cursor = data.data();
  u8* target = buffer.data();
  PointerWrap reader(&cursor, data.size(), PointerWrap::Mode::Read);
  EXPECT_TRUE(reader.DoPointer(target, buffer.data(), buffer.size()));
  EXPECT_EQ(target, buffer.data() + buffer.size());
}
