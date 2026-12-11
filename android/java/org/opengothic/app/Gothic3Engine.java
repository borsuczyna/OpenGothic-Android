package org.opengothic.app;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.LinearGradient;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.Shader;
import android.graphics.Typeface;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;
import java.util.zip.ZipOutputStream;

/**
 * Gothic 3, played with the Android port of matixds99/Gothic-3-Android (the submodule g3/, Gothic3GameActivity). Unlike the other
 * games it is not an installation of Gothic I/II: the port reads the .pak archives of Gothic 3 (Data/_compiledMesh.pak and the
 * others) at run time, so the folder of the game is a copy of the installation of the PC (Steam, GOG) and nothing is written to it
 * but the log and the saves, which the port puts into Gothic3Android/ next to Data.
 * The port has no command line: it reads the folder from g3path.txt in the files of the application, which prepare writes.
 */
final class Gothic3Engine {
    private Gothic3Engine() {
    }

    /** The name of the folder that the launcher keeps for the game (GameRoots). */
    static final String FOLDER = "Gothic3";
    private static final String LIBRARY = "lib/arm64-v8a/libgothic3.so";
    private static final String PATH_FILE = "g3path.txt";
    /** The archive that tells the Data folder of Gothic 3 (the port checks the same file). */
    private static final String MARKER = "_compiledMesh.pak";
    /** Where the port writes its log first and, when it cannot write next to the game, for good (src/main.cpp of the port). */
    private static final File DOWNLOAD_LOG = new File("/storage/emulated/0/Download/Gothic3-log.txt");

    /** The engine of Gothic 3 is in this APK (a build without the submodule g3/ has no such library). */
    static boolean packaged(Context c) {
        try (ZipFile apk = new ZipFile(c.getApplicationInfo().sourceDir)) {
            return apk.getEntry(LIBRARY) != null;
        } catch (IOException e) {
            return false;
        }
    }

    private static boolean hasArchives(File dir) {
        String[] names = dir.list();
        if (names == null)
            return false;
        for (String n : names) {
            if (n.equalsIgnoreCase(MARKER))
                return true;
        }
        return false;
    }

    /** The folder with the archives: the given one or its Data subfolder (in any case), null when neither has them. */
    static File dataFolder(File dir) {
        if (dir == null)
            return null;
        if (hasArchives(dir))
            return dir;
        File[] children = dir.listFiles();
        if (children != null) {
            for (File f : children) {
                if (f.isDirectory() && f.getName().equalsIgnoreCase("Data") && hasArchives(f))
                    return f;
            }
        }
        return null;
    }

    static boolean isInstallation(File dir) {
        return dataFolder(dir) != null;
    }

    /**
     * Tells the port where the game is: g3path.txt with the Data folder, in the files of the application (the port reads it from
     * the same place, AndroidApi::externalDataPath). Returns null when the game can start, otherwise what the player has to do.
     */
    static String prepare(File external, File root) {
        File data = dataFolder(root);
        if (data == null) {
            return Texts.t("This folder has no files of Gothic 3 (Data/" + MARKER + "). Choose the folder of Gothic 3 copied from the PC.",
                    "W tym folderze nie ma plików Gothic 3 (Data/" + MARKER + "). Wskaż folder Gothic 3 skopiowany z komputera.");
        }
        try (OutputStream out = new FileOutputStream(new File(external, PATH_FILE))) {
            out.write((data.getAbsolutePath() + "\n").getBytes(StandardCharsets.UTF_8));
            return null;
        } catch (IOException e) {
            return Texts.t("Could not write " + PATH_FILE + ": ", "Nie można zapisać " + PATH_FILE + ": ") + e.getMessage();
        }
    }

    /** The log of the port that was written last: next to the game when it could be, otherwise the one in Download. */
    static File logFile(File root) {
        File data = dataFolder(root);
        if (data != null && data.getParentFile() != null) {
            File f = new File(new File(data.getParentFile(), "Gothic3Android"), "Gothic3-log.txt");
            if (f.isFile())
                return f;
        }
        return DOWNLOAD_LOG;
    }

    static boolean hasLog(File root) {
        return logFile(root).isFile();
    }

    /**
     * Hands the log of the port to another application: a small ZIP (the report with the phone and the version, the log) in the
     * folder that LogProvider serves, the same way as the logs of OpenGothic.
     */
    static void shareLog(Activity a, File root) {
        File log = logFile(root);
        File dir = LogProvider.folder(a);
        if (!dir.isDirectory() && !dir.mkdirs())
            return;
        String stamp = new SimpleDateFormat("yyyyMMdd-HHmmss", Locale.ROOT).format(new Date());
        File zip = new File(dir, "gothic3-logs-" + stamp + ".zip");
        File[] old = dir.listFiles();
        if (old != null)
            for (File f : old)
                if (!f.equals(zip))
                    f.delete();
        byte[] buf = new byte[64 * 1024];
        try (ZipOutputStream out = new ZipOutputStream(new FileOutputStream(zip))) {
            out.putNextEntry(new ZipEntry("report.txt"));
            String report = "OpenGothic " + Logs.version(a) + " (Gothic 3), Android " + android.os.Build.VERSION.RELEASE
                    + " (API " + android.os.Build.VERSION.SDK_INT + "), " + android.os.Build.MANUFACTURER + " " + android.os.Build.MODEL
                    + "\nlog: " + log.getAbsolutePath() + "\n";
            out.write(report.getBytes(StandardCharsets.UTF_8));
            out.closeEntry();
            if (log.isFile()) {
                out.putNextEntry(new ZipEntry("Gothic3-log.txt"));
                try (FileInputStream in = new FileInputStream(log)) {
                    for (int n; (n = in.read(buf)) > 0; )
                        out.write(buf, 0, n);
                }
                out.closeEntry();
            }
        } catch (IOException e) {
            zip.delete();
            return;
        }
        Intent send = new Intent(Intent.ACTION_SEND);
        send.setType("application/zip");
        send.putExtra(Intent.EXTRA_STREAM, LogProvider.uriOf(zip));
        send.addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        send.putExtra(Intent.EXTRA_SUBJECT, "Gothic 3 log");
        a.startActivity(Intent.createChooser(send, Texts.t("Share the log", "Udostępnij log")));
    }

    /**
     * The picture of the card. The art of the game is not in the APK (it is not ours to ship), so it is drawn: a dark card with a
     * warm glow and the numeral, as the launcher of the port itself shows it without a cover.
     */
    static Bitmap cover() {
        final int w = 480;
        final int h = 720;
        Bitmap bitmap = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        Canvas canvas = new Canvas(bitmap);
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        paint.setShader(new LinearGradient(0, 0, w, h, new int[] {0xff5e4930, 0xff2c2119, 0xff0d0a08}, null, Shader.TileMode.CLAMP));
        canvas.drawRect(0, 0, w, h, paint);
        paint.setShader(new RadialGradient(w * 0.5f, h * 0.38f, w * 0.9f, 0x66d4a64a, 0x00d4a64a, Shader.TileMode.CLAMP));
        canvas.drawRect(0, 0, w, h, paint);
        paint.setShader(null);
        paint.setColor(Color.argb(70, 241, 230, 207));
        paint.setTypeface(Typeface.create("serif", Typeface.BOLD));
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(w * 0.62f);
        canvas.drawText("III", w * 0.5f, h * 0.46f, paint);
        return bitmap;
    }
}
