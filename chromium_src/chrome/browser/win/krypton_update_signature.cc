// Copyright 2026 Krypton Authors
// Use of this source code is governed by the license in the LICENSE file.
#include "chrome/browser/win/krypton_update_signature.h"

// clang-format off
#include <windows.h>
#include <bcrypt.h>
// clang-format on

#include <algorithm>
#include <array>

#include "chrome/browser/win/krypton_update_trust.h"

namespace krypton {
namespace {

struct Algorithm {
  BCRYPT_ALG_HANDLE handle{};
  ~Algorithm() {
    if (handle) {
      BCryptCloseAlgorithmProvider(handle, 0);
    }
  }
};

struct Hash {
  BCRYPT_HASH_HANDLE handle{};
  ~Hash() {
    if (handle) {
      BCryptDestroyHash(handle);
    }
  }
};

struct Key {
  BCRYPT_KEY_HANDLE handle{};
  ~Key() {
    if (handle) {
      BCryptDestroyKey(handle);
    }
  }
};

// The system's functions take their input through non-const pointers.
PUCHAR Bytes(std::string_view text) {
  return reinterpret_cast<PUCHAR>(const_cast<char*>(text.data()));
}

}  // namespace

bool VerifyReleaseSignature(std::initializer_list<std::string_view> parts,
                            std::string_view signature) {
  if (signature.size() != 64) {
    return false;
  }
  Algorithm ecdsa, sha;
  Hash hash;
  Key key;
  if (BCryptOpenAlgorithmProvider(&ecdsa.handle, BCRYPT_ECDSA_P256_ALGORITHM,
                                  nullptr, 0) < 0 ||
      BCryptOpenAlgorithmProvider(&sha.handle, BCRYPT_SHA256_ALGORITHM, nullptr,
                                  0) < 0 ||
      BCryptCreateHash(sha.handle, &hash.handle, nullptr, 0, nullptr, 0, 0) <
          0) {
    return false;
  }
  for (const std::string_view part : parts) {
    if (BCryptHashData(hash.handle, Bytes(part),
                       static_cast<ULONG>(part.size()), 0) < 0) {
      return false;
    }
  }
  struct Blob {
    BCRYPT_ECCKEY_BLOB header;
    std::array<unsigned char, 64> point;
  } blob{};
  blob.header = {BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};
  std::copy(kReleasePublicKey.begin() + 1, kReleasePublicKey.end(),
            blob.point.begin());
  std::array<unsigned char, 32> digest{};
  return BCryptImportKeyPair(ecdsa.handle, nullptr, BCRYPT_ECCPUBLIC_BLOB,
                             &key.handle, reinterpret_cast<PUCHAR>(&blob),
                             sizeof(blob), 0) >= 0 &&
         BCryptFinishHash(hash.handle, digest.data(),
                          static_cast<ULONG>(digest.size()), 0) >= 0 &&
         BCryptVerifySignature(key.handle, nullptr, digest.data(),
                               static_cast<ULONG>(digest.size()),
                               Bytes(signature),
                               static_cast<ULONG>(signature.size()), 0) >= 0;
}

}  // namespace krypton
