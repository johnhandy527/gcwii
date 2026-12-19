// SPDX-License-Identifier: GPL-2.0-or-later
#include "NetPlayPing.h"
#include "NetPlay.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>

#include "Core/NetPlayProto.h"

namespace NetPlayPing
{
bool IsPublicIPv4(enet_uint32 address)
{
  const enet_uint32 ip = ntohl(address);
  const unsigned first = ip >> 24;
  const unsigned second = (ip >> 16) & 255;
  // Room entries are untrusted; do not use public-lobby probes to scan local networks.
  return first != 0 && first != 10 && first != 127 && first < 224 &&
         !(first == 100 && second >= 64 && second <= 127) &&
         !(first == 169 && second == 254) && !(first == 172 && second >= 16 && second <= 31) &&
         !(first == 192 && second == 168) && !(first == 198 && (second == 18 || second == 19));
}

int Measure(const ENetAddress& address, enet_uint32 timeout_ms)
{
  static std::once_flag initialized;
  static int initialization_result = -1;
  std::call_once(initialized, [] { initialization_result = enet_initialize(); });
  if (initialization_result != 0 || !address.port)
    return -1;

  using Host = std::unique_ptr<ENetHost, decltype(&enet_host_destroy)>;
  Host host(enet_host_create(nullptr, 1, NetPlay::CHANNEL_COUNT, 0, 0), enet_host_destroy);
  if (!host)
    return -1;
  host->mtu = std::min(host->mtu, NetPlay::MAX_ENET_MTU);
  const auto start = std::chrono::steady_clock::now();
  ENetPeer* peer = enet_host_connect(host.get(), &address, NetPlay::CHANNEL_COUNT, 0);
  if (!peer)
    return -1;

  const auto deadline = start + std::chrono::milliseconds(timeout_ms);
  int result = -1;
  ENetEvent event{};
  while (std::chrono::steady_clock::now() < deadline)
  {
    const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now());
    const int serviced = enet_host_service(host.get(), &event,
                                           static_cast<enet_uint32>(std::max<int64_t>(1, remaining.count())));
    if (serviced <= 0)
      break;
    if (event.type == ENET_EVENT_TYPE_CONNECT)
    {
      const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start).count();
      result = static_cast<int>(std::max<int64_t>(1, elapsed));
      break;
    }
    if (event.type == ENET_EVENT_TYPE_RECEIVE)
      enet_packet_destroy(event.packet);
    if (event.type == ENET_EVENT_TYPE_DISCONNECT)
      break;
  }
  // No NetPlay login packet was sent, so this peer was never added as a player.
  enet_peer_disconnect_now(peer, 0);
  return result;
}
}  // namespace NetPlayPing

extern "C" __attribute__((visibility("default"))) int DOLNetPlayProbePing(const char* address,
                                                                          uint16_t port)
{
  ENetAddress target{};
  if (!address || !port || enet_address_set_host_ip(&target, address) != 0 ||
      !NetPlayPing::IsPublicIPv4(target.host))
    return -1;
  target.port = port;
  return NetPlayPing::Measure(target, 2000);
}
