// Copyright 2026 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <enet/enet.h>
#include <gtest/gtest.h>

#include "Common/Config/Config.h"
#include "Common/ENet.h"
#include "Common/SFMLHelper.h"
#include "Common/ScopeGuard.h"
#include "Common/Version.h"
#include "Core/Boot/Boot.h"
#include "Core/Config/NetplaySettings.h"
#include "Core/NetPlayClient.h"
#include "Core/NetPlayServer.h"

namespace
{
class TestNetPlayUI final : public NetPlay::NetPlayUI
{
public:
  void BootGame(const std::string&, std::unique_ptr<BootSessionData>) override {}
  void StopGame() override {}
  bool IsHosting() const override { return false; }
  void Update() override {}
  void AppendChat(const std::string&) override {}
  void OnMsgChangeGame(const NetPlay::SyncIdentifier&, const std::string&) override {}
  void OnMsgChangeGBARom(int, const NetPlay::GBAConfig&) override {}
  void OnMsgStartGame() override {}
  void OnMsgStopGame() override {}
  void OnMsgPowerButton() override {}
  void OnPlayerConnect(const std::string&) override {}
  void OnPlayerDisconnect(const std::string&) override {}
  void OnPadBufferChanged(u32) override {}
  void OnHostInputAuthorityChanged(bool) override {}
  void OnDesync(u32, const std::string&) override {}
  void OnConnectionLost() override {}
  void OnConnectionError(const std::string&) override {}
  void OnTraversalError(Common::TraversalClient::FailureReason) override {}
  void OnTraversalStateChanged(Common::TraversalClient::State) override {}
  void OnGameStartAborted() override {}
  void OnGolferChanged(bool, const std::string&) override {}
  void OnTtlDetermined(u8) override {}
  bool IsRecording() override { return false; }
  std::shared_ptr<const UICommon::GameFile>
  FindGameFile(const NetPlay::SyncIdentifier&, NetPlay::SyncIdentifierComparison*) override
  {
    return {};
  }
  std::string FindGBARomPath(const std::array<u8, 20>&, std::string_view, int) override { return {}; }
  void ShowGameDigestDialog(const std::string&) override {}
  void SetGameDigestProgress(int, int) override {}
  void SetGameDigestResult(int, const std::string&) override {}
  void AbortGameDigest() override {}
  void OnIndexAdded(bool, std::string) override {}
  void OnIndexRefreshFailed(std::string) override {}
  void ShowChunkedProgressDialog(const std::string&, u64, std::span<const int>) override {}
  void HideChunkedProgressDialog() override {}
  void SetChunkedProgress(int, u64) override {}
  void SetHostWiiSyncData(std::vector<u64>, std::string) override {}
};
}  // namespace

TEST(NetPlayHandshake, MatchingClientConnectsAndDifferentRevisionIsRejected)
{
  Config::Init();
  const Common::ScopeGuard cleanup([] { Config::Shutdown(); });
  Config::SetCurrent(Config::NETPLAY_USE_INDEX, false);
  Config::SetCurrent(Config::NETPLAY_ENABLE_QOS, false);

  if (Common::GetScmDescStr() == "2609a")
  {
    EXPECT_EQ(Common::GetScmRevGitStr(), "409881c34357d0f105fd473167d15ab0bd9c1628");
  }

  TestNetPlayUI host_ui;
  TestNetPlayUI client_ui;
  const NetPlay::NetTraversalConfig direct{false, "", 0, 0};
  NetPlay::NetPlayServer server(0, false, &host_ui, direct);
  ASSERT_TRUE(server.is_connected);
  ASSERT_NE(server.GetPort(), 0);
  {
    NetPlay::NetPlayClient client("127.0.0.1", server.GetPort(), &client_ui, "GCWii", direct);
    ASSERT_TRUE(client.IsConnected());
  }

  std::unique_ptr<ENetHost, decltype(&enet_host_destroy)> remote(
      enet_host_create(nullptr, 1, NetPlay::CHANNEL_COUNT, 0, 0), enet_host_destroy);
  ASSERT_NE(remote, nullptr);
  ENetAddress address{};
  ASSERT_EQ(enet_address_set_host_ip(&address, "127.0.0.1"), 0);
  address.port = server.GetPort();
  ENetPeer* peer = enet_host_connect(remote.get(), &address, NetPlay::CHANNEL_COUNT, 0);
  ASSERT_NE(peer, nullptr);
  ENetEvent event{};
  ASSERT_GT(enet_host_service(remote.get(), &event, 3000), 0);
  ASSERT_EQ(event.type, ENET_EVENT_TYPE_CONNECT);

  sf::Packet login;
  login << std::string("unmatched-revision") << std::string("test") << std::string("other");
  ASSERT_TRUE(Common::ENet::SendPacket(peer, login, NetPlay::DEFAULT_CHANNEL));
  enet_host_flush(remote.get());
  ASSERT_GT(enet_host_service(remote.get(), &event, 3000), 0);
  ASSERT_EQ(event.type, ENET_EVENT_TYPE_RECEIVE);
  sf::Packet response;
  response.append(event.packet->data, event.packet->dataLength);
  enet_packet_destroy(event.packet);
  NetPlay::ConnectionError error{};
  response >> error;
  EXPECT_EQ(error, NetPlay::ConnectionError::VersionMismatch);
  enet_peer_disconnect_now(peer, 0);
}
