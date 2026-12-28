package org.opengothic.app;

import android.annotation.TargetApi;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.IBinder;
import android.util.Log;

/**
 * Keeps the application awake while the player is in the app of Steam to approve the login: without it the system freezes the
 * application in the background and closes its connections. It does nothing itself, the login is a thread of SteamLoginActivity.
 */
@TargetApi(26)
public final class SteamLoginService extends Service {
    private static final String CHANNEL = "steam-login";
    private static final int NOTIFICATION = 12;

    /** Only from a screen that is visible: a plain start is allowed then, and there is no time limit for the notification. */
    static void start(Context c) {
        try {
            c.startService(new Intent(c, SteamLoginService.class));
        } catch (RuntimeException e) {
            Log.w("OpenGothic/Steam", "the login goes on without its service: " + e);
        }
    }

    static void stop(Context c) {
        c.stopService(new Intent(c, SteamLoginService.class));
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        try {
            Notification n = notification();
            if (Build.VERSION.SDK_INT >= 29)
                startForeground(NOTIFICATION, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
            else
                startForeground(NOTIFICATION, n);
        } catch (RuntimeException e) {
            // the login still works, it only connects again when the player is back
            Log.w("OpenGothic/Steam", "no notification for the login: " + e);
            stopSelf();
        }
        return START_NOT_STICKY;
    }

    private Notification notification() {
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm != null && nm.getNotificationChannel(CHANNEL) == null)
            nm.createNotificationChannel(new NotificationChannel(CHANNEL, Texts.t("Login to Steam", "Logowanie do Steam"),
                    NotificationManager.IMPORTANCE_LOW));
        Notification.Builder b = new Notification.Builder(this, CHANNEL)
                .setContentTitle(Texts.t("Login to Steam", "Logowanie do Steam"))
                .setContentText(Texts.t("Waiting for you, tap to return.", "Czekam na ciebie, dotknij, aby wrócić."))
                .setSmallIcon(android.R.drawable.stat_notify_sync)
                .setOngoing(true)
                .setOnlyAlertOnce(true);
        // the same as the icon of the application: the task comes back as it was, with the screen of the login
        Intent back = getPackageManager().getLaunchIntentForPackage(getPackageName());
        if (back != null)
            b.setContentIntent(PendingIntent.getActivity(this, 0, back, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT));
        return b.build();
    }
}
