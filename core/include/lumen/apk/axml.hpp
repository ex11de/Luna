// SPDX-License-Identifier: AGPL-3.0-only
// Binary AndroidManifest.xml (AXML): read it as text and change one string attribute of <application>.
//
// The patcher needs exactly one edit in the manifest: point android:appComponentFactory at our
// class. The attribute already exists (AndroidX adds it), so the edit does not change the XML
// structure: the new value is appended to the string pool and the attribute is pointed at it.
// Everything else in the file is copied byte for byte. Input comes from an APK we did not
// write, so every read is bounds-checked and anything unexpected is refused with a reason.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::apk {

constexpr std::uint32_t kAttrName = 0x01010003;                // android:name
constexpr std::uint32_t kAttrAppComponentFactory = 0x0101057a;  // android:appComponentFactory (API 28+)

struct AxmlEdit {
  bool ok = false;
  std::string error;               // why not, when !ok
  std::vector<std::uint8_t> data;  // the new file, when ok
};

// The manifest as readable text (one element per line, attributes as name="value").
// Empty string if the data is not a valid AXML file we understand.
std::string axmlToText(const std::vector<std::uint8_t>& axml);

// Value of a string attribute of <application> found by its android resource id.
std::optional<std::string> readApplicationString(const std::vector<std::uint8_t>& axml, std::uint32_t attrResId);

// Sets that attribute to `value`. Refused if <application> or the attribute is missing, the
// attribute is not a plain string, or the file has a layout we do not handle (styled strings).
AxmlEdit setApplicationString(const std::vector<std::uint8_t>& axml, std::uint32_t attrResId, std::string_view value);

}  // namespace lumen::apk
