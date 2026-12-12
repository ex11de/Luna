// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.demo;

/** Natives of the debug-only UI demo. Bound with RegisterNatives in JNI_OnLoad. All calls run on the GL thread. */
final class DemoBridge {
    static {
        System.loadLibrary("lumen");
    }

    private DemoBridge() {}

    static native boolean init(String dataDir);

    static native void resize(int width, int height, float density);

    static native void frame(float dt);

    /** action: 0 down, 1 move, 2 up, 3 cancel. */
    static native void touch(int action, float x, float y);

    static native void key(int keyCode, boolean down);

    static native void flush();

    static native void shutdown();
}
