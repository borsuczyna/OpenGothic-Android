package org.opengothic.app;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.drawable.Icon;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;
import android.util.Log;

import java.io.File;
import java.io.IOException;
import java.util.List;

/**
 * Unpacks the installer of New Balance (NewBalanceMod.exe + *.bin, see {@link NbInstaller}) into a new
 * folder next to the exe. A foreground service: the unpacking of about 10 GB goes on when the screen is gone.
 * {@link #state} is what the launcher shows.
 */
public final class NbInstallService extends Service {
    static final String ACTION_STOP = "org.opengothic.app.NB_INSTALL_STOP";
    static final String EXTRA_EXE = "exe";
    static final String EXTRA_FONT = "font";
    /** The folder the files go to, next to the exe. */
    static final String OUT_FOLDER = "NewBalance_mod";

    private static final String CHANNEL = "nb-install";
    private static final int NOTIFICATION = 11;

    static final class State {
        final File exe;
        final File out;
        volatile long done;
        volatile long total;
        volatile String file = "";
        volatile boolean finished;
        volatile boolean cancelled;
        volatile String error;
        volatile boolean reported;   // the player was told how it ended

        State(File exe, File out) {
            this.exe = exe;
            this.out = out;
        }

        boolean running() {
            return !finished && error == null && !cancelled;
        }

        int percent() {
            return total > 0 ? (int) Math.min(100, done * 100 / total) : 0;
        }
    }

    static volatile State state;

    static State running() {
        State s = state;
        return s != null && s.running() ? s : null;
    }

    static File outputFolder(File exe) {
        return new File(exe.getAbsoluteFile().getParentFile(), OUT_FOLDER);
    }

    static Intent intent(Context context, File exe, String font) {
        return new Intent(context, NbInstallService.class)
                .putExtra(EXTRA_EXE, exe.getAbsolutePath())
                .putExtra(EXTRA_FONT, font);
    }

    private PowerManager.WakeLock wake;

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        if (intent != null && ACTION_STOP.equals(intent.getAction())) {
            State s = state;
            if (s != null)
                s.cancelled = true;
            return START_NOT_STICKY;
        }
        if (intent == null || intent.getStringExtra(EXTRA_EXE) == null || running() != null)
            return START_NOT_STICKY;

        final File exe = new File(intent.getStringExtra(EXTRA_EXE));
        String font = intent.getStringExtra(EXTRA_FONT);
        final String chosenFont = font != null ? font : NbInstaller.FONT_ORIGINAL;
        final State s = new State(exe, outputFolder(exe));
        state = s;
        startForeground(NbInstaller.t("Unpacking New Balance", "Wypakowywanie New Balance"), "...", 0);

