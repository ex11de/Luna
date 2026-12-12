// SPDX-License-Identifier: AGPL-3.0-only
// What liblumen.so does when it was loaded by the patched game (not by the launcher app).
#pragma once

namespace lumen::game {

// Starts a background thread that waits for libminecraftpe.so to appear and then installs the
// frame hook. Returns at once; never throws; safe to call from JNI_OnLoad.
void start(const char* versionText);

}  // namespace lumen::game
