// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <enet/enet.h>

namespace NetPlayPing
{
bool IsPublicIPv4(enet_uint32 address);
// Internal transport helper; callers must validate untrusted public lobby addresses first.
int Measure(const ENetAddress& address, enet_uint32 timeout_ms);
}  // namespace NetPlayPing
