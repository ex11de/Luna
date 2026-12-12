// SPDX-License-Identifier: AGPL-3.0-only
// APK Signature Scheme v2: signs a finished ZIP so Android accepts it as an installable APK.
//
// All parts of one app (base APK and every split) must carry the SAME signing certificate,
// otherwise the installer refuses the set. The RSA signature itself is made by the caller
// (on the phone: the Android Keystore through Java; in tests: OpenSSL), so this code needs no
// crypto library: it only hashes (SHA-256) and lays the signing block out as the spec says.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace lumen::apk {

struct SigningKey {
  std::vector<std::uint8_t> certificateDer;  // X.509 certificate, DER
  std::vector<std::uint8_t> publicKeyDer;    // X.509 SubjectPublicKeyInfo, DER (Java: publicKey.getEncoded())
  // RSASSA-PKCS1-v1_5 with SHA-256 over `data` (Java: Signature "SHA256withRSA"). False on failure.
  std::function<bool(const std::vector<std::uint8_t>& data, std::vector<std::uint8_t>& signature)> sign;
};

struct SignResult {
  bool ok = false;
  std::string error;
};

// inPath: a ZIP (an existing APK signing block, if any, is replaced). outPath: the signed APK.
SignResult signApkV2(const std::string& inPath, const std::string& outPath, const SigningKey& key);

}  // namespace lumen::apk
