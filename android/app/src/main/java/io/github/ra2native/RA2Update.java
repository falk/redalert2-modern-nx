// SPDX-License-Identifier: GPL-3.0-or-later
// What the launcher's updates need from Android (platform/android/update_android.cpp): HTTPS, the signature check of
// UPDATE.txt, and the system's package installer. The installer always asks the player (the first time also whether
// RA2 may install apps), and only accepts an update signed with the installed app's key.
package io.github.ra2native;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.PackageInstaller;
import android.os.Build;
import android.util.Log;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.security.KeyFactory;
import java.security.Signature;
import java.security.spec.X509EncodedKeySpec;
import java.util.Arrays;

final class RA2Update {
    private static final String TAG = "RA2Native";
    private static final String ACTION = "io.github.ra2native.UPDATE_STATUS";
    private static boolean registered;
    private static volatile String answer;      // null: none yet
    private static boolean allowed;             // the player had let RA2 install apps before this try

    private RA2Update() {}

    // The body's stream, or the reason (a String). An HTTPS address's redirects stay HTTPS (HttpURLConnection never
    // follows one to another protocol).
    static Object open(String url) {
        try {
            if (!url.startsWith("https://")) return "not an HTTPS address";
            HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
            c.setConnectTimeout(20000);
            c.setReadTimeout(20000);
            c.setUseCaches(false);
            c.setRequestProperty("User-Agent", "RA2-updater");
            int code = c.getResponseCode();
            if (code != 200) {
                c.disconnect();
                return "the server answered " + code;
            }
            return c.getInputStream();
        } catch (Exception e) {
            return e instanceof IOException ? "no connection" : e.toString();
        }
    }

    // The next piece: empty at the end, null when the connection broke.
    static byte[] read(InputStream in) {
        try {
            byte[] buf = new byte[1 << 16];
            int n = in.read(buf);
            return n < 0 ? new byte[0] : n == buf.length ? buf : Arrays.copyOf(buf, n);
        } catch (IOException e) {
            return null;
        }
    }

    static void close(InputStream in) {
        try {
            in.close();
        } catch (IOException e) {
            Log.i(TAG, "update: " + e);
        }
    }

    static boolean verify(byte[] key, byte[] signature, byte[] data) {
        try {
            Signature s = Signature.getInstance("SHA256withECDSA");
            s.initVerify(KeyFactory.getInstance("EC").generatePublic(new X509EncodedKeySpec(key)));
            s.update(data);
            return s.verify(signature);
        } catch (Exception e) {
            Log.e(TAG, "update: signature: " + e);
            return false;
        }
    }

    // "" or why the installer could not be given the package; its answer comes through answer().
    static String install(Activity activity, String path) {
        answer = null;
        register(activity);
        allowed = activity.getPackageManager().canRequestPackageInstalls();
        PackageInstaller installer = activity.getPackageManager().getPackageInstaller();
        PackageInstaller.Session session = null;
        try {
            PackageInstaller.SessionParams params =
                new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
            params.setAppPackageName(activity.getPackageName());
            File apk = new File(path);
            params.setSize(apk.length());
            session = installer.openSession(installer.createSession(params));
            try (InputStream in = new FileInputStream(apk); OutputStream out = session.openWrite("RA2", 0, apk.length())) {
                byte[] buf = new byte[1 << 16];
                for (int n; (n = in.read(buf)) > 0;) out.write(buf, 0, n);
                session.fsync(out);
            }
            Intent status = new Intent(ACTION).setPackage(activity.getPackageName());
            int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0);
            session.commit(PendingIntent.getBroadcast(activity, 0, status, flags).getIntentSender());
            return "";
        } catch (Exception e) {
            Log.e(TAG, "update: installer: " + e);
            if (session != null) session.abandon();
            return "Android's installer could not be started";
        } finally {
            if (session != null) session.close();
        }
    }

    // The installer's answer, once: "" none yet, else why nothing was installed (an update that is installed ends the app).
    static String answer() {
        String a = answer;
        if (a == null) return "";
        answer = null;
        return a;
    }

    private static void register(final Activity activity) {
        if (registered) return;
        registered = true;
        BroadcastReceiver receiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context context, Intent intent) {
                int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
                String message = intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
                Log.i(TAG, "update: installer status " + status + " " + message);
                if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
                    Intent ask = intent.getParcelableExtra(Intent.EXTRA_INTENT);
                    try {
                        activity.startActivity(ask);
                    } catch (Exception e) {
                        Log.e(TAG, "update: installer's question: " + e);
                        answer = "The update did not work: Android's installer could not be shown.";
                    }
                } else if (status == PackageInstaller.STATUS_FAILURE_ABORTED) {
                    // Android ends the try in which the player first allows installs from RA2.
                    boolean now = activity.getPackageManager().canRequestPackageInstalls();
                    answer = now && !allowed ? "RA2 may install updates now: press Update Now again."
                                             : "The update was not installed.";
                } else if (status == PackageInstaller.STATUS_FAILURE_STORAGE) {
                    answer = "The update did not work: the device is too full.";
                } else if (status != PackageInstaller.STATUS_SUCCESS) {
                    answer = "The update did not work: Android refused it (" + status + ").";
                }
            }
        };
        IntentFilter filter = new IntentFilter(ACTION);
        Context app = activity.getApplicationContext();
        if (Build.VERSION.SDK_INT >= 33) app.registerReceiver(receiver, filter, Context.RECEIVER_NOT_EXPORTED);
        else app.registerReceiver(receiver, filter);
    }
}
