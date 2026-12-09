package org.opengothic.app;

import java.io.BufferedInputStream;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.EOFException;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;

/**
 * Unpacks the installer of the mod New Balance (NewBalanceMod.exe with NewBalanceMod-1.bin ... -4.bin)
 * on the phone, without running the exe. The same logic as tools/nb_unpack.py, see docs/NB_INSTALLER.md.
 *
 * The installer is Inno Setup 6.1 (unicode) with the data in external slices: the exe holds the list of files with
 * their places in the .bin files and their SHA1, every file is a chunk of its own, stored or LZMA1 (exe/dll also
 * with the x86 call filter). Only the files OpenGothic needs are taken: the VDF archives, the videos, the presets
 * and the translation; the DX11 renderer, VC++ redistributables, Union and the modding tools are left out.
 */
final class NbInstaller {
    interface Progress {
        void update(long done, long total, String file);

        boolean cancelled();
    }

    static final class Cancelled extends IOException {
        Cancelled() {
            super("cancelled");
        }
    }

    /** The texts: Polish when the phone speaks Polish. Own copy, so these classes need nothing else of the launcher. */
    static String t(String en, String pl) {
        return "pl".equals(Locale.getDefault().getLanguage()) ? pl : en;
    }

    /** "1.2 GB" / "345 MB". */
    static String human(long bytes) {
        if (bytes >= 1024L * 1024 * 1024)
            return String.format(Locale.US, "%.1f GB", bytes / (1024.0 * 1024 * 1024));
        return String.format(Locale.US, "%d MB", bytes / (1024 * 1024));
    }

    static final String FONT_CYRILLIC = "font\\1";
    static final String FONT_LATIN = "font\\2";
    static final String FONT_ORIGINAL = "font\\3";

    private static final byte[] OFFSET_TABLE_ID = {'r', 'D', 'l', 'P', 't', 'S', (byte) 0xcd, (byte) 0xe6, (byte) 0xd7, 0x7b, 0x0b, 0x2a};
    private static final byte[] SETUP_DATA_ID = "Inno Setup Setup Data (6.1.0) (u)".getBytes(StandardCharsets.US_ASCII);
    private static final byte[] SLICE_ID = {'i', 'd', 's', 'k', 'a', '3', '2', 0x1a};
    private static final byte[] CHUNK_ID = {'z', 'l', 'b', 0x1a};
    private static final int LOCATION_SIZE = 74;
    private static final int FLAG_CALLOPT = 0x10;
    private static final int FLAG_ENCRYPTED = 0x40;
    private static final int FLAG_COMPRESSED = 0x80;

    static final class Location {
        int firstSlice;
        int lastSlice;
        long start;
        long subOffset;
        long size;
        long compressedSize;
        byte[] sha1;
        int flags;
    }

    static final class Entry {
        String dest;         // {app}\Data\AB_Worlds.vdf
        String components;
        int location;

        String path() {
            String p = dest.startsWith("{app}\\") ? dest.substring(6) : dest;
            return p.replace('\\', '/');
        }
    }

    final File exe;
    final String appName;
    final List<Location> locations = new ArrayList<>();
    final List<Entry> entries = new ArrayList<>();
    final int sliceCount;
    final File[] slices;

    private NbInstaller(File exe) throws IOException {
        this.exe = exe;
        byte[] data = readAll(exe);
        int t = indexOf(data, OFFSET_TABLE_ID, 0);
        if (t < 0)
            throw new IOException(t("This is not an installer of Inno Setup.", "To nie jest instalator Inno Setup."));
        int offset0 = le32(data, t + 12 + 4 * 5);
        int offset1 = le32(data, t + 12 + 4 * 6);
        if (offset0 <= 0 || offset0 + 64 > data.length || !startsWith(data, offset0, SETUP_DATA_ID))
            throw new IOException(t("Unsupported version of the installer.", "Nieobsługiwana wersja instalatora."));
        if (offset1 != 0)
            throw new IOException(t("This installer has no separate .bin files.", "Ten instalator nie ma osobnych plików .bin."));
        int[] pos = {offset0 + 64};
        byte[] header = readBlock(data, pos);
        byte[] locs = readBlock(data, pos);
        if (locs.length % LOCATION_SIZE != 0)
            throw new IOException("unexpected size of the file locations");
        int maxSlice = 0;
        for (int i = 0; i < locs.length; i += LOCATION_SIZE) {
            Location l = new Location();
            l.firstSlice = le32(locs, i);
            l.lastSlice = le32(locs, i + 4);
            l.start = le32(locs, i + 8) & 0xffffffffL;
            l.subOffset = le64(locs, i + 12);
            l.size = le64(locs, i + 20);
            l.compressedSize = le64(locs, i + 28);
            l.sha1 = Arrays.copyOfRange(locs, i + 36, i + 56);
            l.flags = (locs[i + 72] & 0xff) | ((locs[i + 73] & 0xff) << 8);
            locations.add(l);
            maxSlice = Math.max(maxSlice, l.lastSlice);
        }
        appName = readString(header, 0);
        findEntries(header);
        sliceCount = maxSlice + 1;
        slices = new File[sliceCount];
        findSlices();
    }

