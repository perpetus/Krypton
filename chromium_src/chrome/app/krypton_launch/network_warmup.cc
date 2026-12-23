// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/app/krypton_launch/network_warmup.h"

#include <windows.h>
#include <winsock2.h>

#include <iphlpapi.h>

#include <array>
#include <cstddef>

#include "base/memory/self_deleting.h"
#include "base/threading/platform_thread.h"
#include "chrome/app/krypton_launch/launch_markers.h"
#include "chrome/app/krypton_launch/running_browser.h"

namespace krypton_launch {
namespace {

// The system libraries are loaded by hand to keep them out of chrome.exe's
// imports, because every sandboxed process runs that file too.
HMODULE LoadSystemLibrary(const wchar_t* name) {
  return ::LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
}

// Asks for the first network, as NetworkChangeNotifierWin does.
void AskForNetwork() {
  const HMODULE library = LoadSystemLibrary(L"ws2_32.dll");
  if (!library) {
    return;
  }
  const auto startup = reinterpret_cast<decltype(&::WSAStartup)>(
      ::GetProcAddress(library, "WSAStartup"));
  const auto begin = reinterpret_cast<decltype(&::WSALookupServiceBeginW)>(
      ::GetProcAddress(library, "WSALookupServiceBeginW"));
  const auto end = reinterpret_cast<decltype(&::WSALookupServiceEnd)>(
      ::GetProcAddress(library, "WSALookupServiceEnd"));
  // Never undone, like the browser's own call: WSACleanup() would unload the
  // provider again.
  WSADATA data{};
  if (!startup || !begin || !end || startup(MAKEWORD(2, 2), &data) != 0) {
    return;
  }
  WSAQUERYSETW query{.dwSize = sizeof(query), .dwNameSpace = NS_NLA};
  HANDLE lookup = nullptr;
  if (begin(&query, LUP_RETURN_ALL, &lookup) == 0) {
    end(lookup);
  }
}

// Lists the network adapters, as net::GetNetworkList() does.
void AskForAdapters() {
  const HMODULE library = LoadSystemLibrary(L"iphlpapi.dll");
  if (!library) {
    return;
  }
  const auto list = reinterpret_cast<decltype(&::GetAdaptersAddresses)>(
      ::GetProcAddress(library, "GetAdaptersAddresses"));
  if (!list) {
    return;
  }
  // A list that doesn't fit has still been asked for.
  alignas(IP_ADAPTER_ADDRESSES) std::array<std::byte, 15000> buffer;
  ULONG size = static_cast<ULONG>(buffer.size());
  list(AF_UNSPEC,
       GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST |
           GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_SKIP_DNS_INFO,
       nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &size);
}

class NetworkWarmupThread final : public base::PlatformThread::Delegate,
                                  public base::SelfDeleting {
 public:
  explicit NetworkWarmupThread(base::SelfDeletingPassKey key)
      : SelfDeleting(key) {}

  void ThreadMain() override {
    base::PlatformThread::SetName("KryptonNetworkWarmup");
    MarkLaunch(kMarkNetworkBegin);
    AskForNetwork();
    AskForAdapters();
    MarkLaunch(kMarkNetworkEnd);
    delete this;
  }

 private:
  ~NetworkWarmupThread() override = default;
};

}  // namespace

void StartNetworkWarmup(const base::CommandLine& command_line) {
  if (IsLaunchStepOff(L"KRYPTON_NETWORK_WARMUP") ||
      !OpensFirstWindow(command_line)) {
    return;
  }
  base::PlatformThread::CreateNonJoinable(
      0, base::MakeSelfDeleting<NetworkWarmupThread>());
}

}  // namespace krypton_launch
