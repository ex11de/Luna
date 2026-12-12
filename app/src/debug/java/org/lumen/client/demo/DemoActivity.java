// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.demo;

import android.app.Activity;
import android.opengl.GLSurfaceView;
import android.os.Bundle;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowManager;

import org.lumen.client.Platform;

import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.opengles.GL10;

/**
 * Debug-only screen that runs the Lumen menu on a plain GLSurfaceView, so the UI
 * (light theme, animations, portrait and landscape) can be tried without the game.
 * Rotate the phone to see both layouts. The Back key leaves the demo.
 */
public class DemoActivity extends Activity {
    private GLSurfaceView view;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        Platform.setActivity(this);  // text dialogs (API key, chat messages) need an activity
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);

        view = new GLSurfaceView(this);
        view.setEGLContextClientVersion(3);
        view.setEGLConfigChooser(8, 8, 8, 8, 0, 0);
        view.setRenderer(new Renderer());
        view.setRenderMode(GLSurfaceView.RENDERMODE_CONTINUOUSLY);
        view.setOnTouchListener((v, event) -> onTouch(event));
        setContentView(view);
        hideSystemBars();
    }

    @SuppressWarnings("deprecation")
    private void hideSystemBars() {
        view.setSystemUiVisibility(View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                | View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }

    @Override
    public void onWindowFocusChanged(boolean hasFocus) {
        super.onWindowFocusChanged(hasFocus);
        if (hasFocus) hideSystemBars();
    }

    @Override
    protected void onResume() {
        super.onResume();
        view.onResume();
    }

    @Override
    protected void onPause() {
        view.queueEvent(DemoBridge::flush);  // save before the GL context goes away
        view.onPause();
        super.onPause();
    }

    /** Only the first finger drives the menu (it acts as the mouse). */
    private boolean onTouch(MotionEvent event) {
        final int action;
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN: action = 0; break;
            case MotionEvent.ACTION_MOVE: action = 1; break;
            case MotionEvent.ACTION_UP: action = 2; break;
            case MotionEvent.ACTION_CANCEL: action = 3; break;
            default: return true;
        }
        final float x = event.getX(0);
        final float y = event.getY(0);
        view.queueEvent(() -> DemoBridge.touch(action, x, y));
        return true;
    }

    @Override
    public boolean onKeyDown(int keyCode, KeyEvent event) {
        forwardKey(keyCode, true, event);
        if (isVolumeKey(keyCode)) return true;  // the demo has no sound: volume keys can serve as a zoom key
        return super.onKeyDown(keyCode, event);
    }

    @Override
    public boolean onKeyUp(int keyCode, KeyEvent event) {
        forwardKey(keyCode, false, event);
        if (isVolumeKey(keyCode)) return true;
        return super.onKeyUp(keyCode, event);
    }

    private static boolean isVolumeKey(int keyCode) {
        return keyCode == KeyEvent.KEYCODE_VOLUME_UP || keyCode == KeyEvent.KEYCODE_VOLUME_DOWN;
    }

    private void forwardKey(final int keyCode, final boolean down, KeyEvent event) {
        if (down && event.getRepeatCount() > 0) return;  // no auto-repeat
        view.queueEvent(() -> DemoBridge.key(keyCode, down));
    }

    private final class Renderer implements GLSurfaceView.Renderer {
        private long last;

        @Override
        public void onSurfaceCreated(GL10 gl, EGLConfig config) {
            DemoBridge.init(getFilesDir().getAbsolutePath());
            last = System.nanoTime();
        }

        @Override
        public void onSurfaceChanged(GL10 gl, int width, int height) {
            DemoBridge.resize(width, height, getResources().getDisplayMetrics().density);
        }

        @Override
        public void onDrawFrame(GL10 gl) {
            final long now = System.nanoTime();
            final float dt = Math.min((now - last) / 1e9f, 0.1f);
            last = now;
            DemoBridge.frame(dt);
        }
    }
}
