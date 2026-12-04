package org.opengothic.app;

import android.annotation.TargetApi;
import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.Context;
import android.content.Intent;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipOutputStream;

/**
 * The logs of the game: the engine writes log.txt and crash.log to the files of the application, where only the application
 * can read them. The launcher shows the end of them and hands them to another application (a message, a mail).
 */
final class Logs {
    private Logs() {
    }

    /** The last part of a file, from the start of a line. Empty when there is no file. */
    static String tail(File file, int maxBytes) {
        if (!file.isFile())
            return "";
        try (RandomAccessFile in = new RandomAccessFile(file, "r")) {
            long size = in.length();
            long from = Math.max(0, size - maxBytes);
            in.seek(from);
            byte[] data = new byte[(int) (size - from)];
            in.readFully(data);
            String text = new String(data, StandardCharsets.UTF_8);
            if (from > 0) {
                int line = text.indexOf('\n');
                if (line >= 0)
                    text = text.substring(line + 1);
            }
            return text;
        } catch (IOException e) {
            return "";
        }
    }

    /** The log of the last run of the game and the crash, if there was one. */
    static String report(Context c, int maxBytes) {
        File dir = WorkDir.current(c);
        StringBuilder b = new StringBuilder();
        b.append("OpenGothic ").append(version(c)).append(", Android ").append(android.os.Build.VERSION.RELEASE)
                .append(" (API ").append(android.os.Build.VERSION.SDK_INT).append("), ")
                .append(android.os.Build.MANUFACTURER).append(' ').append(android.os.Build.MODEL).append('\n');
        File external = c.getExternalFilesDir(null);
        if (external != null) {
            String chosen = tail(new File(external, "game.txt"), 200).trim().replace('\n', ' ');
            if (!chosen.isEmpty())
                b.append("game: ").append(chosen).append('\n');
        }
        // the safe GPU mode of the game: the shader that the driver was compiling when it killed the game
        for (String name : new String[] {"safegpu.lock", "safegpu.mode"}) {
            String text = tail(new File(dir, name), 1000).trim();
            if (!text.isEmpty())
                b.append("\n---- ").append(name).append('\n').append(text).append('\n');
        }
        // the last lines first: that is where the pipeline of the crash is named
        String log = tail(new File(dir, "log.txt"), maxBytes);
        String[] lines = log.split("\n");
        StringBuilder last = new StringBuilder();
        for (int i = Math.max(0, lines.length - 12); i < lines.length; ++i)
            last.append(lines[i]).append('\n');
        b.append("\n---- the last lines of log.txt\n").append(last);
        String crash = tail(new File(dir, "crash.log"), maxBytes / 3);
        if (!crash.isEmpty())
            b.append("\n---- crash.log\n").append(crash).append('\n');
        // why the game ended when it did not crash: what the system did to its activity, and what it says about the end of the process
        String life = tail(new File(dir, "lifecycle.txt"), 4000);
        if (!life.isEmpty())
            b.append("\n---- lifecycle.txt (the activity of the game, seconds since its start)\n").append(life).append('\n');
        String exits = exitReasons(c);
        if (!exits.isEmpty())
            b.append("\n---- the system about the end of the process (newest first)\n").append(exits);
        b.append("\n---- log.txt\n").append(log);
        // the run before (the engine keeps it when it starts again): the error is there when the player has started the game
        // once more before sending the report
        String previous = tail(new File(dir, "log-previous.txt"), maxBytes / 3);
        if (!previous.isEmpty())
            b.append("\n---- log-previous.txt (the run before)\n").append(previous);
        return b.toString();
    }

