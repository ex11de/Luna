// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <jni.h>

namespace lumen::demo {

// Binds the natives of org.lumen.client.demo.DemoBridge (debug builds only).
// Silently does nothing when that class is not in the APK.
void registerNatives(JNIEnv* env);

}  // namespace lumen::demo
