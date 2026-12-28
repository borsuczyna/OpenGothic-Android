package org.opengothic.app;

import android.app.ActivityManager;
import android.content.Context;
import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Process;
import android.system.ErrnoException;
import android.system.Os;
import android.util.Log;

import org.json.JSONObject;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Enumeration;
import java.util.List;
import java.util.Locale;
import java.util.zip.ZipEntry;
import java.util.zip.ZipFile;

/**
 * Custom GPU drivers: a Vulkan driver of the player (of Mesa: Turnip for Adreno, PanVK for Mali) instead of the one of the phone.
 * <p>
 * The engine (Tempest, gapi/vulkanapi.cpp) loads it with libadrenotools when the environment names it (TEMPEST_VK_*), so only the
 * application uses it and nothing of the phone changes. libadrenotools works on arm64 and Android 9 or newer; what it does here (the
 * loader of Android gets another library) is not tied to Adreno, the driver has to know the kernel driver of the phone: Turnip that of
 * Qualcomm (/dev/kgsl-3d0), the builds of PanVK "on kbase" that of Arm (/dev/mali0). A driver is a package of the emulators (Eden,
 * Winlator...): a .zip with meta.json and the library.
 * <p>
 * Files: files/gpu/drivers/NAME/ (meta.json and the library), files/gpu/selected (the NAME in use), files/gpu/off (the engines that
 * keep the driver of the phone, one key of {@link #ENGINES} a line), files/gpu/hooks/ (the hooks of
 * libadrenotools copied out of the APK), files/gpu/status.txt (which driver the engine got, written by it), files/gpu/trial (an
 * engine has started with a custom driver and has not yet run long enough: when it stays after the end of the process, the driver
 * crashed the game and the launcher goes back to the driver of the phone).
 */
final class GpuDriver {
    private GpuDriver() {
    }

    private static final String TAG = "OpenGothic";
    private static final String[] HOOKS = {"libmain_hook.so", "libhook_impl.so"};
    /** How long an engine runs with a custom driver before the driver counts as working. */
    static final long TRIAL_MS = 20000;

    static final class Driver {
        final String id;
        final String name;
        final String version;
        final String description;
        final String library;

        Driver(String id, String name, String version, String description, String library) {
            this.id = id;
            this.name = name;
            this.version = version;
            this.description = description;
            this.library = library;
        }

        String title() {
            return version.isEmpty() || name.contains(version) ? name : name + " (" + version + ")";
        }
    }

    // ---- where

    private static File root(Context c) {
        return new File(c.getFilesDir(), "gpu");
    }

    private static File drivers(Context c) {
        return new File(root(c), "drivers");
    }

    private static File selectedFile(Context c) {
        return new File(root(c), "selected");
    }

    private static File offFile(Context c) {
        return new File(root(c), "off");
    }

    private static File trialFile(Context c) {
        return new File(root(c), "trial");
    }

    static File statusFile(Context c) {
        return new File(root(c), "status.txt");
    }

    // ---- can it work here

    /** Adreno or Mali, arm64 and Android 9 or newer: what libadrenotools and the drivers need. */
    static boolean supported() {
        boolean arm64 = false;
        for (String abi : Build.SUPPORTED_ABIS)
            arm64 |= "arm64-v8a".equals(abi);
        return arm64 && Build.VERSION.SDK_INT >= 28 && (adreno() || mali());
    }

    /** The kernel driver of Qualcomm: the drivers are those of Turnip. */
    static boolean adreno() {
        return new File("/dev/kgsl-3d0").exists();
    }

    /** The kernel driver of Arm (kbase), in the phones with Exynos, MediaTek, Tensor, Kirin: the drivers are those of PanVK. */
    static boolean mali() {
        return new File("/dev/mali0").exists();
    }

    // ---- the drivers

    static List<Driver> list(Context c) {
        List<Driver> out = new ArrayList<>();
        File[] dirs = drivers(c).listFiles();
        if (dirs == null)
            return out;
        java.util.Arrays.sort(dirs);
        for (File d : dirs) {
            Driver drv = read(d);
            if (drv != null)
                out.add(drv);
        }
        return out;
    }

    private static Driver read(File dir) {
        try {
            JSONObject meta = new JSONObject(text(new File(dir, "meta.json")));
            String lib = meta.optString("libraryName");
            if (lib.isEmpty() || !new File(dir, lib).isFile())
                return null;
            return new Driver(dir.getName(), meta.optString("name", dir.getName()), meta.optString("driverVersion"),
                    meta.optString("description"), lib);
        } catch (IOException | org.json.JSONException e) {
            return null;
        }
    }

