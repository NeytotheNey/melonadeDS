// The DS's Wi-Fi: melonDS's user-mode network (Slirp), as in the app, on a thread of its own, as its name lookups can take many seconds.
#pragma once

#include <functional>
#include <memory>

#include "Platform.h"
#include "net/Net.h"

namespace Frontend
{

using NetDriverFactory = std::function<std::unique_ptr<melonDS::NetDriver>(const melonDS::Platform::SendPacketCallback& receive)>;

// The network of one game; without [isConnected] nothing the DS sends goes anywhere.
std::shared_ptr<melonDS::Net> MakeNet(bool isConnected);
// The driver gone, so no packet arrives anymore: before the instance that has [net] is destroyed, on the thread that runs it.
void DisconnectNet(melonDS::Net& net);
// MakeNet with [makeDriver]'s driver; both that and the driver's calls run on the thread, which starts with the first packet.
std::shared_ptr<melonDS::Net> MakeNetWith(NetDriverFactory makeDriver);

}
