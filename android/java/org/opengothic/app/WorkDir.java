package org.opengothic.app;

import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Environment;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

/**
 * The folder that the engine works in: the saves, Gothic.ini (the settings), log.txt and crash.log. It is Documents/OpenGothic,
 * which the player finds in any file manager, when the application may write there (the access to all the files, which the
 * folders of the phone need too); otherwise the files of the application, which are seen only with root.
 * The launcher writes it as the third line of game.txt and the engine goes there (InstallDetect::androidWorkPath).
 * The engine of New Balance works in the folder of the game: its saves and logs are there.
 */
final class WorkDir {
    private WorkDir() {
    }

    private static final Object LOCK = new Object();
    /** In the files of the application: they have been copied to Documents/OpenGothic once */
    private static final String MOVED = "moved-to-documents.txt";

    static boolean canUsePublic(Context c) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R)
            return Environment.isExternalStorageManager();
        return c.checkSelfPermission(android.Manifest.permission.WRITE_EXTERNAL_STORAGE) == PackageManager.PERMISSION_GRANTED;
    }

    static File publicDir() {
        return new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOCUMENTS), "OpenGothic");
    }

    /**
     * The folder for the next start of the engine. The first time it is Documents/OpenGothic, the files of the engine are copied
     * there from the files of the application (they stay there too, as a copy). Waits for a copy that is going on.
     */
    static File choose(Context c) {
        synchronized (LOCK) {
            File internal = c.getFilesDir();
            if (!canUsePublic(c))
                return internal;
            File pub = publicDir();
            if (!pub.isDirectory() && !pub.mkdirs())
                return internal;
            if (!pub.canWrite())
                return internal;
            File moved = new File(internal, MOVED);
            if (!moved.isFile()) {
                try {
                    copyFiles(internal, pub);
                    try (OutputStream out = new FileOutputStream(moved)) {
                        out.write(("the files of the engine were copied to " + pub.getAbsolutePath() + "\n").getBytes(StandardCharsets.UTF_8));
                    }
                } catch (IOException e) {
                    LifecycleLog.note("the copy to " + pub + " failed: " + e);
                    return internal;
                }
            }
            return pub;
        }
    }

    /** Starts the copy in the background (the launcher, at its start), so that the first game does not wait for it. */
    static void prepare(final Context c) {
        if (!canUsePublic(c) || new File(c.getFilesDir(), MOVED).isFile())
            return;
        new Thread(() -> choose(c.getApplicationContext()), "workdir-copy").start();
    }

    /** Where the engine worked last: the third line of game.txt, the files of the application without it. */
    static File current(Context c) {
        File external = c.getExternalFilesDir(null);
        if (external != null) {
            String[] lines = Logs.tail(new File(external, "game.txt"), 8192).split("\n");
            if (lines.length >= 3) {
                String path = lines[2].trim();
                File dir = new File(path);
                if (path.startsWith("/") && dir.isDirectory())
                    return dir;
            }
        }
        return c.getFilesDir();
    }

    /** The files (not the folders) of the folder that the other one does not have yet. */
    private static void copyFiles(File from, File to) throws IOException {
        File[] files = from.listFiles();
        if (files == null)
            return;
        byte[] buf = new byte[256 * 1024];
        for (File f : files) {
            if (!f.isFile() || f.getName().equals(MOVED))
                continue;
            File out = new File(to, f.getName());
            if (out.exists())
                continue;
            File tmp = new File(to, f.getName() + ".copy");
            try (InputStream in = new FileInputStream(f); OutputStream os = new FileOutputStream(tmp)) {
                int n;
                while ((n = in.read(buf)) > 0)
                    os.write(buf, 0, n);
            }
            if (!tmp.renameTo(out))
                throw new IOException("rename " + tmp);
            out.setLastModified(f.lastModified());
        }
    }
}
