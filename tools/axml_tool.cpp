// SPDX-License-Identifier: AGPL-3.0-only
// Command line for core/apk/axml: dump a binary manifest as text, or set the factory class.
//   axml_tool dump AndroidManifest.xml
//   axml_tool set-factory in.xml out.xml org.lumen.loader.LumenFactory
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "lumen/apk/axml.hpp"

static std::vector<std::uint8_t> readAll(const char* path) {
  std::ifstream f(path, std::ios::binary);
  return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(f), {});
}

int main(int argc, char** argv) {
  if (argc >= 3 && std::string(argv[1]) == "dump") {
    const std::string t = lumen::apk::axmlToText(readAll(argv[2]));
    if (t.empty()) {
      std::fprintf(stderr, "not a manifest we understand\n");
      return 1;
    }
    std::fputs(t.c_str(), stdout);
    return 0;
  }
  if (argc >= 5 && std::string(argv[1]) == "set-factory") {
    const auto in = readAll(argv[2]);
    const auto before = lumen::apk::readApplicationString(in, lumen::apk::kAttrAppComponentFactory);
    std::printf("appComponentFactory before: %s\n", before ? before->c_str() : "(none)");
    const auto edit = lumen::apk::setApplicationString(in, lumen::apk::kAttrAppComponentFactory, argv[4]);
    if (!edit.ok) {
      std::fprintf(stderr, "refused: %s\n", edit.error.c_str());
      return 1;
    }
    std::ofstream(argv[3], std::ios::binary).write(reinterpret_cast<const char*>(edit.data.data()), static_cast<std::streamsize>(edit.data.size()));
    const auto after = lumen::apk::readApplicationString(edit.data, lumen::apk::kAttrAppComponentFactory);
    std::printf("appComponentFactory after:  %s (%zu -> %zu bytes)\n", after ? after->c_str() : "(none)", in.size(), edit.data.size());
    return 0;
  }
  std::fprintf(stderr, "usage: axml_tool dump FILE | set-factory IN OUT CLASS\n");
  return 2;
}
