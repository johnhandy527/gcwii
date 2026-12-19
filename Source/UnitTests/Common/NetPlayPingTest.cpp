// SPDX-License-Identifier: GPL-2.0-or-later
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <memory>
#include <thread>

#include <enet/enet.h>
#include <gtest/gtest.h>

#include "../../iOS/Library/NetPlay.h"
#include "../../iOS/Library/NetPlayPing.h"
#include "../../iOS/Library/NetPlayPingQuality.h"
#include "Common/TraversalClient.h"
#include "Common/TraversalProto.h"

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
  EXPECT_EQ(DOLNetPlayProbeTraversal(nullptr, "127.0.0.1", 6262, 0), -1);
  EXPECT_EQ(DOLNetPlayProbeTraversal("TOO-LONG-CODE", "127.0.0.1", 6262, 0), -1);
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

TEST(NetPlayPing, TraversalHandshakeIsIsolatedAndBounded)
{
  ASSERT_EQ(enet_initialize(), 0);
  ENetAddress listen{ENET_HOST_ANY, 0};
  std::unique_ptr<ENetHost, decltype(&enet_host_destroy)> room(
      enet_host_create(&listen, 8, 2, 0, 0), enet_host_destroy);
  ASSERT_NE(room, nullptr);
  ENetAddress room_address{};
  ASSERT_EQ(enet_socket_get_address(room->socket, &room_address), 0);
  ASSERT_EQ(enet_address_set_host_ip(&room_address, "127.0.0.1"), 0);
  ASSERT_NE(room_address.port, 0);

  const ENetSocket socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
  ASSERT_NE(socket, ENET_SOCKET_NULL);
  ENetAddress local{};
  ASSERT_EQ(enet_address_set_host_ip(&local, "127.0.0.1"), 0);
  ASSERT_EQ(enet_socket_bind(socket, &local), 0);
  ASSERT_EQ(enet_socket_get_address(socket, &local), 0);
  ASSERT_EQ(enet_socket_set_option(socket, ENET_SOCKOPT_NONBLOCK, 1), 0);
  ASSERT_FALSE(Common::g_TraversalClient);
  ASSERT_TRUE(Common::EnsureTraversalClient("127.0.0.1", local.port, 0, 0));
  Common::TraversalClient* original_global = Common::g_TraversalClient.get();

  std::atomic<bool> stop{false};
  std::atomic<int> app_packets{0};
  std::thread server([&] {
    while (!stop)
    {
      Common::TraversalPacket packet{};
      ENetAddress from{};
      ENetBuffer buffer{&packet, sizeof(packet)};
      const int received = enet_socket_receive(socket, &from, &buffer, 1);
      if (received == static_cast<int>(sizeof(packet)) &&
          packet.type != Common::TraversalPacketType::Ack)
      {
        Common::TraversalPacket response{};
        response.type = Common::TraversalPacketType::Ack;
        response.requestId = packet.requestId;
        response.ack.ok = 1;
        ENetBuffer out{&response, sizeof(response)};
        enet_socket_send(socket, &from, &out, 1);
        if (packet.type == Common::TraversalPacketType::HelloFromClient)
        {
          response = {};
          response.type = Common::TraversalPacketType::HelloFromServer;
          response.requestId = 42;
          response.helloFromServer.ok = 1;
          std::memcpy(response.helloFromServer.yourHostId.data(), "LOCAL001", 8);
          enet_socket_send(socket, &from, &out, 1);
        }
        if (packet.type == Common::TraversalPacketType::ConnectPlease)
        {
          response = {};
          response.type = Common::TraversalPacketType::ConnectReady;
          response.requestId = 43;
          response.connectReady.requestId = packet.requestId;
          response.connectReady.address.address[0] = room_address.host;
          response.connectReady.address.port = htons(room_address.port);
          enet_socket_send(socket, &from, &out, 1);
        }
      }
      ENetEvent event{};
      while (enet_host_service(room.get(), &event, 0) > 0)
      {
        if (event.type == ENET_EVENT_TYPE_RECEIVE)
        {
          ++app_packets;
          enet_packet_destroy(event.packet);
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  });

  std::array<int, 4> pings{};
  std::array<std::thread, 4> clients;
  for (size_t i = 0; i < clients.size(); ++i)
    clients[i] = std::thread([&, i] {
      pings[i] = NetPlayPing::MeasureTraversal("ROOM0001", "127.0.0.1", local.port, 0, 1500, true);
    });
  for (auto& client : clients)
    client.join();
  const int refused_private =
      NetPlayPing::MeasureTraversal("ROOM0001", "127.0.0.1", local.port, 0, 1500, false);
  EXPECT_NE(original_global, nullptr);
  EXPECT_EQ(Common::g_TraversalClient.get(), original_global);
  Common::ReleaseTraversalClient();
  stop = true;
  server.join();
  // The traversal socket remains bound but no server is servicing it.
  EXPECT_EQ(NetPlayPing::MeasureTraversal("ROOM0001", "127.0.0.1", local.port, 0, 100, true), -1);
  enet_socket_destroy(socket);
  for (const int ping : pings)
    EXPECT_GT(ping, 0);
  EXPECT_EQ(refused_private, -1);
  EXPECT_EQ(app_packets.load(), 0);
}
