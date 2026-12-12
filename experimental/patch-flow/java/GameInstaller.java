// SPDX-License-Identifier: AGPL-3.0-only
package org.lumen.client.launcher;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInstaller;
import android.os.Build;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.List;

/**
 * Installs the patched APK parts as one session. Android shows its own confirmation screen; the
 * result arrives as a broadcast. All parts were signed with the same key, which the installer requires.
 */
public final class GameInstaller {
    public interface Listener {
        void onProgress(String text);

        void onDone(boolean ok, String text);
    }

    private static final String ACTION = "org.lumen.client.INSTALL_RESULT";

    private final Activity activity;
    private final Listener listener;
    private BroadcastReceiver receiver;
    private int sessionId = -1;

    public GameInstaller(Activity activity, Listener listener) {
        this.activity = activity;
        this.listener = listener;
    }

    /** Writes the files into an install session and commits it. Call from a worker thread. */
    public void start(List<File> apks) throws IOException {
        register();
        PackageInstaller installer = activity.getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams params = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        params.setAppPackageName(GameInfo.PACKAGE);
        sessionId = installer.createSession(params);
        try (PackageInstaller.Session session = installer.openSession(sessionId)) {
            byte[] buf = new byte[1 << 16];
            for (File apk : apks) {
                listener.onProgress("Передаю в установщик " + apk.getName() + "…");
                try (InputStream in = new FileInputStream(apk); OutputStream out = session.openWrite(apk.getName(), 0, apk.length())) {
                    for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
                    session.fsync(out);
                }
            }
            Intent intent = new Intent(ACTION).setPackage(activity.getPackageName());
            int flags = PendingIntent.FLAG_UPDATE_CURRENT;
            if (Build.VERSION.SDK_INT >= 31) flags |= PendingIntent.FLAG_MUTABLE;  // the installer fills in the result
            PendingIntent pending = PendingIntent.getBroadcast(activity, sessionId, intent, flags);
            listener.onProgress("Запускаю установку: подтвердите её в системном окне.");
            session.commit(pending.getIntentSender());
        } catch (IOException | RuntimeException e) {
            try {
                installer.abandonSession(sessionId);
            } catch (RuntimeException ignored) {
            }
            throw e;
        }
    }

    public void dispose() {
        if (receiver != null) {
            try {
                activity.unregisterReceiver(receiver);
            } catch (IllegalArgumentException ignored) {
            }
            receiver = null;
        }
    }

    private void register() {
        if (receiver != null) return;
        receiver = new BroadcastReceiver() {
            @Override
            @SuppressWarnings("deprecation")
            public void onReceive(Context context, Intent intent) {
                int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
                String message = intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
                if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                    Intent confirm = intent.getParcelableExtra(Intent.EXTRA_INTENT);
                    if (confirm != null) activity.startActivity(confirm);
                } else if (status == PackageInstaller.STATUS_SUCCESS) {
                    listener.onDone(true, "Установлено.");
                    dispose();
                } else {
                    listener.onDone(false, describe(status, message));
                    dispose();
                }
            }
        };
        IntentFilter filter = new IntentFilter(ACTION);
        if (Build.VERSION.SDK_INT >= 33) activity.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED);
        else activity.registerReceiver(receiver, filter);
    }

    static String describe(int status, String message) {
        String reason;
        switch (status) {
            case PackageInstaller.STATUS_FAILURE_ABORTED: reason = "Установка отменена."; break;
            case PackageInstaller.STATUS_FAILURE_BLOCKED: reason = "Установку заблокировала система или защита телефона."; break;
            case PackageInstaller.STATUS_FAILURE_CONFLICT: reason = "Конфликт с установленной копией (подпись другая): сначала удалите оригинальную Minecraft."; break;
            case PackageInstaller.STATUS_FAILURE_INCOMPATIBLE: reason = "Телефон не принимает эту сборку."; break;
            case PackageInstaller.STATUS_FAILURE_INVALID: reason = "Установщик счёл файлы повреждёнными."; break;
            case PackageInstaller.STATUS_FAILURE_STORAGE: reason = "Не хватает места для установки."; break;
            default: reason = "Установка не удалась."; break;
        }
        return reason + " (код " + status + (message == null ? "" : ": " + message) + ")";
    }
}