    static NbInstaller open(File exe) throws IOException {
        try {
            return new NbInstaller(exe);
        } catch (RuntimeException e) {
            throw new IOException(t("The installer could not be read: ", "Nie udało się odczytać instalatora: ") + e, e);
        }
    }

    // ---- headers -------------------------------------------------------------------

    /** An Inno "block": CRC32, stored size, compressed flag, then chunks of 4096 bytes each after its own CRC32. */
    private static byte[] readBlock(byte[] data, int[] pos) throws IOException {
        int p = pos[0];
        int size = le32(data, p + 4);
        boolean compressed = data[p + 8] != 0;
        p += 9;
        ByteArrayOutputStream raw = new ByteArrayOutputStream(size);
        int left = size;
        while (left > 0) {
            int n = Math.min(4096, left - 4);
            raw.write(data, p + 4, n);
            p += 4 + n;
            left -= 4 + n;
        }
        pos[0] = p;
        if (!compressed)
            return raw.toByteArray();
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        new Lzma1Decoder(new ByteArrayInputStream(raw.toByteArray()), false).decode(out, -1);
        return out.toByteArray();
    }

    private static String readString(byte[] h, int p) {
        int n = le32(h, p);
        if (n < 0 || n > 8192 || (n & 1) != 0 || p + 4 + n > h.length)
            throw new IllegalArgumentException();
        return new String(h, p + 4, n, StandardCharsets.UTF_16LE);
    }

    /** One TSetupFileEntry of 6.1: ten strings, then 43 bytes of which the index of the location is at 20. */
    private int parseEntry(byte[] h, int p, Entry e) {
        String[] s = new String[10];
        for (int i = 0; i < 10; ++i) {
            s[i] = readString(h, p);
            p += 4 + le32(h, p);
        }
        if (p + 43 > h.length)
            throw new IllegalArgumentException();
        int location = le32(h, p + 20);
        int fileType = h[p + 42] & 0xff;
        if (location < -1 || location >= locations.size())
            throw new IllegalArgumentException();
        e.dest = s[1];
        e.components = s[4];
        e.location = fileType == 0 ? location : -1;   // the uninstaller is not a file of the mod
        return p + 43;
    }

    /**
     * The header has many sections of variable size before [Files]; instead of all of them, look for the first valid
     * entry whose destination starts with {app} and read the entries one after the other from there.
     */
    private void findEntries(byte[] h) throws IOException {
        byte[] needle = "{app}\\".getBytes(StandardCharsets.UTF_16LE);
        for (int m = indexOf(h, needle, 0); m >= 0; m = indexOf(h, needle, m + 2)) {
            int destLen = m - 4;
            for (int back = 4; back < 1024; back += 2) {
                int q = destLen - back;
                if (q < 0)
                    break;
                if (le32(h, q) != back - 4)
                    continue;
                List<Entry> found = new ArrayList<>();
                int p = q;
                while (true) {
                    Entry e = new Entry();
                    try {
                        p = parseEntry(h, p, e);
                    } catch (IllegalArgumentException | ArrayIndexOutOfBoundsException x) {
                        break;
                    }
                    if (found.isEmpty() && (!e.dest.startsWith("{app}") || e.location < 0))
                        break;
                    found.add(e);
                }
                if (found.size() >= locations.size()) {
                    for (Entry e : found)
                        if (e.location >= 0)
                            entries.add(e);
                    return;
                }
            }
        }
        throw new IOException(t("The list of files was not found in the installer.", "Nie znaleziono listy plików w instalatorze."));
    }