        PowerManager pm = (PowerManager) getSystemService(Context.POWER_SERVICE);
        if (pm != null) {
            wake = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "opengothic:nb-install");
            wake.acquire(6L * 60 * 60 * 1000);
        }
        new Thread(() -> run(s, chosenFont), "nb-install").start();
        return START_NOT_STICKY;
    }

    private void run(final State s, String font) {
        final long[] lastNotify = {0};
        try {
            NbInstaller inst = NbInstaller.open(s.exe);
            String bad = inst.checkSlices();
            if (bad != null)
                throw new IOException(bad);
            List<NbInstaller.Entry> files = inst.select(font);
            s.total = inst.size(files);
            long need = s.total - alreadyThere(inst, files, s.out);
            File parent = s.out.getParentFile();
            if (parent != null && parent.getUsableSpace() < need + (200L << 20))
                throw new IOException(NbInstaller.t("Not enough free space: ", "Za mało wolnego miejsca: ")
                        + NbInstaller.human(need) + NbInstaller.t(" needed.", " potrzeba."));
            if (!s.out.isDirectory() && !s.out.mkdirs())
                throw new IOException(NbInstaller.t("Cannot create the folder ", "Nie można utworzyć folderu ") + s.out);
            inst.extract(files, s.out, new NbInstaller.Progress() {
                @Override
                public void update(long done, long total, String file) {
                    s.done = done;
                    s.total = total;
                    s.file = file;
                    long now = System.currentTimeMillis();
                    if (now - lastNotify[0] > 1000) {
                        lastNotify[0] = now;
                        notifyProgress(s);
                    }
                }

                @Override
                public boolean cancelled() {
                    return s.cancelled;
                }
            });
            s.finished = true;
        } catch (NbInstaller.Cancelled c) {
            s.cancelled = true;
        } catch (IOException e) {
            Log.e("OpenGothic/NB", "unpacking of " + s.exe + " failed", e);
            s.error = e.getMessage() != null ? e.getMessage() : e.toString();
        } catch (OutOfMemoryError | RuntimeException e) {
            Log.e("OpenGothic/NB", "unpacking of " + s.exe + " failed", e);
            s.error = "Failed: " + e;
        } finally {
            if (wake != null && wake.isHeld())
                wake.release();
            finish(s);
        }
    }

    private static long alreadyThere(NbInstaller inst, List<NbInstaller.Entry> files, File out) {
        long n = 0;
        for (NbInstaller.Entry e : files) {
            File f = new File(out, e.path());
            long size = inst.locations.get(e.location).size;
            if (f.isFile() && f.length() == size)
                n += size;
        }
        return n;
    }

    private void notifyProgress(State s) {
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm != null)
            nm.notify(NOTIFICATION, notification(NbInstaller.t("Unpacking New Balance", "Wypakowywanie New Balance"),
                    s.percent() + "%  ·  " + NbInstaller.human(s.done) + " / " + NbInstaller.human(s.total), s.percent()));
    }

    private void finish(State s) {
        stopForeground(false);
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm != null) {
            String text;
            if (s.error != null)
                text = s.error;
            else if (s.cancelled)
                text = NbInstaller.t("Stopped", "Zatrzymano");
            else
                text = NbInstaller.t("Done: ", "Gotowe: ") + s.out.getAbsolutePath();
            nm.notify(NOTIFICATION, builder().setContentTitle("New Balance")
                    .setContentText(text)
                    .setStyle(new Notification.BigTextStyle().bigText(text))
                    .setSmallIcon(android.R.drawable.stat_sys_download_done)
                    .setAutoCancel(true)
                    .setOngoing(false)
                    .build());
        }
        stopSelf();
    }

    private void startForeground(String title, String text, int percent) {
        Notification n = notification(title, text, percent);
        if (Build.VERSION.SDK_INT >= 29)
            startForeground(NOTIFICATION, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
        else
            startForeground(NOTIFICATION, n);
    }

    @SuppressWarnings("deprecation")
    private Notification.Builder builder() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O)
            return new Notification.Builder(this);
        NotificationManager nm = (NotificationManager) getSystemService(Context.NOTIFICATION_SERVICE);
        if (nm != null && nm.getNotificationChannel(CHANNEL) == null)
            nm.createNotificationChannel(new NotificationChannel(CHANNEL, "New Balance", NotificationManager.IMPORTANCE_LOW));
        return new Notification.Builder(this, CHANNEL);
    }

    private Notification notification(String title, String text, int percent) {
        Intent stop = new Intent(this, NbInstallService.class).setAction(ACTION_STOP);
        PendingIntent stopIntent = PendingIntent.getService(this, 0, stop, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        Notification.Builder b = builder()
                .setContentTitle(title)
                .setContentText(text)
                .setSmallIcon(android.R.drawable.stat_sys_download)
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .addAction(new Notification.Action.Builder(Icon.createWithResource(this, android.R.drawable.ic_menu_close_clear_cancel),
                        NbInstaller.t("Stop", "Zatrzymaj"), stopIntent).build());
        if (percent > 0)
            b.setProgress(100, Math.min(100, percent), false);
        else
            b.setProgress(0, 0, true);
        return b.build();
    }

    @Override
    public void onDestroy() {
        State s = state;
        if (s != null && s.running())
            s.cancelled = true;
        super.onDestroy();
    }
}
