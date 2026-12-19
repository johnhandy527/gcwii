// SPDX-License-Identifier: GPL-2.0-or-later
#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include <enet/enet.h>
#include <gtest/gtest.h>

#include "../../iOS/Library/NetPlay.h"
#include "../../iOS/Library/NetPlayPing.h"
#include "../../iOS/Library/NetPlayPingQuality.h"

TEST(NetPlayPing, SignalBars)
{
  EXPECT_EQ(NetPlayConnectionBars(-1), 0u);
  EXPECT_EQ(NetPlayConnectionBars(0), 0u);
  EXPECT_EQ(NetPlayConnectionBars(50), 4u);
  EXPECT_EQ(NetPlayConnectionBars(51), 3u);
  EXPECT_EQ(NetPlayConnectionBars(100), 3u);
  EXPECT_EQ(NetPlayConnectionBars(101), 2u);
  EXPECT_EQ(NetPlayConnectionBars(200), 2u);
  EXPECT_EQ(NetPlayConnectionBars(201), 1u);
}

TEST(NetPlayPing, RejectsNonPublicAndInvalidAddresses)
{
  for (const char* address : {"127.0.0.1", "10.0.0.1", "192.168.1.1", "172.16.0.1",
                              "100.64.0.1", "169.254.1.1", "224.0.0.1", "invalid"})
  {
    EXPECT_EQ(DOLNetPlayProbePing(address, 2626), -1) << address;
  }
  EXPECT_EQ(DOLNetPlayProbePing(nullptr, 2626), -1);
  EXPECT_EQ(DOLNetPlayProbePing("8.8.8.8", 0), -1);
  ENetAddress public_address{};
  ASSERT_EQ(enet_address_set_host_ip(&public_address, "8.8.8.8"), 0);
  EXPECT_TRUE(NetPlayPing::IsPublicIPv4(public_address.host));
}

TEST(NetPlayPing, TransportHandshakeAndTimeout)
{
  ASSERT_EQ(enet_initialize(), 0);
  ENetAddress listen{ENET_HOST_ANY, 0};
  std::unique_ptr<ENetHost, decltype(&enet_host_destroy)> server(
      enet_host_create(&listen, 8, 2, 0, 0), enet_host_destroy);
  ASSERT_NE(server, nullptr);
  ENetAddress target{};
  ASSERT_EQ(enet_socket_get_address(server->socket, &target), 0);
  ASSERT_EQ(enet_address_set_host_ip(&target, "127.0.0.1"), 0);
  ASSERT_NE(target.port, 0);

  std::atomic<bool> stop{false};
  std::atomic<int> received_datagrams{0}, busy_peers{-1}, packets{0};
  std::thread thread([&] {
    while (!stop)
    {
      ENetEvent event{};
      const int result = enet_host_service(server.get(), &event, 10);
      if (result > 0 && event.type == ENET_EVENT_TYPE_RECEIVE)
      {
        ++packets;
        enet_packet_destroy(event.packet);
      }
      received_datagrams = static_cast<int>(server->totalReceivedPackets);
      int busy = 0;
      for (size_t i = 0; i < server->peerCount; ++i)
        busy += server->peers[i].state != ENET_PEER_STATE_DISCONNECTED;
      busy_peers = busy;
    }
  });

  const int ping = NetPlayPing::Measure(target, 1500);
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while ((received_datagrams == 0 || busy_peers != 0) &&
         std::chrono::steady_clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(5));

  std::array<int, 4> concurrent_pings{};
  std::array<std::thread, 4> clients;
  for (size_t i = 0; i < clients.size(); ++i)
    clients[i] = std::thread([&, i] { concurrent_pings[i] = NetPlayPing::Measure(target, 1500); });
  for (auto& client : clients)
    client.join();
  deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (busy_peers != 0 && std::chrono::steady_clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  stop = true;
  thread.join();
  EXPECT_GT(ping, 0);
  for (const int value : concurrent_pings)
    EXPECT_GT(value, 0);
  EXPECT_GT(received_datagrams.load(), 0);
  EXPECT_EQ(busy_peers.load(), 0);
  EXPECT_EQ(packets.load(), 0);

  // The socket remains bound but no server is servicing it.
  EXPECT_EQ(NetPlayPing::Measure(target, 100), -1);
}
