// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <array>

#include <gtest/gtest.h>

#include "Common/Config/Config.h"
#include "Common/FileUtil.h"
#include "Common/ScopeGuard.h"
#include "Core/ConfigManager.h"
#include "Core/Core.h"
#include "Core/CoreTiming.h"
#include "Core/HW/Memmap.h"
#include "Core/PowerPC/MMU.h"
#include "Core/PowerPC/PowerPC.h"
#include "Core/System.h"
#include "UICommon/UICommon.h"

TEST(CachedInterpreter, ExecutesIntegerMemoryAndBranchInstructions)
{
  constexpr u32 entry = 0x80003000;
  constexpr u32 data = 0x4000;
  constexpr u32 done = 0x80005000;
  constexpr std::array<u32, 10> program{
      0x38600029,  // li r3, 41
      0x38830001,  // addi r4, r3, 1
      0x3ca08000,  // lis r5, 0x8000
      0x60a54000,  // ori r5, r5, 0x4000
      0x90850000,  // stw r4, 0(r5)
      0x80c50000,  // lwz r6, 0(r5)
      0x2c06002a,  // cmpwi r6, 42
      0x41820008,  // beq +8
      0x38c00000,  // li r6, 0 (skipped)
      0x4e800020,  // blr
  };

  const auto directory = File::CreateTempDir();
  ASSERT_FALSE(directory.empty());
  UICommon::SetUserDirectory(directory);
  Config::Init();
  SConfig::Init();
  Core::DeclareAsCPUThread();
  auto& system = Core::System::GetInstance();
  auto& memory = system.GetMemory();
  auto& power_pc = system.GetPowerPC();
  auto& timing = system.GetCoreTiming();
  memory.Init();
  const Common::ScopeGuard cleanup([&] {
    memory.Shutdown();
    Core::UndeclareAsCPUThread();
    SConfig::Shutdown();
    Config::Shutdown();
    File::DeleteDirRecursively(directory);
  });

  for (const auto core : {PowerPC::CPUCore::Interpreter, PowerPC::CPUCore::CachedInterpreter})
  {
    SCOPED_TRACE(static_cast<int>(core));
    power_pc.Init(core);
    timing.Init();
    const Common::ScopeGuard shutdown_core([&] {
      timing.Shutdown();
      power_pc.Shutdown();
    });
    for (u32 i = 0; i < program.size(); ++i)
      memory.Write_U32(program[i], (entry & 0x7fffffff) + i * 4);
    memory.Write_U32(0, data);

    auto& state = power_pc.GetPPCState();
    // Map GameCube MEM1 as the boot ROM does, exercising the cached core's translated accesses.
    state.spr[SPR_IBAT0U] = state.spr[SPR_DBAT0U] = 0x80001fff;
    state.spr[SPR_IBAT0L] = state.spr[SPR_DBAT0L] = 0x00000002;
    system.GetMMU().DBATUpdated();
    system.GetMMU().IBATUpdated();
    state.msr.IR = 1;
    state.msr.DR = 1;
    PowerPC::MSRUpdated(state);
    state.pc = entry;
    state.npc = entry;
    LR(state) = done;

    for (size_t i = 0; i < 32 && state.pc != done; ++i)
      power_pc.SingleStep();

    EXPECT_EQ(state.pc, done);
    EXPECT_EQ(state.gpr[6], 42u);
    EXPECT_EQ(memory.Read_U32(data), 42u);
  }
}