    /** The driver in use, null for the driver of the phone. */
    static Driver selected(Context c) {
        try {
            String id = text(selectedFile(c)).trim();
            if (id.isEmpty())
                return null;
            return read(new File(drivers(c), id));
        } catch (IOException e) {
            return null;
        }
    }

    static void select(Context c, Driver d) {
        File f = selectedFile(c);
        if (d == null) {
            f.delete();
            return;
        }
        root(c).mkdirs();
        try {
            write(f, d.id);
        } catch (IOException e) {
            Log.e(TAG, "GpuDriver: " + e);
        }
    }

    /** The engines, as EngineActivity.engineKey names them: OpenGothic, New Balance, Gothic 3. */
    static final String[] ENGINES = {"og", "nb", "g3"};

    /** Does the engine take the custom driver: the player may keep the phone's one for a game (one driver is not as good everywhere). */
    static boolean usedBy(Context c, String engine) {
        try {
            for (String line : text(offFile(c)).split("\n"))
                if (line.trim().equals(engine))
                    return false;
        } catch (IOException ignored) {
            // none is off
        }
        return true;
    }

    static void setUsedBy(Context c, String engine, boolean on) {
        StringBuilder off = new StringBuilder();
        for (String e : ENGINES) {
            boolean used = e.equals(engine) ? on : usedBy(c, e);
            if (!used)
                off.append(e).append('\n');
        }
        try {
            if (off.length() == 0)
                offFile(c).delete();
            else
                write(offFile(c), off.toString());
        } catch (IOException e) {
            Log.e(TAG, "GpuDriver: " + e);
        }
    }

    static void remove(Context c, Driver d) {
        Driver sel = selected(c);
        if (sel != null && sel.id.equals(d.id))
            select(c, null);
        deleteTree(new File(drivers(c), d.id));
    }

    /**
     * Installs the package of a driver (.zip with meta.json and the library, as the emulators have them). Only meta.json and the
     * library it names are taken, by their names alone. Throws with the reason told to the player.
     */
    static Driver install(Context c, Uri uri) throws IOException {
        File tmp = new File(c.getCacheDir(), "gpu-driver.zip");
        try (InputStream in = c.getContentResolver().openInputStream(uri); OutputStream out = new FileOutputStream(tmp)) {
            if (in == null)
                throw new IOException(Texts.t("The file cannot be read.", "Nie da się odczytać pliku."));
            copy(in, out);
        }
        try (ZipFile zip = new ZipFile(tmp)) {
            ZipEntry metaEntry = null;
            List<ZipEntry> libs = new ArrayList<>();
            for (Enumeration<? extends ZipEntry> e = zip.entries(); e.hasMoreElements(); ) {
                ZipEntry z = e.nextElement();
                if (z.isDirectory())
                    continue;
                String base = baseName(z.getName());
                if (base.equalsIgnoreCase("meta.json"))
                    metaEntry = z;
                else if (base.toLowerCase(Locale.ROOT).endsWith(".so"))
                    libs.add(z);
            }

            JSONObject meta;
            if (metaEntry != null) {
                try (InputStream in = zip.getInputStream(metaEntry)) {
                    meta = new JSONObject(new String(readAll(in), StandardCharsets.UTF_8));
                } catch (org.json.JSONException ex) {
                    throw new IOException(Texts.t("meta.json of the package is broken.", "Plik meta.json w paczce jest uszkodzony."));
                }
            } else {
                // a bare library: its name is the name of the driver
                if (libs.size() != 1)
                    throw new IOException(Texts.t("This is not a package of a driver: no meta.json and not one .so file.",
                            "To nie jest paczka sterownika: brak meta.json i nie jeden plik .so."));
                meta = new JSONObject();
                try {
                    String lib = baseName(libs.get(0).getName());
                    meta.put("name", lib.replaceAll("\\.so$", ""));
                    meta.put("libraryName", lib);
                } catch (org.json.JSONException ex) {
                    throw new IOException(ex.getMessage());
                }
            }

            String lib = meta.optString("libraryName");
            ZipEntry libEntry = null;
            for (ZipEntry z : libs)
                if (baseName(z.getName()).equals(lib))
                    libEntry = z;
            if (lib.isEmpty() || libEntry == null)
                throw new IOException(Texts.t("The package has no library " + lib + " that its meta.json names.",
                        "W paczce nie ma biblioteki " + lib + ", którą wskazuje meta.json."));
            int minApi = meta.optInt("minApi", 0);
            if (minApi > Build.VERSION.SDK_INT)
                throw new IOException(Texts.t("The driver needs Android API " + minApi + ", the phone has " + Build.VERSION.SDK_INT + ".",
                        "Sterownik wymaga Androida API " + minApi + ", telefon ma " + Build.VERSION.SDK_INT + "."));

            String name = meta.optString("name", lib);
            String id = folderName(name + (meta.optString("driverVersion").isEmpty() ? "" : "-" + meta.optString("driverVersion")));
            File dir = new File(drivers(c), id);
            for (int n = 2; dir.exists(); ++n)
                dir = new File(drivers(c), id + "-" + n);
            File part = new File(drivers(c), dir.getName() + ".part");
            deleteTree(part);
            if (!part.mkdirs())
                throw new IOException(Texts.t("The folder of the driver cannot be made.", "Nie da się utworzyć folderu sterownika."));
            try {
                try (InputStream in = zip.getInputStream(libEntry); OutputStream out = new FileOutputStream(new File(part, lib))) {
                    copy(in, out);
                }
                if (!isArm64Elf(new File(part, lib)))
                    throw new IOException(Texts.t("The library of the package is not one for a 64-bit ARM phone.",
                            "Biblioteka z paczki nie jest dla 64-bitowego telefonu ARM."));
                write(new File(part, "meta.json"), meta.toString());
                if (!part.renameTo(dir))
                    throw new IOException(Texts.t("The driver cannot be saved.", "Nie da się zapisać sterownika."));
            } finally {
                deleteTree(part);
            }
            Driver d = read(dir);
            if (d == null)
                throw new IOException(Texts.t("The driver cannot be read back.", "Nie da się odczytać zapisanego sterownika."));
            return d;
        } finally {
            tmp.delete();
        }
    }

