#include "chrome/browser/krypton_agent/programs/program_identity.h"

#include <windows.h>

// After windows.h.
#include <softpub.h>
#include <wincrypt.h>
#include <wintrust.h>

#include <algorithm>
#include <array>
#include <vector>

#include "base/file_version_info.h"
#include "base/files/file.h"
#include "base/process/process_handle.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "crypto/hash.h"

namespace krypton_agent {
namespace {

constexpr KnownProgram kPrograms[] = {
    {"claude", L"claude.exe", "Claude Code", "claude"},
    {"codex", L"codex.exe", "Codex", "openai"},
    {"opencode", L"opencode.exe", "OpenCode", "opencode"},
    {"antigravity", L"agy.exe", "Antigravity", "antigravity"},
    {"cursor", L"cursor.exe", "Cursor", "cursor"},
};

constexpr std::wstring_view kShells[] = {L"cmd.exe", L"powershell.exe",
                                         L"pwsh.exe", L"bash.exe", L"sh.exe"};

// They run what they are given, so their name says nothing about it.
constexpr std::wstring_view kRunners[] = {
    L"bun.exe",    L"cscript.exe", L"deno.exe", L"java.exe",
    L"javaw.exe",  L"node.exe",    L"npx.exe",  L"perl.exe",
    L"python.exe", L"python3.exe", L"ruby.exe", L"rundll32.exe",
    L"uv.exe",     L"uvx.exe",     L"wsl.exe",  L"wscript.exe"};

constexpr int kMaxShells = 4;
constexpr size_t kMaxNameBytes = 80;

bool IsNamed(const base::FilePath& path,
             base::span<const std::wstring_view> names) {
  const auto file = path.BaseName();
  return std::ranges::any_of(names, [&file](std::wstring_view name) {
    return base::FilePath::CompareEqualIgnoreCase(file.value(), name);
  });
}

// The name of the certificate behind a valid signature.
std::string SignerOf(const base::FilePath& path) {
  WINTRUST_FILE_INFO file{.cbStruct = sizeof(file),
                          .pcwszFilePath = path.value().c_str()};
  WINTRUST_DATA data{
      .cbStruct = sizeof(data),
      .dwUIChoice = WTD_UI_NONE,
      .fdwRevocationChecks = WTD_REVOKE_NONE,
      .dwUnionChoice = WTD_CHOICE_FILE,
      .pFile = &file,
      .dwStateAction = WTD_STATEACTION_VERIFY,
      .dwProvFlags = WTD_CACHE_ONLY_URL_RETRIEVAL | WTD_REVOCATION_CHECK_NONE};
  GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
  const HWND no_window = static_cast<HWND>(INVALID_HANDLE_VALUE);
  std::string signer;
  if (WinVerifyTrust(no_window, &action, &data) == ERROR_SUCCESS) {
    auto* state = WTHelperProvDataFromStateData(data.hWVTStateData);
    auto* chain =
        state ? WTHelperGetProvSignerFromChain(state, 0, FALSE, 0) : nullptr;
    auto* certificate =
        chain ? WTHelperGetProvCertFromChain(chain, 0) : nullptr;
    std::array<wchar_t, 256> name{};
    if (certificate && certificate->pCert &&
        CertGetNameStringW(certificate->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0,
                           nullptr, name.data(),
                           static_cast<DWORD>(name.size())) > 1) {
      signer = base::WideToUTF8(name.data());
    }
  }
  data.dwStateAction = WTD_STATEACTION_CLOSE;
  WinVerifyTrust(no_window, &action, &data);
  return signer;
}

std::string HashOf(const base::FilePath& path) {
  base::File file(path, base::File::FLAG_OPEN | base::File::FLAG_READ);
  if (!file.IsValid()) {
    return {};
  }
  crypto::hash::Hasher hasher(crypto::hash::HashKind::kSha256);
  std::vector<uint8_t> buffer(1024 * 1024);
  while (const auto read = file.ReadAtCurrentPos(buffer)) {
    if (!*read) {
      std::array<uint8_t, crypto::hash::kSha256Size> digest;
      hasher.Finish(digest);
      return base::HexEncode(digest);
    }
    hasher.Update(base::span(buffer).first(*read));
  }
  return {};
}

// What the file says about itself, where Krypton doesn't know it.
std::string NameOf(const base::FilePath& path) {
  std::string name;
  if (const auto version = FileVersionInfo::CreateFileVersionInfo(path)) {
    name = base::UTF16ToUTF8(version->product_name());
    if (name.empty()) {
      name = base::UTF16ToUTF8(version->file_description());
    }
  }
  name = base::CollapseWhitespaceASCII(name, /*trim_sequences=*/true);
  if (name.empty()) {
    name = path.BaseName().AsUTF8Unsafe();
  }
  return std::string(base::TruncateUTF8ToByteSize(name, kMaxNameBytes));
}

// A process ID can be given out again, so a parent has to be the older one.
base::Process ParentOf(const base::Process& process) {
  auto parent =
      base::Process::OpenWithAccess(base::GetParentProcessId(process.Handle()),
                                    PROCESS_QUERY_LIMITED_INFORMATION);
  return parent.IsValid() && parent.CreationTime() <= process.CreationTime()
             ? std::move(parent)
             : base::Process();
}

}  // namespace

const KnownProgram* FindKnownProgram(const base::FilePath& path) {
  const auto file = path.BaseName();
  const auto* found = std::ranges::find_if(kPrograms, [&](const auto& known) {
    return base::FilePath::CompareEqualIgnoreCase(file.value(), known.file);
  });
  return found == std::end(kPrograms) ? nullptr : found;
}

const KnownProgram* FindKnownDriver(std::string_view driver) {
  const auto* found =
      std::ranges::find(kPrograms, driver, &KnownProgram::driver);
  return found == std::end(kPrograms) ? nullptr : found;
}

base::FilePath ImageOf(const base::Process& process) {
  std::wstring image(32768, L'\0');
  DWORD size = static_cast<DWORD>(image.size());
  if (!process.IsValid() ||
      !QueryFullProcessImageNameW(process.Handle(), 0, image.data(), &size)) {
    return {};
  }
  image.resize(size);
  return base::FilePath(std::move(image));
}

ProgramIdentity IdentifyProgramFile(const base::FilePath& path) {
  ProgramIdentity identity{.signer = SignerOf(path), .path = path};
  if (const auto* known = FindKnownProgram(path)) {
    identity.name = known->name;
    identity.icon = known->icon;
  } else {
    identity.name = NameOf(path);
  }
  if (IsNamed(path, kShells) || IsNamed(path, kRunners)) {
    return identity;
  }
  const auto file = base::ToLowerASCII(path.BaseName().AsUTF8Unsafe());
  // Updates keep the signer and the name. Without a signature any change of
  // the file counts as another program.
  if (!identity.signer.empty()) {
    identity.key = base::StrCat({"signed:", identity.signer, "|", file});
  } else if (const auto hash = HashOf(path); !hash.empty()) {
    identity.key = base::StrCat({"file:", hash});
  }
  return identity;
}

std::optional<ProgramIdentity> IdentifyCaller(const base::Process& connector) {
  auto caller = ParentOf(connector);
  auto image = ImageOf(caller);
  bool through_shell = false;
  for (int shells = 0; shells < kMaxShells && IsNamed(image, kShells);
       ++shells) {
    auto next = ParentOf(caller);
    auto next_image = ImageOf(next);
    if (next_image.empty()) {
      break;
    }
    through_shell = true;
    caller = std::move(next);
    image = std::move(next_image);
  }
  if (image.empty()) {
    return std::nullopt;
  }
  auto identity = IdentifyProgramFile(image);
  if (through_shell) {
    // The program may not even know what its shell runs.
    identity.key.clear();
  }
  return identity;
}

}  // namespace krypton_agent
