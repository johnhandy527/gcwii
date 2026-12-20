// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <gtest/gtest.h>

#include "Common/Config/Config.h"
#include "Core/Config/MainSettings.h"
#include "Core/Config/WiimoteSettings.h"
#include "Core/ConfigLoaders/NetPlayConfigLoader.h"
#include "Core/HW/SI/SI_Device.h"
#include "Core/HW/Wiimote.h"
#include "Core/NetPlayProto.h"

TEST(NetPlayConfigLoader, MapsControllersLikeDolphin2609a)
{
  using namespace SerialInterface;
  Config::Init();
  Config::SetCurrent(Config::GetInfoForSIDevice(0), SIDEVICE_GC_TARUKONGA);
  Config::SetCurrent(Config::GetInfoForSIDevice(1), SIDEVICE_DANCEMAT);
  {
    NetPlay::NetSettings settings{};
    settings.local_player_id = 1;
    settings.pad_map = {0, 2, 1, 1};
    settings.gba_config[2].enabled = true;
    settings.wiimote_map = {0, 1, 2, 0};
    Config::Layer layer(ConfigLoaders::GenerateNetPlayConfigLoader(settings));
    EXPECT_EQ(layer.Get(Config::GetInfoForSIDevice(0)), SIDEVICE_NONE);
    EXPECT_EQ(layer.Get(Config::GetInfoForSIDevice(1)), SIDEVICE_GC_TARUKONGA);
    EXPECT_EQ(layer.Get(Config::GetInfoForSIDevice(2)), SIDEVICE_GC_GBA_EMULATED);
    EXPECT_EQ(layer.Get(Config::GetInfoForSIDevice(3)), SIDEVICE_DANCEMAT);
    EXPECT_EQ(layer.Get(Config::GetInfoForWiimoteSource(0)), WiimoteSource::None);
    EXPECT_EQ(layer.Get(Config::GetInfoForWiimoteSource(1)), WiimoteSource::Emulated);
    EXPECT_EQ(layer.Get(Config::GetInfoForWiimoteSource(2)), WiimoteSource::Emulated);
  }
  Config::Shutdown();
}
