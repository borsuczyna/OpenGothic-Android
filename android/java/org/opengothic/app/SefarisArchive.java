package org.opengothic.app;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;

import me.zhanghai.android.libarchive.Archive;
import me.zhanghai.android.libarchive.ArchiveEntry;
import me.zhanghai.android.libarchive.ArchiveException;

import com.github.junrar.rarfile.FileHeader;

/**
 * Opens the archives that are not ZIP (RAR 4 and 5, 7z, and others) with libarchive (https://github.com/zhanghai/libarchive-android,
 * a dependency of the Gradle build). RAR 4 (RAR 1.5 to 4.x) is read with junrar (https://github.com/junrar/junrar, a port of UnRAR):
 * the decoder of libarchive (3.7.7) breaks some of them, "Bad RAR file data" in the middle of a big file (WastelandMod2_PL.rar:
 * Wasteland.mod differs from the one of UnRAR from the byte 2446674). libarchive stays the way for RAR 5, 7z and the rest, and
 * for RAR 4 when junrar cannot open it. {@link SefarisInstaller} finds this class by its name, so a build without the library (the
 * script build-apk.sh leaves this file out) still works, only without these archives.
 */
final class SefarisArchive implements SefarisInstaller.Unpacker {
    private static final int BLOCK = 65536;

    @Override
    public void readFile(File file, SefarisInstaller.Sink sink, SpineInstaller.Progress progress) throws IOException {
        String junrar;
        try (FileInputStream in = new FileInputStream(file)) {
            junrar = readRar4(in.getChannel(), sink, progress);
        }
        if (junrar == null)
            return;
        libarchive(-1, file, file.length(), sink, progress, junrar);
    }

    @Override
    public void readFd(int fd, long size, SefarisInstaller.Sink sink, SpineInstaller.Progress progress) throws IOException {
        // the file that the player chose: a copy of the descriptor, read at positions (pread), so the offset of the descriptor that
        // libarchive may read after it stays where it is. Not /proc/self/fd/N: Android does not let the app open the file again
        // by that path (the RAR of Wasteland went to libarchive and its "Bad RAR file data" without a word about junrar).
        String junrar;
        try (android.os.ParcelFileDescriptor copy = android.os.ParcelFileDescriptor.fromFd(fd);
             FileInputStream in = new FileInputStream(copy.getFileDescriptor())) {
            junrar = readRar4(in.getChannel(), sink, progress);
        }
        if (junrar == null)
            return;
        libarchive(fd, null, size, sink, progress, junrar);
    }

    private static final String NOT_RAR4 = "";

    /** libarchive; when junrar could not open a RAR 4, its reason goes with the error of libarchive into the report. */
    private static void libarchive(int fd, File file, long size, SefarisInstaller.Sink sink, SpineInstaller.Progress progress,
                                   String junrar) throws IOException {
        try {
            read(fd, file, size, sink, progress);
        } catch (SpineInstaller.Cancelled e) {
            throw e;
        } catch (IOException e) {
            if (junrar.equals(NOT_RAR4))
                throw e;
            throw new IOException(e.getMessage() + " (junrar: " + junrar + ")", e);
        }
    }

    /** "Rar!" 1A 07 00: RAR 1.5 to 4.x (RAR 5 has 1A 07 01 00). */
    private static boolean isRar4(java.nio.channels.FileChannel channel) {
        java.nio.ByteBuffer head = java.nio.ByteBuffer.allocate(7);
        try {
            while (head.hasRemaining()) {
                if (channel.read(head, head.position()) < 0)
                    return false;
            }
        } catch (IOException e) {
            return false;
        }
        byte[] h = head.array();
        return h[0] == 'R' && h[1] == 'a' && h[2] == 'r' && h[3] == '!' && h[4] == 0x1a && h[5] == 0x07 && h[6] == 0x00;
    }

    /**
     * RAR 4 with junrar. Null when it is done; else why junrar did not read it (NOT_RAR4 for another format, or junrar is not
     * there or cannot open the archive at all), and libarchive tries it then. An error in the data of a file is thrown: junrar
     * checks the CRC of every file.
     */
    private static String readRar4(java.nio.channels.FileChannel channel, SefarisInstaller.Sink sink, SpineInstaller.Progress progress)
            throws IOException {
        if (!isRar4(channel))
            return NOT_RAR4;
        com.github.junrar.Archive archive;
        try {
            archive = new com.github.junrar.Archive(new OneVolume(channel), null, null);
        } catch (com.github.junrar.exception.RarException | IOException | LinkageError | RuntimeException e) {
            // LinkageError: a build without junrar, or a part of it that this version of Android does not have
            android.util.Log.w("OpenGothic/Archive", "junrar cannot open the archive, libarchive tries it: " + e);
            return String.valueOf(e);
        }
        try {
            if (archive.isEncrypted())
                throw new IOException(encrypted());
            long total = 0;
            for (FileHeader h : archive.getFileHeaders())
                if (!h.isDirectory())
                    total += Math.max(0, h.getFullUnpackSize());
            final long[] done = {0};
            FileHeader h;
            while ((h = archive.nextFileHeader()) != null) {
                if (progress.cancelled())
                    throw new SpineInstaller.Cancelled();
                // only the files: the folders are made from the paths of the files
                if (h.isDirectory())
                    continue;
                if (h.isEncrypted())
                    throw new IOException(encrypted());
                String path = h.getFileName();
                if (path == null || path.isEmpty())
                    continue;
                path = path.replace('\\', '/');
                RarFileStream data = new RarFileStream(archive, h);
                boolean read = false;
                try {
                    sink.file(path, new CountedStream(data, done, total, progress));
                    read = true;
                } finally {
                    // to the end of the file (and its error) after a normal read, at once after an error or a cancel
                    if (read)
                        data.close();
                    else
                        data.abandon();
                }
            }
            return null;
        } catch (com.github.junrar.exception.RarException e) {
            throw new IOException(Texts.t("The archive cannot be read: ", "Nie można odczytać archiwum: ") + e, e);
        } finally {
            try {
                archive.close();
            } catch (IOException ignored) {
                // nothing is left to do with it
            }
        }
    }