    @TargetApi(30)
    private static String exitReasons(Context c) {
        if (android.os.Build.VERSION.SDK_INT < 30)
            return "";
        try {
            ActivityManager am = (ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE);
            if (am == null)
                return "";
            List<ApplicationExitInfo> list = am.getHistoricalProcessExitReasons(c.getPackageName(), 0, 5);
            SimpleDateFormat format = new SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.ROOT);
            StringBuilder b = new StringBuilder();
            for (ApplicationExitInfo i : list) {
                b.append(format.format(new Date(i.getTimestamp()))).append(' ').append(i.getProcessName()).append(": ")
                        .append(reasonName(i.getReason())).append(" (").append(i.getReason()).append("), status ").append(i.getStatus())
                        .append(", importance ").append(i.getImportance()).append(", rss ").append(i.getRss() / 1024).append(" MB");
                String description = i.getDescription();
                if (description != null && !description.isEmpty())
                    b.append(", ").append(description);
                b.append('\n');
            }
            return b.toString();
        } catch (RuntimeException e) {
            return "";
        }
    }

    private static String reasonName(int reason) {
        switch (reason) {
            case 1:  return "EXIT_SELF";
            case 2:  return "SIGNALED";
            case 3:  return "LOW_MEMORY";
            case 4:  return "CRASH";
            case 5:  return "CRASH_NATIVE";
            case 6:  return "ANR";
            case 7:  return "INITIALIZATION_FAILURE";
            case 8:  return "PERMISSION_CHANGE";
            case 9:  return "EXCESSIVE_RESOURCE_USAGE";
            case 10: return "USER_REQUESTED";
            case 11: return "USER_STOPPED";
            case 12: return "DEPENDENCY_DIED";
            case 13: return "OTHER";
            case 14: return "FREEZER";
            case 15: return "PACKAGE_STATE_CHANGE";
            case 16: return "PACKAGE_UPDATED";
            default: return "UNKNOWN";
        }
    }

    static String version(Context c) {
        try {
            String v = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
            return v != null ? v : "";
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            return "";
        }
    }

    /** The files of the logs that go into the ZIP of a report, as the engine writes them to the files of the application. */
    private static final String[] LOG_FILES = {"log.txt", "log-previous.txt", "crash.log", "lifecycle.txt", "ikarus-gaps.json",
                                               "safegpu.lock", "safegpu.mode"};

    /**
     * The ZIP of the logs in the cache of the application (LogProvider gives it out): the report, the whole log.txt (the text of
     * a message holds only its end, a log of a mod like The Chronicles of Myrtana has megabytes), the log of the run before,
     * crash.log and the other files of LOG_FILES. Null when it cannot be written.
     */
    static File zip(Context c) {
        File dir = LogProvider.folder(c);
        if (!dir.isDirectory() && !dir.mkdirs())
            return null;
        String stamp = new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date());
        File zip = new File(dir, "opengothic-logs-" + stamp + ".zip");
        // the ZIPs of the reports before go away: only the newest one is kept
        File[] old = dir.listFiles();
        if (old != null)
            for (File f : old)
                if (!f.equals(zip))
                    f.delete();
        byte[] buf = new byte[64 * 1024];
        try (ZipOutputStream out = new ZipOutputStream(new FileOutputStream(zip))) {
            out.putNextEntry(new ZipEntry("report.txt"));
            out.write(report(c, 400000).getBytes(StandardCharsets.UTF_8));
            out.closeEntry();
            for (String name : LOG_FILES) {
                File f = new File(WorkDir.current(c), name);
                if (!f.isFile())
                    continue;
                out.putNextEntry(new ZipEntry(name));
                try (FileInputStream in = new FileInputStream(f)) {
                    for (int n; (n = in.read(buf)) > 0; )
                        out.write(buf, 0, n);
                }
                out.closeEntry();
            }
        } catch (IOException e) {
            zip.delete();
            return null;
        }
        return zip;
    }

    /**
     * Hands the report to another application: a ZIP of all the logs (zip above) as the attachment and the beginning of the
     * report as the text (a messenger that takes no files still gets the end of the log). A copy of the report stays where a
     * file manager or adb can reach it.
     */
    static void share(Activity a) {
        String text = report(a, 60000);
        File external = a.getExternalFilesDir(null);
        if (external != null) {
            try (FileOutputStream out = new FileOutputStream(new File(external, "last-log.txt"))) {
                out.write(report(a, 400000).getBytes(StandardCharsets.UTF_8));
            } catch (IOException ignored) {
                // the copy is only a convenience
            }
        }
        Intent send = new Intent(Intent.ACTION_SEND);
        File zip = zip(a);
        if (zip != null) {
            send.setType("application/zip");
            send.putExtra(Intent.EXTRA_STREAM, LogProvider.uriOf(zip));
            send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        } else {
            send.setType("text/plain");
        }
        send.putExtra(Intent.EXTRA_SUBJECT, "OpenGothic log");
        send.putExtra(Intent.EXTRA_TEXT, text);
        a.startActivity(Intent.createChooser(send, Texts.t("Share the log", "Udostępnij log")));
    }

    /** Is there a log of a crash that is newer than the given time. */
    static boolean crashedSince(Context c, long time) {
        File crash = new File(WorkDir.current(c), "crash.log");
        return crash.isFile() && crash.lastModified() >= time;
    }

    static boolean hasLog(Context c) {
        return new File(WorkDir.current(c), "log.txt").isFile();
    }
}
