// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <enet/enet.h>
#include <string>

namespace NetPlayPing
{
bool IsPublicIPv4(enet_uint32 address);
// Internal transport helper; callers must validate untrusted public lobby addresses first.
int Measure(const ENetAddress& address, enet_uint32 timeout_ms);
// allow_private is reserved for local fixtures; public lobby probes pass false.
int MeasureTraversal(const std::string& code, const std::string& server, enet_uint16 server_port,
                     enet_uint16 server_port_alt, enet_uint32 timeout_ms, bool allow_private);
}  // namespace NetPlayPing
