// SPDX-License-Identifier: AGPL-3.0-only
// Host command line for the APK patcher (the phone app uses the same core code through JNI).
//   apk_tool list IN.apk
//   apk_tool patch IN.apk OUT.apk [--manifest LOADER.dex] [--add NAME=FILE]... [--key KEY.pem CERT.der PUB.der]
// Signing uses the openssl command line here; on the phone it is the Android Keystore.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "lumen/apk/patcher.hpp"

using namespace lumen::apk;

static std::vector<std::uint8_t> readFile(const std::string& path) {
  std::ifstream f(path, std::ios::binary);
  return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(f), {});
}

int main(int argc, char** argv) {
  if (argc >= 3 && std::string(argv[1]) == "list") {
    std::vector<std::string> names;
    const ZipResult r = listZip(argv[2], names);
    if (!r.ok) {
      std::fprintf(stderr, "error: %s\n", r.error.c_str());
      return 1;
    }
    for (const auto& n : names) std::puts(n.c_str());
    return 0;
  }
  if (argc >= 4 && std::string(argv[1]) == "patch") {
    PatchOptions opt;
    std::string keyPem, certDer, pubDer;
    for (int i = 4; i < argc; ++i) {
      const std::string a = argv[i];
      if (a == "--manifest" && i + 1 < argc) {
        opt.patchManifest = true;
        opt.loaderDex = readFile(argv[++i]);
      } else if (a == "--add" && i + 1 < argc) {
        const std::string spec = argv[++i];
        const std::size_t eq = spec.find('=');
        if (eq == std::string::npos) return 2;
        const bool isLib = spec.size() > 3 && spec.compare(eq - 3, 3, ".so") == 0;
        opt.files.push_back(NewEntry{spec.substr(0, eq), readFile(spec.substr(eq + 1)), isLib, isLib ? 16384u : 0u});
      } else if (a == "--key" && i + 3 < argc) {
        keyPem = argv[++i];
        certDer = argv[++i];
        pubDer = argv[++i];
      }
    }
    PatchResult r;
    if (keyPem.empty()) {
      r = patchApk(argv[2], argv[3], opt);
    } else {
      SigningKey key;
      key.certificateDer = readFile(certDer);
      key.publicKeyDer = readFile(pubDer);
      key.sign = [&](const std::vector<std::uint8_t>& data, std::vector<std::uint8_t>& sig) {
        const std::string in = std::string(argv[3]) + ".tosign", out = std::string(argv[3]) + ".sig";
        std::ofstream(in, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        const std::string cmd = "openssl dgst -sha256 -sign '" + keyPem + "' -out '" + out + "' '" + in + "'";
        const int rc = std::system(cmd.c_str());
        sig = readFile(out);
        std::remove(in.c_str());
        std::remove(out.c_str());
        return rc == 0 && !sig.empty();
      };
      r = patchAndSignApk(argv[2], argv[3], opt, key);
    }
    std::printf("%s: %s%s\n", r.ok ? "ok" : "FAILED", r.ok ? r.note.c_str() : r.error.c_str(), "");
    return r.ok ? 0 : 1;
  }
  std::fprintf(stderr, "usage: apk_tool list IN | patch IN OUT [--manifest DEX] [--add NAME=FILE] [--key PEM CERT.der PUB.der]\n");
  return 2;
}
