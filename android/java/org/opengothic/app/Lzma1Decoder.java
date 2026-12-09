package org.opengothic.app;

import java.io.EOFException;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Arrays;

/**
 * A decoder of raw LZMA1 streams (the "LZMA" of Inno Setup and of 7-Zip), so the launcher can unpack the
 * installer of New Balance without a library. It follows the decoder of the public domain LZMA SDK by Igor Pavlov.
 *
 * The stream is: 5 bytes of properties (lc/lp/pb, dictionary size), then the range-coded data. The decoder stops after
 * {@code outSize} bytes, at the end marker, or (with outSize < 0) when the input ends.
 */
final class Lzma1Decoder {
    private static final int TOP = 1 << 24;
    private static final int PROB_INIT = 1024;
    private static final int STATES = 12;
    private static final int POS_STATES_MAX = 16;

    private final InputStream in;
    private final boolean eofAsZero;
    private int range;
    private int code;

    private final int lc;
    private final int lp;
    private final int pb;
    private final int dictSize;

    private final short[] isMatch = new short[STATES * POS_STATES_MAX];
    private final short[] isRep = new short[STATES];
    private final short[] isRepG0 = new short[STATES];
    private final short[] isRepG1 = new short[STATES];
    private final short[] isRepG2 = new short[STATES];
    private final short[] isRep0Long = new short[STATES * POS_STATES_MAX];
    private final short[] posSlot = new short[4 * 64];
    private final short[] posSpecial = new short[114];
    private final short[] align = new short[16];
    private final short[] literal;
    private final LenDecoder len = new LenDecoder();
    private final LenDecoder repLen = new LenDecoder();

    // the window: a circular buffer, written out to the sink as it fills
    private byte[] win;
    private int winPos;
    private int flushPos;
    private OutputStream sink;

    /**
     * @param in        the stream, starting at the 5 bytes of properties
     * @param eofAsZero the input may end a little before the decoder has finished reading ahead (Inno Setup has no
     *                  end marker): missing bytes read as zero instead of failing
     */
    Lzma1Decoder(InputStream in, boolean eofAsZero) throws IOException {
        this.in = in;
        this.eofAsZero = eofAsZero;
        int d = readByteStrict();
        if (d >= 9 * 5 * 5)
            throw new IOException("bad LZMA properties");
        lc = d % 9;
        d /= 9;
        lp = d % 5;
        pb = d / 5;
        int ds = 0;
        for (int i = 0; i < 4; ++i)
            ds |= readByteStrict() << (8 * i);
        dictSize = ds;
        literal = new short[0x300 << (lc + lp)];
    }

    int dictionarySize() {
        return dictSize;
    }

    private int readByteStrict() throws IOException {
        int b = in.read();
        if (b < 0)
            throw new EOFException("LZMA stream too short");
        return b;
    }

    private int nextByte() throws IOException {
        int b = in.read();
        if (b < 0) {
            if (eofAsZero)
                return 0;
            throw new EOFException("LZMA stream ends early");
        }
        return b;
    }

    // ---- range decoder ---------------------------------------------------------

    private int bit(short[] probs, int i) throws IOException {
        int p = probs[i];
        int bound = (range >>> 11) * p;
        int r;
        if ((code ^ 0x80000000) < (bound ^ 0x80000000)) {
            range = bound;
            probs[i] = (short) (p + ((2048 - p) >>> 5));
            r = 0;
        } else {
            range -= bound;
            code -= bound;
            probs[i] = (short) (p - (p >>> 5));
            r = 1;
        }
        if ((range & 0xff000000) == 0) {
            range <<= 8;
            code = (code << 8) | nextByte();
        }
        return r;
    }

    private int direct(int count) throws IOException {
        int result = 0;
        for (int i = 0; i < count; ++i) {
            range >>>= 1;
            int t = (code - range) >>> 31;
            code -= range & (t - 1);
            result = (result << 1) | (1 - t);
            if ((range & 0xff000000) == 0) {
                range <<= 8;
                code = (code << 8) | nextByte();
            }
        }
        return result;
    }

    private int tree(short[] probs, int base, int bits) throws IOException {
        int m = 1;
        for (int i = 0; i < bits; ++i)
            m = (m << 1) + bit(probs, base + m);
        return m - (1 << bits);
    }

    private int reverseTree(short[] probs, int base, int bits) throws IOException {
        int m = 1;
        int symbol = 0;
        for (int i = 0; i < bits; ++i) {
            int b = bit(probs, base + m);
            m = (m << 1) + b;
            symbol |= b << i;
        }
        return symbol;
    }

    private final class LenDecoder {
        final short[] choice = new short[2];
        final short[] low = new short[POS_STATES_MAX * 8];
        final short[] mid = new short[POS_STATES_MAX * 8];
        final short[] high = new short[256];

        void reset() {
            Arrays.fill(choice, (short) PROB_INIT);
            Arrays.fill(low, (short) PROB_INIT);
            Arrays.fill(mid, (short) PROB_INIT);
            Arrays.fill(high, (short) PROB_INIT);
        }

        int decode(int posState) throws IOException {
            if (bit(choice, 0) == 0)
                return tree(low, posState * 8, 3);
            if (bit(choice, 1) == 0)
                return 8 + tree(mid, posState * 8, 3);
            return 16 + tree(high, 0, 8);
        }
    }

    // ---- window ------------------------------------------------------------------

    private void put(byte b) throws IOException {
        win[winPos++] = b;
        if (winPos == win.length) {
            sink.write(win, flushPos, winPos - flushPos);
            winPos = 0;
            flushPos = 0;
        }
    }