    /** The archive as the only volume of junrar: read at positions from the channel of a file or of a descriptor. */
    private static final class OneVolume implements com.github.junrar.volume.VolumeManager, com.github.junrar.volume.Volume {
        private final java.nio.channels.FileChannel channel;
        private com.github.junrar.Archive archive;

        OneVolume(java.nio.channels.FileChannel channel) {
            this.channel = channel;
        }

        @Override
        public com.github.junrar.volume.Volume nextVolume(com.github.junrar.Archive archive, com.github.junrar.volume.Volume last) {
            if (last != null)
                return null;   // one file, not a RAR of many parts
            this.archive = archive;
            return this;
        }

        @Override
        public com.github.junrar.io.SeekableReadOnlyByteChannel getChannel() {
            return new PositionalChannel(channel);
        }

        @Override
        public long getLength() {
            try {
                return channel.size();
            } catch (IOException e) {
                return 0;
            }
        }

        @Override
        public com.github.junrar.Archive getArchive() {
            return archive;
        }
    }

    /** A position of its own over the file channel; close does not close the file (the caller does that). */
    private static final class PositionalChannel implements com.github.junrar.io.SeekableReadOnlyByteChannel {
        private final java.nio.channels.FileChannel channel;
        private long position;

        PositionalChannel(java.nio.channels.FileChannel channel) {
            this.channel = channel;
        }

        @Override
        public long getPosition() {
            return position;
        }

        @Override
        public void setPosition(long pos) {
            position = pos;
        }

        @Override
        public int read() throws IOException {
            byte[] one = new byte[1];
            return read(one, 0, 1) <= 0 ? -1 : one[0] & 0xff;
        }

        @Override
        public int read(byte[] buffer, int off, int count) throws IOException {
            if (count == 0)
                return 0;
            int n = channel.read(java.nio.ByteBuffer.wrap(buffer, off, count), position);
            if (n > 0)
                position += n;
            return n;
        }

        @Override
        public int readFully(byte[] buffer, int count) throws IOException {
            int done = 0;
            while (done < count) {
                int n = read(buffer, done, count - done);
                if (n <= 0)
                    break;
                done += n;
            }
            return done;
        }

        @Override
        public void close() {
            // the file is closed by the one that opened it
        }
    }

    private static String encrypted() {
        return Texts.t("The archive is protected with a password, the app cannot open it.",
                "Archiwum jest chronione hasłem, aplikacja go nie otworzy.");
    }

    /**
     * One file of junrar as a stream: a thread unpacks it into a pipe. Archive.getInputStream does the same but drops the errors
     * of the thread (a bad CRC would end the file early, without a word); here the error is thrown at the end of the data. A file
     * that is not read to the end is unpacked to the end anyway: in a solid archive the next file needs what came before it.
     */
    private static final class RarFileStream extends InputStream {
        private final java.io.PipedInputStream in;
        private final Thread thread;
        private volatile Throwable error;
        private boolean closed;

        RarFileStream(final com.github.junrar.Archive archive, final FileHeader header) throws IOException {
            final java.io.PipedOutputStream out = new java.io.PipedOutputStream();
            in = new java.io.PipedInputStream(out, 1 << 20);
            thread = new Thread(new Runnable() {
                @Override
                public void run() {
                    try {
                        archive.extractFile(header, out);
                    } catch (Throwable e) {
                        error = e;
                    } finally {
                        try {
                            out.close();
                        } catch (IOException ignored) {
                            // the reader sees the end of the data
                        }
                    }
                }
            }, "junrar");
            thread.start();
        }

        @Override
        public int read() throws IOException {
            byte[] one = new byte[1];
            return read(one, 0, 1) < 0 ? -1 : one[0] & 0xff;
        }

        @Override
        public int read(byte[] b, int off, int len) throws IOException {
            int n = in.read(b, off, len);
            if (n < 0)
                finish();
            return n;
        }