    // ---- the start of an engine (its process, before the engine reads the environment)

    /**
     * Tells the engine (Tempest) the driver in use through the environment; with none, one the player keeps away from this engine
     * ({@link #usedBy}), or where it cannot work, clears it. A custom
     * driver leaves files/gpu/trial until {@link #confirm} or the end of the game: when the driver crashes the game, it stays.
     */
    static void prepareEngine(Context c, String engine) {
        String[] names = {"TEMPEST_VK_DRIVER_DIR", "TEMPEST_VK_DRIVER_NAME", "TEMPEST_VK_HOOK_DIR"};
        try {
            Os.setenv("TEMPEST_VK_DRIVER_STATUS", statusFile(c).getAbsolutePath(), true);
            statusFile(c).delete();
            Driver d = supported() && usedBy(c, engine) ? selected(c) : null;
            File hooks = d != null ? hooks(c) : null;
            if (d == null || hooks == null) {
                for (String n : names)
                    Os.unsetenv(n);
                return;
            }
            Os.setenv("TEMPEST_VK_DRIVER_DIR", new File(drivers(c), d.id).getAbsolutePath() + "/", true);
            Os.setenv("TEMPEST_VK_DRIVER_NAME", d.library, true);
            Os.setenv("TEMPEST_VK_HOOK_DIR", hooks.getAbsolutePath(), true);
            write(trialFile(c), Process.myPid() + "\n" + d.id + "\n");
            Log.i(TAG, "GpuDriver: " + d.title() + " (" + d.library + ") for " + engine);
        } catch (ErrnoException | IOException e) {
            Log.e(TAG, "GpuDriver: " + e);
        }
    }

    /** The engine has run long enough with the driver, or the game has ended by itself: the driver did not crash it. */
    static void confirm(Context c) {
        trialFile(c).delete();
    }

    /**
     * In the launcher: did the last game with a custom driver end without {@link #confirm} (a crash)? Then the driver of the phone is
     * taken again and the custom one is returned, to be told to the player. Null when nothing happened or the game still runs.
     */
    static Driver crashed(Context c) {
        File f = trialFile(c);
        if (!f.isFile())
            return null;
        try {
            String[] lines = text(f).split("\n");
            int pid = Integer.parseInt(lines[0].trim());
            if (running(c, pid))
                return null;
            Driver d = lines.length > 1 ? read(new File(drivers(c), lines[1].trim())) : null;
            f.delete();
            Driver sel = selected(c);
            if (d != null && sel != null && sel.id.equals(d.id))
                select(c, null);
            return d;
        } catch (IOException | NumberFormatException e) {
            f.delete();
            return null;
        }
    }