    private byte get(int dist) {
        int i = winPos - dist - 1;
        if (i < 0)
            i += win.length;
        return win[i];
    }

    private void flush() throws IOException {
        if (winPos > flushPos)
            sink.write(win, flushPos, winPos - flushPos);
        flushPos = winPos;
    }

    // ---- decoding ------------------------------------------------------------------

    /**
     * Decodes into {@code out}.
     *
     * @param outSize the size of the data, or -1 when it is not known (then up to the end marker or the input)
     * @return the number of bytes written
     */
    long decode(OutputStream out, long outSize) throws IOException {
        sink = out;
        long windowSize = Math.max(4096, dictSize & 0xffffffffL);
        if (outSize >= 0)
            windowSize = Math.min(windowSize, Math.max(4096, outSize));
        win = new byte[(int) Math.min(windowSize, Integer.MAX_VALUE - 16)];
        winPos = flushPos = 0;

        Arrays.fill(isMatch, (short) PROB_INIT);
        Arrays.fill(isRep, (short) PROB_INIT);
        Arrays.fill(isRepG0, (short) PROB_INIT);
        Arrays.fill(isRepG1, (short) PROB_INIT);
        Arrays.fill(isRepG2, (short) PROB_INIT);
        Arrays.fill(isRep0Long, (short) PROB_INIT);
        Arrays.fill(posSlot, (short) PROB_INIT);
        Arrays.fill(posSpecial, (short) PROB_INIT);
        Arrays.fill(align, (short) PROB_INIT);
        Arrays.fill(literal, (short) PROB_INIT);
        len.reset();
        repLen.reset();

        code = 0;
        range = -1;
        for (int i = 0; i < 5; ++i)
            code = (code << 8) | nextByte();

        final int posMask = (1 << pb) - 1;
        final int litPosMask = (1 << lp) - 1;
        int state = 0;
        int rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;
        int prev = 0;
        long pos = 0;
        final long limit = outSize < 0 ? Long.MAX_VALUE : outSize;
        try {
            while (pos < limit) {
                int posState = (int) pos & posMask;
                if (bit(isMatch, (state << 4) + posState) == 0) {
                    int base = 0x300 * ((((int) pos & litPosMask) << lc) + ((prev & 0xff) >>> (8 - lc)));
                    int symbol = 1;
                    if (state >= 7) {
                        int matchByte = get(rep0) & 0xff;
                        do {
                            int matchBit = (matchByte >> 7) & 1;
                            matchByte <<= 1;
                            int b = bit(literal, base + ((1 + matchBit) << 8) + symbol);
                            symbol = (symbol << 1) | b;
                            if (matchBit != b) {
                                while (symbol < 0x100)
                                    symbol = (symbol << 1) | bit(literal, base + symbol);
                                break;
                            }
                        } while (symbol < 0x100);
                    } else {
                        while (symbol < 0x100)
                            symbol = (symbol << 1) | bit(literal, base + symbol);
                    }
                    prev = symbol & 0xff;
                    put((byte) prev);
                    state = state < 4 ? 0 : (state < 10 ? state - 3 : state - 6);
                    ++pos;
                    continue;
                }
                int length;
                if (bit(isRep, state) == 1) {
                    length = 0;
                    if (bit(isRepG0, state) == 0) {
                        if (bit(isRep0Long, (state << 4) + posState) == 0) {
                            state = state < 7 ? 9 : 11;
                            length = 1;
                        }
                    } else {
                        int distance;
                        if (bit(isRepG1, state) == 0) {
                            distance = rep1;
                        } else {
                            if (bit(isRepG2, state) == 0) {
                                distance = rep2;
                            } else {
                                distance = rep3;
                                rep3 = rep2;
                            }
                            rep2 = rep1;
                        }
                        rep1 = rep0;
                        rep0 = distance;
                    }
                    if (length == 0) {
                        length = 2 + repLen.decode(posState);
                        state = state < 7 ? 8 : 11;
                    }
                } else {
                    rep3 = rep2;
                    rep2 = rep1;
                    rep1 = rep0;
                    length = 2 + len.decode(posState);
                    state = state < 7 ? 7 : 10;
                    int lenState = Math.min(length - 2, 3);
                    int slot = tree(posSlot, lenState * 64, 6);
                    if (slot >= 4) {
                        int directBits = (slot >> 1) - 1;
                        rep0 = (2 | (slot & 1)) << directBits;
                        if (slot < 14) {
                            rep0 += reverseTree(posSpecial, rep0 - slot - 1, directBits);
                        } else {
                            rep0 += direct(directBits - 4) << 4;
                            rep0 += reverseTree(align, 0, 4);
                            if (rep0 < 0) {
                                if (rep0 == -1)
                                    break;   // end marker
                                throw new IOException("LZMA data is corrupt");
                            }
                        }
                    } else {
                        rep0 = slot;
                    }
                }
                if ((rep0 & 0xffffffffL) >= pos || rep0 >= win.length)
                    throw new IOException("LZMA data is corrupt (distance)");
                if (length > limit - pos)
                    length = (int) (limit - pos);
                for (int i = 0; i < length; ++i)
                    put(get(rep0));
                pos += length;
                prev = get(0) & 0xff;
            }
        } catch (EOFException e) {
            if (outSize >= 0)
                throw e;
            // size not known (the headers of the installer): the input simply ended
        }
        flush();
        win = null;
        return pos;
    }
}
