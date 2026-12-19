// SPDX-License-Identifier: GPL-2.0-or-later
#include "NetPlayPing.h"
#include "NetPlay.h"

#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>

#include "Common/TraversalClient.h"
#include "Core/NetPlayProto.h"

namespace NetPlayPing
{
namespace
{
bool InitializeENet()
{
  static std::once_flag initialized;
  static int initialization_result = -1;
  std::call_once(initialized, [] { initialization_result = enet_initialize(); });
  return initialization_result == 0;
}

thread_local Common::TraversalClient* s_probe_client = nullptr;

int ENET_CALLBACK InterceptProbe(ENetHost* host, ENetEvent* event)
{
  return s_probe_client && s_probe_client->HandleIncomingPacket(host, event) ? 1 : 0;
}

class TraversalProbe final : public Common::TraversalClientClient
{
public:
  TraversalProbe(ENetHost* host, const std::string& code, bool allow_private)
      : m_host(host), m_code(code), m_allow_private(allow_private)
  {
  }

  void SetClient(Common::TraversalClient* client) { m_client = client; }
  void OnTraversalStateChanged() override
  {
    if (m_client->HasFailed())
      m_finished = true;
    else if (m_client->IsConnected() && !m_requested)
    {
      m_requested = true;
      m_client->ConnectToClient(m_code);
    }
  }
  void OnConnectReady(ENetAddress address) override
  {
    if (!address.port || (!m_allow_private && !IsPublicIPv4(address.host)))
    {
      m_finished = true;
      return;
    }
    m_started = std::chrono::steady_clock::now();
    m_peer = enet_host_connect(m_host, &address, NetPlay::CHANNEL_COUNT, 0);
    if (!m_peer)
      m_finished = true;
  }
  void OnConnectFailed(Common::TraversalConnectFailedReason) override { m_finished = true; }
  void OnTtlDetermined(u8) override {}

  ENetPeer* m_peer = nullptr;
  std::chrono::steady_clock::time_point m_started{};
  bool m_finished = false;

private:
  ENetHost* m_host;
  std::string m_code;
  bool m_allow_private;
  bool m_requested = false;
  Common::TraversalClient* m_client = nullptr;
};
}  // namespace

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
  if (!InitializeENet() || !address.port)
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

int MeasureTraversal(const std::string& code, const std::string& server, enet_uint16 server_port,
                     enet_uint16 server_port_alt, enet_uint32 timeout_ms, bool allow_private)
{
  if (!InitializeENet() || code.empty() || code.size() > Common::NETPLAY_CODE_SIZE ||
      server.empty() || !server_port || s_probe_client)
    return -1;

  using Host = std::unique_ptr<ENetHost, decltype(&enet_host_destroy)>;
  Host host(enet_host_create(nullptr, 1, NetPlay::CHANNEL_COUNT, 0, 0), enet_host_destroy);
  if (!host)
    return -1;
  host->mtu = std::min(host->mtu, NetPlay::MAX_ENET_MTU);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  Common::TraversalClient client(host.get(), server, server_port, server_port_alt);
  s_probe_client = &client;
  host->intercept = InterceptProbe;
  TraversalProbe callback(host.get(), code, allow_private);
  callback.SetClient(&client);
  client.m_Client = &callback;
  callback.OnTraversalStateChanged();

  int result = -1;
  while (!callback.m_finished && std::chrono::steady_clock::now() < deadline)
  {
    client.HandleResends();
    ENetEvent event{};
    const int serviced = enet_host_service(host.get(), &event, 20);
    if (serviced < 0)
      break;
    if (serviced > 0 && event.type == ENET_EVENT_TYPE_CONNECT && event.peer == callback.m_peer)
    {
      const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - callback.m_started).count();
      result = static_cast<int>(std::max<int64_t>(1, elapsed));
      break;
    }
    if (serviced > 0 && event.type == ENET_EVENT_TYPE_RECEIVE)
      enet_packet_destroy(event.packet);
    if (serviced > 0 && event.type == ENET_EVENT_TYPE_DISCONNECT)
      break;
  }
  if (callback.m_peer)
    enet_peer_disconnect_now(callback.m_peer, 0);
  client.m_Client = nullptr;
  s_probe_client = nullptr;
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

extern "C" __attribute__((visibility("default"))) int DOLNetPlayProbeTraversal(
    const char* code, const char* server, uint16_t server_port, uint16_t server_port_alt)
{
  if (!code || !server)
    return -1;
  return NetPlayPing::MeasureTraversal(code, server, server_port, server_port_alt, 6000, false);
}
