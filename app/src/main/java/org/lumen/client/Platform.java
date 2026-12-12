// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client;

import android.app.Activity;
import android.app.AlertDialog;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.text.InputFilter;
import android.text.InputType;
import android.util.Log;
import android.widget.EditText;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicBoolean;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/**
 * Android services for the native code: HTTPS requests (assistant), AES-GCM
 * encryption with a key that stays in the Android Keystore (API key storage) and
 * text dialogs (a GL surface has no text field).
 *
 * The native methods are bound with RegisterNatives in JNI_OnLoad, and the
 * library is loaded by {@link Native} (or the demo bridge), so this class must
 * not call System.loadLibrary itself.
 *
 * Secrets: nothing in this class logs request headers, bodies or keys. Only
 * exception class names are logged.
 */
public final class Platform {
    private static final String TAG = "LumenPlatform";
    private static final String KEY_ALIAS = "lumen_secret_key_v1";
    private static final int MAX_RESPONSE_BYTES = 2 * 1024 * 1024;

    private static volatile Activity activity;
    private static final ExecutorService HTTP = Executors.newFixedThreadPool(2);

    private Platform() {}

    /** The activity used to show dialogs. Call it from onCreate / onResume of the host activity. */
    public static void setActivity(Activity a) {
        activity = a;
    }

    // ---------------------------------------------------------------- HTTP ----

    /** POST over HTTPS on a worker thread; the result goes to nativeOnHttpResult. Redirects are not followed. */
    public static void post(final int id, final String url, final String[] headers, final byte[] body, final int timeoutMs) {
        HTTP.execute(new Runnable() {
            @Override
            public void run() {
                int status = 0;
                byte[] response = new byte[0];
                String error = "";
                HttpURLConnection c = null;
                try {
                    if (url == null || !url.startsWith("https://")) throw new IOException("only https:// addresses are allowed");
                    c = (HttpURLConnection) new URL(url).openConnection();
                    c.setRequestMethod("POST");
                    c.setConnectTimeout(timeoutMs);
                    c.setReadTimeout(timeoutMs);
                    c.setDoOutput(true);
                    c.setInstanceFollowRedirects(false);
                    for (int i = 0; i + 1 < headers.length; i += 2) c.setRequestProperty(headers[i], headers[i + 1]);
                    c.setFixedLengthStreamingMode(body.length);
                    try (OutputStream out = c.getOutputStream()) {
                        out.write(body);
                    }
                    status = c.getResponseCode();
                    InputStream in = status >= 400 ? c.getErrorStream() : c.getInputStream();
                    if (in != null) response = readLimited(in);
                } catch (Exception e) {
                    error = describe(e);
                } finally {
                    if (c != null) c.disconnect();
                }
                nativeOnHttpResult(id, status, response, error);
            }
        });
    }

    private static byte[] readLimited(InputStream in) throws IOException {
        try (InputStream stream = in) {
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            byte[] buffer = new byte[8192];
            int n;
            while ((n = stream.read(buffer)) > 0) {
                if (out.size() + n > MAX_RESPONSE_BYTES) throw new IOException("the answer is too large");
                out.write(buffer, 0, n);
            }
            return out.toByteArray();
        }
    }

    private static String describe(Exception e) {
        String m = e.getMessage();
        String text = e.getClass().getSimpleName() + (m == null ? "" : ": " + m);
        return text.length() > 200 ? text.substring(0, 200) : text;
    }

    // -------------------------------------------------------------- crypto ----

    private static SecretKey secretKey() throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        if (store.containsAlias(KEY_ALIAS)) return (SecretKey) store.getKey(KEY_ALIAS, null);
        KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        generator.init(new KeyGenParameterSpec.Builder(KEY_ALIAS, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                .setKeySize(256)
                .build());
        return generator.generateKey();
    }

    /** AES-256-GCM. Output: [iv length][iv][ciphertext + tag]. Returns null on failure. */
    public static byte[] encrypt(byte[] plain) {
        try {
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.ENCRYPT_MODE, secretKey());
            byte[] iv = cipher.getIV();
            byte[] sealed = cipher.doFinal(plain);
            byte[] out = new byte[1 + iv.length + sealed.length];
            out[0] = (byte) iv.length;
            System.arraycopy(iv, 0, out, 1, iv.length);
            System.arraycopy(sealed, 0, out, 1 + iv.length, sealed.length);
            return out;
        } catch (Exception e) {
            Log.w(TAG, "encrypt failed: " + e.getClass().getSimpleName());
            return null;
        }
    }

    /** Reverses {@link #encrypt}. Returns null if the data was modified or the key is gone. */
    public static byte[] decrypt(byte[] data) {
        try {
            if (data == null || data.length < 2) return null;
            int ivLength = data[0] & 0xFF;
            if (ivLength < 8 || ivLength > 32 || data.length <= 1 + ivLength) return null;
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.DECRYPT_MODE, secretKey(), new GCMParameterSpec(128, data, 1, ivLength));
            return cipher.doFinal(data, 1 + ivLength, data.length - 1 - ivLength);
        } catch (Exception e) {
            Log.w(TAG, "decrypt failed: " + e.getClass().getSimpleName());
            return null;
        }
    }

    // -------------------------------------------------------------- dialogs ----

    /** Shows a text dialog; the result goes to nativeOnTextResult (null = cancelled). */
    public static void requestText(final int id, final String title, final byte[] initial, final boolean secret,
                                   final boolean multiline, final int maxLength) {
        final Activity a = activity;
        if (a == null) {
            nativeOnTextResult(id, null);
            return;
        }
        final AtomicBoolean answered = new AtomicBoolean(false);
        a.runOnUiThread(new Runnable() {
            @Override
            public void run() {
                try {
                    final EditText input = new EditText(a);
                    int type = InputType.TYPE_CLASS_TEXT;
                    if (secret) type |= InputType.TYPE_TEXT_VARIATION_PASSWORD;
                    else if (multiline) type |= InputType.TYPE_TEXT_FLAG_MULTI_LINE;
                    input.setInputType(type);
                    input.setFilters(new InputFilter[] {new InputFilter.LengthFilter(Math.max(1, maxLength))});
                    String start = initial == null ? "" : new String(initial, StandardCharsets.UTF_8);
                    input.setText(start);
                    input.setSelection(input.getText().length());

                    AlertDialog dialog = new AlertDialog.Builder(a)
                            .setTitle(title)
                            .setView(input)
                            .setPositiveButton(android.R.string.ok, (d, which) -> {
                                if (answered.compareAndSet(false, true))
                                    nativeOnTextResult(id, input.getText().toString().getBytes(StandardCharsets.UTF_8));
                            })
                            .setNegativeButton(android.R.string.cancel, (d, which) -> {
                                if (answered.compareAndSet(false, true)) nativeOnTextResult(id, null);
                            })
                            .setOnCancelListener(d -> {
                                if (answered.compareAndSet(false, true)) nativeOnTextResult(id, null);
                            })
                            .create();
                    dialog.show();
                } catch (Throwable t) {
                    Log.w(TAG, "dialog failed: " + t.getClass().getSimpleName());
                    if (answered.compareAndSet(false, true)) nativeOnTextResult(id, null);
                }
            }
        });
    }

    private static native void nativeOnHttpResult(int id, int status, byte[] body, String error);

    private static native void nativeOnTextResult(int id, byte[] text);
}