    private void findSlices() {
        File dir = exe.getAbsoluteFile().getParentFile();
        String name = exe.getName();
        String base = name.toLowerCase(Locale.ROOT).endsWith(".exe") ? name.substring(0, name.length() - 4) : name;
        File[] all = dir != null ? dir.listFiles() : null;
        for (int i = 0; i < sliceCount; ++i) {
            String[] wanted = {base + "-" + (i + 1) + ".bin", base + "-" + (i + 1) + "a.bin"};
            for (String w : wanted) {
                File f = new File(dir, w);
                if (f.isFile()) {
                    slices[i] = f;
                    break;
                }
            }
            if (slices[i] == null && all != null) {
                Arrays.sort(all);
                for (File f : all) {
                    String n = f.getName().toLowerCase(Locale.ROOT);
                    if (f.isFile() && (n.endsWith("-" + (i + 1) + ".bin") || n.endsWith("-" + (i + 1) + "a.bin"))) {
                        slices[i] = f;
                        break;
                    }
                }
            }
        }
    }

    /** What is wrong with the .bin files, or null when they are all there and complete. */
    String checkSlices() {
        StringBuilder b = new StringBuilder();
        for (int i = 0; i < sliceCount; ++i) {
            File f = slices[i];
            if (f == null) {
                b.append(t("Missing file ", "Brak pliku ")).append("*-").append(i + 1).append(".bin\n");
                continue;
            }
            try (RandomAccessFile r = new RandomAccessFile(f, "r")) {
                byte[] head = new byte[12];
                r.readFully(head);
                long declared = le32(head, 8) & 0xffffffffL;
                if (!startsWith(head, 0, SLICE_ID))
                    b.append(f.getName()).append(t(": not a part of the installer\n", ": to nie jest część instalatora\n"));
                else if (declared != f.length())
                    b.append(f.getName()).append(t(": incomplete (", ": niekompletny (")).append(f.length())
                            .append(" / ").append(declared).append(")\n");
            } catch (IOException e) {
                b.append(f.getName()).append(": ").append(e.getMessage()).append('\n');
            }
        }
        return b.length() == 0 ? null : b.toString().trim();
    }

    // ---- selection -----------------------------------------------------------------

    /** The files OpenGothic needs, with one of the three fonts the installer offers. */
    List<Entry> select(String font) {
        List<Entry> out = new ArrayList<>();
        Set<String> seen = new HashSet<>();
        for (Entry e : entries) {
            String c = e.components;
            String d = e.dest.toLowerCase(Locale.ROOT);
            if (!seen.add(d + "|" + e.location))
                continue;
            if (c.isEmpty() || c.equals("dx11") || c.equals("redist") || c.equals("iniReset"))
                continue;
            if (c.startsWith("font\\") && !c.equals(font))
                continue;
            if (d.startsWith("{app}\\_backupfiles\\") || d.startsWith("{app}\\_work\\tools\\"))
                continue;
            if (d.endsWith(".ico") || d.endsWith(".bmp") || d.endsWith(".m3d"))
                continue;
            out.add(e);
        }
        return out;
    }

    long size(List<Entry> files) {
        long n = 0;
        for (Entry e : files)
            n += locations.get(e.location).size;
        return n;
    }

    // ---- unpacking -------------------------------------------------------------------