        private void finish() throws IOException {
            try {
                thread.join();
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new java.io.InterruptedIOException();
            }
            Throwable e = error;
            if (e != null)
                throw new IOException(Texts.t("The archive cannot be read: ", "Nie można odczytać archiwum: ") + e, e);
        }

        /** The end without the rest of the file: the thread stops at its next write into the closed pipe. */
        void abandon() {
            closed = true;
            try {
                in.close();
            } catch (IOException ignored) {
                // nothing is left to do with it
            }
        }

        @Override
        public void close() throws IOException {
            if (closed)
                return;
            closed = true;
            try {
                byte[] skip = new byte[65536];
                while (in.read(skip) >= 0) {
                    // the rest of the file
                }
                finish();
            } finally {
                in.close();
            }
        }
    }

    /** The data of a file of junrar, with the progress (the unpacked bytes of all the files) and the cancel of the player. */
    private static final class CountedStream extends java.io.FilterInputStream {
        private final long[] done;
        private final long total;
        private final SpineInstaller.Progress progress;

        CountedStream(InputStream in, long[] done, long total, SpineInstaller.Progress progress) {
            super(in);
            this.done = done;
            this.total = total;
            this.progress = progress;
        }

        @Override
        public int read() throws IOException {
            byte[] one = new byte[1];
            return read(one, 0, 1) < 0 ? -1 : one[0] & 0xff;
        }

        @Override
        public int read(byte[] b, int off, int len) throws IOException {
            if (progress.cancelled())
                throw new SpineInstaller.Cancelled();
            int n = super.read(b, off, len);
            if (n > 0) {
                done[0] += n;
                progress.update(done[0], total, SefarisInstaller.UNPACK);
            }
            return n;
        }
    }

    private static void read(int fd, File file, long size, SefarisInstaller.Sink sink, SpineInstaller.Progress progress) throws IOException {
        long archive;
        try {
            archive = Archive.readNew();
        } catch (ArchiveException e) {
            throw failed(e);
        }
        try {
            Archive.setCharset(archive, "UTF-8".getBytes(StandardCharsets.UTF_8));
            Archive.readSupportFilterAll(archive);
            Archive.readSupportFormatAll(archive);
            if (file != null)
                Archive.readOpenFileName(archive, file.getPath().getBytes(StandardCharsets.UTF_8), BLOCK);
            else
                Archive.readOpenFd(archive, fd, BLOCK);

            ByteBuffer buffer = ByteBuffer.allocate(131072);
            long entry;
            while ((entry = Archive.readNextHeader(archive)) != 0) {
                if (progress.cancelled())
                    throw new SpineInstaller.Cancelled();
                // only the files: the folders are made from the paths of the files, links are of no use
                if (ArchiveEntry.filetype(entry) != ArchiveEntry.AE_IFREG)
                    continue;
                String path = ArchiveEntry.pathnameUtf8(entry);
                if (path == null) {
                    byte[] raw = ArchiveEntry.pathname(entry);
                    if (raw == null)
                        continue;
                    path = new String(raw, StandardCharsets.ISO_8859_1);
                }
                if (ArchiveEntry.isEncrypted(entry))
                    throw new IOException(encrypted());
                sink.file(path, new EntryStream(archive, buffer, size, progress));
            }
        } catch (ArchiveException e) {
            throw failed(e);
        } finally {
            try {
                Archive.free(archive);
            } catch (ArchiveException ignored) {
                // nothing is left to do with it
            }
        }
    }

    private static IOException failed(ArchiveException e) {
        return new IOException(Texts.t("The archive cannot be read: ", "Nie można odczytać archiwum: ")
                + (e.getMessage() != null ? e.getMessage() : "code " + e.getCode()), e);
    }

    /** The data of the file that libarchive is at now. It ends with the file; what is not read is skipped by the next header. */
    private static final class EntryStream extends InputStream {
        private final long archive;
        private final ByteBuffer buffer;
        private final long size;
        private final SpineInstaller.Progress progress;
        private int position;
        private int limit;

        EntryStream(long archive, ByteBuffer buffer, long size, SpineInstaller.Progress progress) {
            this.archive = archive;
            this.buffer = buffer;
            this.size = size;
            this.progress = progress;
        }

        @Override
        public int read() throws IOException {
            byte[] one = new byte[1];
            return read(one, 0, 1) < 0 ? -1 : one[0] & 0xff;
        }

        @Override
        public int read(byte[] b, int off, int len) throws IOException {
            if (len == 0)
                return 0;
            if (position == limit) {
                if (progress.cancelled())
                    throw new SpineInstaller.Cancelled();
                buffer.clear();
                try {
                    Archive.readData(archive, buffer);
                    // the position of the buffer is the number of the bytes that were read, 0 at the end of the file
                    limit = buffer.position();
                    progress.update(Archive.filterBytes(archive, 0), size, SefarisInstaller.UNPACK);
                } catch (ArchiveException e) {
                    throw failed(e);
                }
                position = 0;
                if (limit == 0)
                    return -1;
            }
            int n = Math.min(len, limit - position);
            System.arraycopy(buffer.array(), position, b, off, n);
            position += n;
            return n;
        }
    }
}
