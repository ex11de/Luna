// SPDX-License-Identifier: AGPL-3.0-only
#include "lumen/apk/patcher.hpp"

#include <algorithm>
#include <cstdio>

#include "lumen/apk/axml.hpp"

namespace lumen::apk {

std::string nextDexName(const std::vector<std::string>& names) {
  int highest = 0;
  for (const std::string& n : names) {
    if (n.rfind("classes", 0) != 0 || n.size() < 11 || n.compare(n.size() - 4, 4, ".dex") != 0) continue;
    const std::string digits = n.substr(7, n.size() - 11);
    if (digits.empty()) {
      highest = std::max(highest, 1);
      continue;
    }
    if (digits.size() > 3 || digits.find_first_not_of("0123456789") != std::string::npos || digits[0] == '0') continue;
    highest = std::max(highest, std::stoi(digits));
  }
  // the first dex is plain "classes.dex", the rest are classes2.dex, classes3.dex, ... ("classes1.dex" is not loaded)
  return highest + 1 == 1 ? std::string("classes.dex") : "classes" + std::to_string(highest + 1) + ".dex";
}

PatchResult patchApk(const std::string& inPath, const std::string& outPath, const PatchOptions& options) {
  PatchResult r;
  RepackPlan plan;
  std::vector<std::string> names;
  const ZipResult listed = listZip(inPath, names);
  if (!listed.ok) {
    r.error = listed.error;
    return r;
  }

  if (options.patchManifest) {
    std::vector<std::uint8_t> manifest;
    const ZipResult read = readZipEntry(inPath, "AndroidManifest.xml", manifest);
    if (!read.ok) {
      r.error = "cannot read AndroidManifest.xml: " + read.error;
      return r;
    }
    const auto current = readApplicationString(manifest, kAttrAppComponentFactory);
    if (!current) {
      r.error = "the manifest has no android:appComponentFactory attribute; this game build needs a different launch point";
      return r;
    }
    if (*current == options.factoryClass) {
      r.note += "manifest already points at the Lumen loader; ";
    } else {
      const AxmlEdit edit = setApplicationString(manifest, kAttrAppComponentFactory, options.factoryClass);
      if (!edit.ok) {
        r.error = "cannot change the manifest: " + edit.error;
        return r;
      }
      plan.put.push_back(NewEntry{"AndroidManifest.xml", edit.data, false, 0});
      if (options.loaderDex.empty()) {
        r.error = "no loader dex supplied";
        return r;
      }
      plan.put.push_back(NewEntry{nextDexName(names), options.loaderDex, true, 4});
      r.note += "factory " + *current + " -> " + options.factoryClass + ", added " + nextDexName(names) + "; ";
    }
  }
  for (const NewEntry& f : options.files) {
    plan.put.push_back(f);
    r.note += "added " + f.name + "; ";
  }

  const ZipResult packed = repackZip(inPath, outPath, plan);
  if (!packed.ok) {
    r.error = packed.error;
    return r;
  }
  r.ok = true;
  return r;
}

PatchResult patchAndSignApk(const std::string& inPath, const std::string& outPath, const PatchOptions& options, const SigningKey& key) {
  const std::string temp = outPath + ".unsigned";
  PatchResult r = patchApk(inPath, temp, options);
  if (!r.ok) return r;
  const SignResult signedOk = signApkV2(temp, outPath, key);
  std::remove(temp.c_str());
  if (!signedOk.ok) {
    r.ok = false;
    r.error = "signing failed: " + signedOk.error;
    return r;
  }
  r.note += "signed (v2)";
  return r;
}

}  // namespace lumen::apk