    /**
     * Unpacks the files into outDir. A file that is already there with the right size is kept (it was checked when it
     * was written), so a stopped unpacking goes on where it was.
     */
    void extract(List<Entry> files, File outDir, Progress progress) throws IOException {
        long total = size(files);
        long done = 0;
        for (Entry e : files) {
            if (progress.cancelled())
                throw new Cancelled();
            Location l = locations.get(e.location);
            File dst = new File(outDir, e.path());
            progress.update(done, total, e.path());
            if (dst.isFile() && dst.length() == l.size) {
                done += l.size;
                continue;
            }
            File parent = dst.getParentFile();
            if (parent != null && !parent.isDirectory() && !parent.mkdirs())
                throw new IOException(t("Cannot create ", "Nie można utworzyć ") + parent);
            File part = new File(dst.getPath() + ".part");
            final long base = done;
            try (OutputStream out = new FileOutputStream(part)) {
                byte[] sha1 = decode(l, out, (n) -> progress.update(base + n, total, e.path()), progress);
                if (!MessageDigest.isEqual(sha1, l.sha1))
                    throw new IOException(t("Checksum mismatch: ", "Zła suma kontrolna: ") + e.path()
                            + t(" (damaged .bin file?)", " (uszkodzony plik .bin?)"));
            } catch (IOException x) {
                part.delete();
                throw x;
            }
            if (dst.exists() && !dst.delete())
                throw new IOException(t("Cannot replace ", "Nie można zastąpić ") + dst);
            if (!part.renameTo(dst))
                throw new IOException(t("Cannot rename ", "Nie można zmienić nazwy ") + part);
            done += l.size;
        }
        progress.update(total, total, "");
    }

    interface Counter {
        void written(long bytes);
    }

    /** Decodes one file into out; returns the SHA1 of what was written. */
    byte[] decode(Location l, OutputStream out, Counter counter, Progress progress) throws IOException {
        if ((l.flags & FLAG_ENCRYPTED) != 0)
            throw new IOException(t("The installer is protected by a password.", "Instalator jest chroniony hasłem."));
        if (l.subOffset != 0)
            throw new IOException("solid chunks are not supported");
        MessageDigest sha1;
        try {
            sha1 = MessageDigest.getInstance("SHA-1");
        } catch (NoSuchAlgorithmException e) {
            throw new IOException(e);
        }
        Sink sink = new Sink(out, sha1, (l.flags & FLAG_CALLOPT) != 0, counter, progress);
        long span = 4 + l.compressedSize + 64;   // Inno leaves a few bytes after a compressed chunk
        try (InputStream in = new BufferedInputStream(new SliceStream(l.firstSlice, l.start, span), 1 << 16)) {
            byte[] magic = new byte[4];
            for (int i = 0; i < 4; ++i) {
                int b = in.read();
                if (b < 0)
                    throw new EOFException();
                magic[i] = (byte) b;
            }
            if (!Arrays.equals(magic, CHUNK_ID))
                throw new IOException("bad chunk in " + slices[l.firstSlice].getName() + " at " + l.start);
            if ((l.flags & FLAG_COMPRESSED) == 0) {
                byte[] buf = new byte[1 << 16];
                long left = l.size;
                while (left > 0) {
                    int n = in.read(buf, 0, (int) Math.min(buf.length, left));
                    if (n < 0)
                        throw new EOFException(t("The .bin file ends too early.", "Plik .bin kończy się za wcześnie."));
                    sink.write(buf, 0, n);
                    left -= n;
                }
            } else {
                long n = new Lzma1Decoder(in, true).decode(sink, l.size);
                if (n != l.size)
                    throw new IOException("size mismatch");
            }
        }
        sink.finish();
        return sha1.digest();
    }

    /** The output of one file: the inverse of the x86 call filter of Inno Setup, the SHA1, the counter. */
    private static final class Sink extends OutputStream {
        private static final int BLOCK = 0x10000;
        private final OutputStream out;
        private final MessageDigest sha1;
        private final boolean callopt;
        private final Counter counter;
        private final Progress progress;
        private final byte[] block = new byte[BLOCK];
        private int fill;
        private int addr;
        private long written;
        private long reported;

        Sink(OutputStream out, MessageDigest sha1, boolean callopt, Counter counter, Progress progress) {
            this.out = out;
            this.sha1 = sha1;
            this.callopt = callopt;
            this.counter = counter;
            this.progress = progress;
        }

        @Override
        public void write(int b) throws IOException {
            write(new byte[] {(byte) b}, 0, 1);
        }

        @Override
        public void write(byte[] b, int off, int len) throws IOException {
            while (len > 0) {
                int n = Math.min(len, BLOCK - fill);
                System.arraycopy(b, off, block, fill, n);
                fill += n;
                off += n;
                len -= n;
                if (fill == BLOCK)
                    emit();
            }
        }