    private static boolean running(Context c, int pid) {
        ActivityManager am = (ActivityManager) c.getSystemService(Context.ACTIVITY_SERVICE);
        List<ActivityManager.RunningAppProcessInfo> list = am != null ? am.getRunningAppProcesses() : null;
        if (list == null)
            return false;
        for (ActivityManager.RunningAppProcessInfo p : list)
            if (p.pid == pid)
                return true;
        return false;
    }

    /** What the engine said at its last start: {kind, driver}, kind "custom", "system" or "fallback"; null before any start. */
    static String[] lastStatus(Context c) {
        try {
            String[] lines = text(statusFile(c)).split("\n");
            return new String[] {lines[0].trim(), lines.length > 1 ? lines[1].trim() : ""};
        } catch (IOException e) {
            return null;
        }
    }

    /**
     * The hooks of libadrenotools are loaded from a folder: the APK keeps its libraries packed (extractNativeLibs false), so they are
     * copied out of it once for every installation of the application. Null when they are not in the APK.
     */
    private static File hooks(Context c) {
        ApplicationInfo ai = c.getApplicationInfo();
        boolean extracted = true;
        for (String h : HOOKS)
            extracted &= new File(ai.nativeLibraryDir, h).isFile();
        if (extracted)
            return new File(ai.nativeLibraryDir);

        File dir = new File(root(c), "hooks");
        File stamp = new File(dir, "stamp");
        String want;
        try {
            want = String.valueOf(c.getPackageManager().getPackageInfo(c.getPackageName(), 0).lastUpdateTime);
        } catch (PackageManager.NameNotFoundException e) {
            want = "";
        }
        try {
            if (want.equals(text(stamp).trim()))
                return dir;
        } catch (IOException ignored) {
            // not yet copied
        }
        deleteTree(dir);
        dir.mkdirs();
        try (ZipFile apk = new ZipFile(ai.sourceDir)) {
            for (String h : HOOKS) {
                ZipEntry z = apk.getEntry("lib/arm64-v8a/" + h);
                if (z == null) {
                    Log.e(TAG, "GpuDriver: " + h + " is not in the APK");
                    return null;
                }
                try (InputStream in = apk.getInputStream(z); OutputStream out = new FileOutputStream(new File(dir, h))) {
                    copy(in, out);
                }
            }
            write(stamp, want);
            return dir;
        } catch (IOException e) {
            Log.e(TAG, "GpuDriver: hooks: " + e);
            return null;
        }
    }

    // ---- files

    private static String baseName(String path) {
        String p = path.replace('\\', '/');
        return p.substring(p.lastIndexOf('/') + 1);
    }

    private static String folderName(String name) {
        String s = name.replaceAll("[^A-Za-z0-9._-]+", "_").replaceAll("^[._]+", "");
        if (s.length() > 60)
            s = s.substring(0, 60);
        return s.isEmpty() ? "driver" : s;
    }

    /** ELF, 64-bit, little endian, AArch64 (183). */
    private static boolean isArm64Elf(File f) {
        byte[] h = new byte[20];
        try (InputStream in = new FileInputStream(f)) {
            if (in.read(h) != h.length)
                return false;
        } catch (IOException e) {
            return false;
        }
        return h[0] == 0x7f && h[1] == 'E' && h[2] == 'L' && h[3] == 'F' && h[4] == 2 && h[5] == 1
                && (h[18] & 0xff) == 183 && h[19] == 0;
    }

    private static void copy(InputStream in, OutputStream out) throws IOException {
        byte[] buf = new byte[64 * 1024];
        int n;
        while ((n = in.read(buf)) > 0)
            out.write(buf, 0, n);
    }

    private static byte[] readAll(InputStream in) throws IOException {
        java.io.ByteArrayOutputStream out = new java.io.ByteArrayOutputStream();
        copy(in, out);
        return out.toByteArray();
    }

    private static String text(File f) throws IOException {
        try (InputStream in = new FileInputStream(f)) {
            return new String(readAll(in), StandardCharsets.UTF_8);
        }
    }

    private static void write(File f, String s) throws IOException {
        File parent = f.getParentFile();
        if (parent != null)
            parent.mkdirs();
        try (OutputStream out = new FileOutputStream(f)) {
            out.write(s.getBytes(StandardCharsets.UTF_8));
        }
    }

    private static void deleteTree(File f) {
        File[] children = f.listFiles();
        if (children != null)
            for (File ch : children)
                deleteTree(ch);
        f.delete();
    }
}
