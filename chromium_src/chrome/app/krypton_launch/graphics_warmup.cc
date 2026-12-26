// Copyright 2026 The Krypton Authors
// Use of this source code is governed by the GPL-3.0 license in LICENSE.

#include "chrome/app/krypton_launch/graphics_warmup.h"

#include <windows.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <atomic>
#include <string>
#include <utility>

#include "base/memory/self_deleting.h"
#include "base/strings/string_number_conversions_win.h"
#include "base/threading/platform_thread.h"
#include "base/time/time.h"
#include "base/win/scoped_handle.h"
#include "chrome/app/krypton_launch/launch_markers.h"
#include "chrome/app/krypton_launch/running_browser.h"

namespace krypton_launch {
namespace {

// Released anyway after this, in case startup never reports its end.
constexpr base::TimeDelta kLongestHold = base::Seconds(60);

std::atomic<bool> g_active = false;

// chrome.exe creates the event and krypton.dll, which shares no code with it,
// opens it by name.
std::wstring ReleaseEventName() {
  return L"Local\\KryptonGraphicsWarmup-" +
         base::NumberToWString(::GetCurrentProcessId());
}

class GraphicsWarmupThread final : public base::PlatformThread::Delegate,
                                   public base::SelfDeleting {
 public:
  GraphicsWarmupThread(base::win::ScopedHandle release,
                       base::SelfDeletingPassKey key)
      : SelfDeleting(key), release_(std::move(release)) {}

  void ThreadMain() override {
    base::PlatformThread::SetName("KryptonGraphicsWarmup");
    MarkLaunch(kMarkGraphicsBegin);
    auto device = CreateDevice();
    MarkLaunch(kMarkGraphicsEnd);
    if (device) {
      ::WaitForSingleObject(release_.get(),
                            static_cast<DWORD>(kLongestHold.InMilliseconds()));
      device.Reset();
    }
    g_active = false;
    delete this;
  }

 private:
  ~GraphicsWarmupThread() override = default;

  // The default adapter is DXGI's first, which the interface also uses. Loading
  // the library by hand keeps Direct3D out of chrome.exe's imports, because
  // every sandboxed process runs that file too.
  static Microsoft::WRL::ComPtr<ID3D11Device> CreateDevice() {
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    const HMODULE library =
        ::LoadLibraryExW(L"d3d11.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto create =
        library ? reinterpret_cast<PFN_D3D11_CREATE_DEVICE>(
                      ::GetProcAddress(library, "D3D11CreateDevice"))
                : nullptr;
    if (!create ||
        FAILED(create(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                      D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0,
                      D3D11_SDK_VERSION, &device, nullptr, nullptr))) {
      return nullptr;
    }
    return device;
  }

  const base::win::ScopedHandle release_;
};

}  // namespace

void StartGraphicsWarmup(const base::CommandLine& command_line) {
  if (IsLaunchStepOff(L"KRYPTON_GRAPHICS_WARMUP") ||
      !OpensFirstWindow(command_line)) {
    return;
  }
  base::win::ScopedHandle release(::CreateEventW(
      nullptr, /*bManualReset=*/TRUE, FALSE, ReleaseEventName().c_str()));
  if (!release.is_valid()) {
    return;
  }
  g_active = true;
  if (!base::PlatformThread::CreateNonJoinable(
          0,
          base::MakeSelfDeleting<GraphicsWarmupThread>(std::move(release)))) {
    g_active = false;
  }
}

bool IsGraphicsWarmupActive() {
  return g_active;
}

void ReleaseGraphicsWarmup() {
  const base::win::ScopedHandle release(
      ::OpenEventW(EVENT_MODIFY_STATE, FALSE, ReleaseEventName().c_str()));
  if (release.is_valid()) {
    ::SetEvent(release.get());
  }
}

}  // namespace krypton_launch