        private void emit() throws IOException {
            if (fill == 0)
                return;
            if (callopt)
                transform(block, fill, addr);
            addr += fill;
            sha1.update(block, 0, fill);
            out.write(block, 0, fill);
            written += fill;
            fill = 0;
            if (written - reported >= (4 << 20)) {
                reported = written;
                counter.written(written);
                if (progress.cancelled())
                    throw new Cancelled();
            }
        }

        void finish() throws IOException {
            emit();
            counter.written(written);
        }

        /** TransformCallInstructions of Inno Setup 5.2+, decoding: one buffer of up to 64 KiB at a time. */
        static void transform(byte[] p, int size, int addrOffset) {
            int end = size - 4;
            int i = 0;
            while (i < end) {
                int c = p[i] & 0xff;
                if (c != 0xe8 && c != 0xe9) {
                    ++i;
                    continue;
                }
                ++i;
                int high = p[i + 3] & 0xff;
                if (high == 0x00 || high == 0xff) {
                    int a = (addrOffset + i + 4) & 0xffffff;
                    int rel = (p[i] & 0xff) | ((p[i + 1] & 0xff) << 8) | ((p[i + 2] & 0xff) << 16);
                    rel -= a;
                    if ((rel & 0x800000) != 0)
                        p[i + 3] = (byte) ~p[i + 3];
                    p[i] = (byte) rel;
                    p[i + 1] = (byte) (rel >> 8);
                    p[i + 2] = (byte) (rel >> 16);
                }
                i += 4;
            }
        }
    }

    /** The bytes from a place in a slice on, going on in the next slices (after their header of 12 bytes). */
    private final class SliceStream extends InputStream {
        private int slice;
        private long left;
        private RandomAccessFile file;
        private long pos;

        SliceStream(int slice, long start, long length) throws IOException {
            this.slice = slice;
            this.left = length;
            this.pos = start;
            open();
        }

        private void open() throws IOException {
            if (slices[slice] == null)
                throw new IOException(t("Missing file ", "Brak pliku ") + "*-" + (slice + 1) + ".bin");
            file = new RandomAccessFile(slices[slice], "r");
            file.seek(pos);
        }

        @Override
        public int read() throws IOException {
            byte[] b = new byte[1];
            int n = read(b, 0, 1);
            return n < 0 ? -1 : b[0] & 0xff;
        }

        @Override
        public int read(byte[] b, int off, int len) throws IOException {
            while (true) {
                if (left <= 0 || file == null)
                    return -1;
                int n = file.read(b, off, (int) Math.min(len, left));
                if (n > 0) {
                    left -= n;
                    return n;
                }
                file.close();
                file = null;
                if (slice + 1 >= sliceCount)
                    return -1;
                ++slice;
                pos = 12;
                open();
            }
        }

        @Override
        public void close() throws IOException {
            if (file != null)
                file.close();
            file = null;
        }
    }

    // ---- bytes ---------------------------------------------------------------------------

    private static byte[] readAll(File f) throws IOException {
        long n = f.length();
        if (n > 64L << 20)
            throw new IOException(t("The file is too big for an installer.", "Plik jest za duży jak na instalator."));
        byte[] data = new byte[(int) n];
        try (InputStream in = new FileInputStream(f)) {
            int off = 0;
            while (off < data.length) {
                int r = in.read(data, off, data.length - off);
                if (r < 0)
                    throw new EOFException();
                off += r;
            }
        }
        return data;
    }

    private static int le32(byte[] b, int p) {
        return (b[p] & 0xff) | ((b[p + 1] & 0xff) << 8) | ((b[p + 2] & 0xff) << 16) | ((b[p + 3] & 0xff) << 24);
    }

    private static long le64(byte[] b, int p) {
        return (le32(b, p) & 0xffffffffL) | ((long) le32(b, p + 4) << 32);
    }

    private static boolean startsWith(byte[] data, int at, byte[] prefix) {
        if (at < 0 || at + prefix.length > data.length)
            return false;
        for (int i = 0; i < prefix.length; ++i)
            if (data[at + i] != prefix[i])
                return false;
        return true;
    }

    private static int indexOf(byte[] data, byte[] needle, int from) {
        outer:
        for (int i = Math.max(0, from); i <= data.length - needle.length; ++i) {
            for (int j = 0; j < needle.length; ++j)
                if (data[i + j] != needle[j])
                    continue outer;
            return i;
        }
        return -1;
    }
}
