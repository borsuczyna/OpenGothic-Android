#!/usr/bin/env python3
"""
nb_unpack.py - test unpacker for the "Gothic 2 New Balance" installer
(NewBalanceMod.exe + NewBalanceMod-1.bin ... -4.bin) without running the exe.

The installer is Inno Setup 6.1 (unicode) with disk spanning:
  * the exe holds only the setup headers (file list, SHA1, offsets),
  * all mod data lives in 4 external slices (*.bin).

This script reads the headers straight from the exe, finds every file in the
.bin slices, decompresses it (LZMA1 / stored / x86 call filter) and verifies
the SHA1 stored by the installer. It is meant as a feasibility test before the
same logic is ported to the Android launcher (Java: XZ for Java's
LZMAInputStream reads raw LZMA1 the same way).

Usage:
  python3 nb_unpack.py info    NewBalanceMod.exe            # headers + slices
  python3 nb_unpack.py list    NewBalanceMod.exe [--all]    # file list
  python3 nb_unpack.py test    NewBalanceMod.exe [--max-mb N] [--all]
  python3 nb_unpack.py extract NewBalanceMod.exe OUTDIR [--all] [--font latin]

By default only the files OpenGothic needs are selected (profile "opengothic"):
VDF archives, videos, presets, translation; skipped are the DX11 renderer,
VC++ redists, Union exes, modding tools and the Windows ini presets.
--all selects every file of the installer.

The .bin files are looked up next to the exe (or with --bin-dir).
Python 3.8+, standard library only.
"""
import argparse
import glob
import hashlib
import itertools
import lzma
import os
import re
import struct
import sys
import time

EXE_OFFSET_TABLE_ID = b'rDlPtS\xcd\xe6\xd7\x7b\x0b\x2a'
SETUP_DATA_ID = b'Inno Setup Setup Data (6.1.0) (u)'
SLICE_ID = b'idska32\x1a'
CHUNK_ID = b'zlb\x1a'

# TSetupFileLocationEntry (6.1): FirstSlice, LastSlice, StartOffset,
# ChunkSuboffset, OriginalSize, ChunkCompressedSize, SHA1, TimeStamp,
# FileVersionMS, FileVersionLS, Flags(2 bytes)
LOC_FMT = '<iiIqqq20sQII2s'
LOC_SIZE = struct.calcsize(LOC_FMT)  # 74
FLAG_CALLOPT = 0x0010      # floCallInstructionOptimized: x86 CALL/JMP transform
FLAG_COMPRESSED = 0x0080   # floChunkCompressed: LZMA chunk
FLAG_ENCRYPTED_MASK = 0x0040  # floChunkEncrypted: password protected

FONT_COMPONENTS = {'cyrillic': 'font\\1', 'latin': 'font\\2', 'original': 'font\\3'}


class UnpackError(Exception):
    pass


# --------------------------------------------------------------------------
# Setup header (inside the exe)
# --------------------------------------------------------------------------
def read_block(data, pos):
    """Inno 'block': CRC32, StoredSize, Compressed flag, then 4096-byte
    chunks each prefixed with its own CRC32. Returns (payload, next_pos)."""
    _crc, size, compressed = struct.unpack_from('<IIB', data, pos)
    pos += 9
    raw = bytearray()
    left = size
    while left > 0:
        n = min(4096, left - 4)
        raw += data[pos + 4:pos + 4 + n]
        pos += 4 + n
        left -= 4 + n
    if compressed:
        raw = lzma_raw_decode(bytes(raw), None)
    return bytes(raw), pos


def lzma_raw_decode(raw, out_size):
    props = raw[:5]
    dec = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[
        lzma._decode_filter_properties(lzma.FILTER_LZMA1, props)])
    out = bytearray()
    data = raw[5:]
    step = 1 << 16
    for i in range(0, len(data), step):
        try:
            out += dec.decompress(data[i:i + step])
        except lzma.LZMAError:
            # Inno streams have no end marker; trailing bytes may trip the
            # decoder after all useful output has been produced.
            break
        if out_size is not None and len(out) >= out_size:
            break
    return bytes(out)


def read_string(buf, pos):
    n = struct.unpack_from('<I', buf, pos)[0]
    if n > 8192 or n % 2:
        raise ValueError
    return buf[pos + 4:pos + 4 + n].decode('utf-16le'), pos + 4 + n


# TSetupFileEntry (6.1 unicode): 10 strings, then
# MinVersion(10) OnlyBelowVersion(10) LocationEntry(i32) Attribs(i32)
# ExternalSize(i64) PermissionsEntry(i16) Options(4) FileType(u8)
FILE_FIXED_FMT = '<10s10siiqh4sB'
FILE_FIXED_SIZE = struct.calcsize(FILE_FIXED_FMT)


def parse_file_entry(h, pos, nloc):
    strs = []
    for _ in range(10):
        s, pos = read_string(h, pos)
        strs.append(s)
    fx = struct.unpack_from(FILE_FIXED_FMT, h, pos)
    loc = fx[2]
    if not (-1 <= loc < nloc):
        raise ValueError
    return {
        'source': strs[0], 'dest': strs[1], 'components': strs[4],
        'tasks': strs[5], 'languages': strs[6], 'check': strs[7],
        'location': loc, 'file_type': fx[7],
    }, pos + FILE_FIXED_SIZE


def find_file_entries(h, nloc):
    """The setup header has many variable sections before [Files]; instead of
    parsing all of them we look for the first valid file entry whose
    destination starts with {app} and then read entries sequentially."""
    needle = '{app}\\'.encode('utf-16le')
    for m in re.finditer(re.escape(needle), h):
        dest_len_pos = m.start() - 4
        # source string (usually empty) directly precedes the dest string
        for back in range(4, 1024, 2):
            q = dest_len_pos - back
            if q < 0:
                break
            if struct.unpack_from('<I', h, q)[0] != back - 4:
                continue
            try:
                first, _ = parse_file_entry(h, q, nloc)
            except (ValueError, struct.error, UnicodeDecodeError):
                continue
            if first['dest'].startswith('{app}') and first['location'] >= 0:
                entries = []
                pos = q
                while True:
                    try:
                        e, pos = parse_file_entry(h, pos, nloc)
                    except (ValueError, struct.error, UnicodeDecodeError):
                        break
                    entries.append(e)
                if len(entries) >= nloc:
                    return entries
    raise UnpackError('could not locate [Files] entries in setup header')


class Installer:
    def __init__(self, exe_path, bin_dir=None):
        self.exe_path = exe_path
        data = open(exe_path, 'rb').read()
        t = data.find(EXE_OFFSET_TABLE_ID)
        if t < 0:
            raise UnpackError('not an Inno Setup installer (no offset table)')
        (_ver, total, _off_exe, _usz_exe, _crc_exe,
         off0, off1) = struct.unpack_from('<7I', data, t + 12)
        self.offset0, self.offset1 = off0, off1
        if not data[off0:off0 + len(SETUP_DATA_ID)] == SETUP_DATA_ID:
            ver = data[off0:off0 + 64].split(b'\0')[0]
            raise UnpackError('unsupported setup version: %r' % ver)
        pos = off0 + 64
        self.header, pos = read_block(data, pos)
        locblock, pos = read_block(data, pos)
        if len(locblock) % LOC_SIZE:
            raise UnpackError('file location block has unexpected size')
        self.locations = [struct.unpack_from(LOC_FMT, locblock, i)
                          for i in range(0, len(locblock), LOC_SIZE)]
        self.files = [f for f in find_file_entries(self.header, len(self.locations))
                      if f['file_type'] == 0 and f['location'] >= 0]
        self.app_name = self._guess_app_name()
        self.slice_count = max(l[1] for l in self.locations) + 1
        self.bin_dir = bin_dir or os.path.dirname(os.path.abspath(exe_path))
        self.slices = self._find_slices()
        self._fh = {}

    def _guess_app_name(self):
        try:
            # first string of the TSetupHeader is AppName
            s, _ = read_string(self.header, 0)
            return s
        except Exception:
            return '?'

    def _find_slices(self):
        base = os.path.splitext(os.path.basename(self.exe_path))[0]
        found = []
        for i in range(1, self.slice_count + 1):
            cands = [os.path.join(self.bin_dir, '%s-%d.bin' % (base, i)),
                     os.path.join(self.bin_dir, '%s-%da.bin' % (base, i))]
            cands += sorted(glob.glob(os.path.join(self.bin_dir, '*-%d.bin' % i)))
            cands += sorted(glob.glob(os.path.join(self.bin_dir, '*-%da.bin' % i)))
            found.append(next((c for c in cands if os.path.isfile(c)), None))
        return found

    # -- slice access ------------------------------------------------------
    def check_slice(self, idx):
        path = self.slices[idx]
        if not path:
            return 'MISSING'
        with open(path, 'rb') as f:
            hdr = f.read(12)
        real = os.path.getsize(path)
        if hdr[:8] != SLICE_ID:
            return 'BAD HEADER %r' % hdr[:8]
        declared = struct.unpack_from('<I', hdr, 8)[0]
        if declared != real:
            return 'SIZE MISMATCH (header %d, file %d) - incomplete download?' % (declared, real)
        return 'OK (%d bytes)' % real

    def _open(self, idx):
        if idx not in self._fh:
            if not self.slices[idx]:
                raise UnpackError('missing slice %d (*-%d.bin)' % (idx + 1, idx + 1))
            self._fh[idx] = open(self.slices[idx], 'rb')
        return self._fh[idx]

    def read_span(self, first_slice, offset, nbytes):
        """Generator of raw bytes starting at slice/offset, continuing into
        the following slices (after their 12-byte header) if needed."""
        idx, pos = first_slice, offset
        left = nbytes
        while left > 0:
            f = self._open(idx)
            end = os.path.getsize(self.slices[idx])
            f.seek(pos)
            while left > 0 and pos < end:
                n = min(1 << 20, left, end - pos)
                b = f.read(n)
                if not b:
                    raise UnpackError('unexpected EOF in slice %d' % idx)
                pos += len(b)
                left -= len(b)
                yield b
            if left > 0:
                idx += 1
                if idx >= self.slice_count:
                    return  # callers check the decoded size
                pos = 12

    # -- file decoding -----------------------------------------------------
    def decode(self, loc_index, sink):
        """Decode one file location into sink(bytes). Returns a dict with
        diagnostics; raises UnpackError on failure."""
        (first, _last, start, subofs, orig, csize, sha1, _ts, _vms, _vls,
         flags_raw) = self.locations[loc_index]
        flags = struct.unpack('<H', flags_raw)[0]
        if flags & FLAG_ENCRYPTED_MASK:
            raise UnpackError('chunk is encrypted (password protected) - unsupported')
        if subofs != 0:
            raise UnpackError('solid chunks (suboffset %d) not supported' % subofs)
        h = hashlib.sha1()
        callopt = CallFilter() if flags & FLAG_CALLOPT else None
        written = 0

        def emit(b):
            nonlocal written
            if callopt:
                b = callopt.feed(b)
            h.update(b)
            sink(b)
            written += len(b)

        stream = self.read_span(first, start, 4 + csize + 64)
        buf = bytearray()
        for b in stream:
            buf += b
            if len(buf) >= 4:
                break
        if bytes(buf[:4]) != CHUNK_ID:
            raise UnpackError('bad chunk magic %r at slice %d offset %d'
                              % (bytes(buf[:4]), first, start))
        buf = buf[4:]
        consumed = 0
        if not flags & FLAG_COMPRESSED:
            need = orig
            for b in itertools.chain([bytes(buf)], stream):
                take = b[:need - consumed]
                if take:
                    emit(take)
                    consumed += len(take)
                if consumed >= need:
                    break
        else:
            dec = None
            pending = bytes(buf)
            it = iter(stream)
            while written < orig:
                if dec is None:
                    while len(pending) < 5:
                        pending += next(it)
                    props = pending[:5]
                    if props[0] >= 9 * 5 * 5:
                        raise UnpackError('invalid LZMA props %s' % props.hex())
                    dec = lzma.LZMADecompressor(lzma.FORMAT_RAW, filters=[
                        lzma._decode_filter_properties(lzma.FILTER_LZMA1, props)])
                    consumed = 5
                    pending = pending[5:]
                if dec.eof:
                    break
                if not pending:
                    try:
                        pending = next(it)
                    except StopIteration:
                        break
                chunk, pending = pending[:1 << 16], pending[1 << 16:]
                consumed += len(chunk)
                out = dec.decompress(chunk, max_length=orig - written)
                if out:
                    emit(out)
                while not dec.eof and not dec.needs_input and written < orig:
                    out = dec.decompress(b'', max_length=orig - written)
                    if not out:
                        break
                    emit(out)
        if callopt:
            tail = callopt.flush()
            if tail:
                h.update(tail)
                sink(tail)
                written += len(tail)
        if written != orig:
            raise UnpackError('size mismatch: got %d, expected %d' % (written, orig))
        ok = h.digest() == sha1
        return {'size': orig, 'compressed': bool(flags & FLAG_COMPRESSED),
                'callopt': bool(callopt), 'sha1_ok': ok}

    # -- selection -----------------------------------------------------------
    def select(self, all_files=False, font='original'):
        out, seen = [], set()
        for f in self.files:
            key = (f['dest'].lower(), f['location'])
            if key in seen:
                continue
            seen.add(key)
            comp = f['components']
            d = f['dest'].lower()
            if not all_files:
                if comp in ('dx11', 'redist', 'iniReset', ''):
                    continue
                if comp.startswith('font\\') and comp != FONT_COMPONENTS[font]:
                    continue
                if d.startswith('{app}\\_backupfiles\\') or d.startswith('{app}\\_work\\tools\\'):
                    continue
                if d.endswith(('.ico', '.bmp', '.m3d')):
                    continue
            out.append(f)
        return out


class CallFilter:
    """Inverse of Inno Setup 5.2+ TransformCallInstructions, applied per
    64 KiB buffer exactly like the installer's DecompressFile loop."""
    BLOCK = 0x10000

    def __init__(self):
        self.buf = bytearray()
        self.addr = 0

    def _transform(self, p):
        size = len(p) - 4
        i = 0
        addr_off = self.addr
        find = p.find
        while i < size:
            j1 = find(b'\xe8', i, size)
            j2 = find(b'\xe9', i, size)
            if j1 < 0 and j2 < 0:
                break
            j = j1 if j2 < 0 or (0 <= j1 < j2) else j2
            i = j + 1
            if p[i + 3] in (0x00, 0xFF):
                addr = (addr_off + i + 4) & 0xFFFFFF
                rel = p[i] | (p[i + 1] << 8) | (p[i + 2] << 16)
                rel = (rel - addr) & 0xFFFFFFFF
                if rel & 0x800000:
                    p[i + 3] = (~p[i + 3]) & 0xFF
                p[i] = rel & 0xFF
                p[i + 1] = (rel >> 8) & 0xFF
                p[i + 2] = (rel >> 16) & 0xFF
            i += 4
        return p

    def feed(self, b):
        self.buf += b
        out = bytearray()
        while len(self.buf) >= self.BLOCK:
            blk = self.buf[:self.BLOCK]
            del self.buf[:self.BLOCK]
            out += self._transform(blk)
            self.addr = (self.addr + self.BLOCK) & 0xFFFFFFFF
        return bytes(out)

    def flush(self):
        if not self.buf:
            return b''
        blk = self._transform(self.buf)
        self.buf = bytearray()
        return bytes(blk)


# --------------------------------------------------------------------------
# CLI
# --------------------------------------------------------------------------
def rel_path(dest):
    p = dest
    if p.startswith('{app}\\'):
        p = p[6:]
    return p.replace('\\', os.sep)


def fmt_mb(n):
    return '%.1f MB' % (n / 1e6)


def cmd_info(inst, args):
    print('Installer   : %s' % inst.exe_path)
    print('App name    : %s' % inst.app_name)
    print('Format      : Inno Setup 6.1 (unicode), external slices')
    print('Data in exe : %s' % ('no' if inst.offset1 == 0 else 'yes'))
    print('Locations   : %d   File entries: %d' % (len(inst.locations), len(inst.files)))
    total = sum(l[4] for l in inst.locations)
    print('Unpacked    : %s (all components)' % fmt_mb(total))
    sel = inst.select(args.all, args.font)
    print('Selected    : %d files, %s (%s)' % (
        len(sel), fmt_mb(sum(inst.locations[f['location']][4] for f in sel)),
        'all' if args.all else 'profile opengothic, font=' + args.font))
    comps = {}
    for f in inst.files:
        c = f['components'] or '(none)'
        comps.setdefault(c, [0, 0])
        comps[c][0] += 1
        comps[c][1] += inst.locations[f['location']][4]
    print('Components  :')
    for c, (n, s) in sorted(comps.items()):
        print('   %-10s %5d files %10s' % (c, n, fmt_mb(s)))
    print('Slices (.bin) in %s:' % inst.bin_dir)
    for i in range(inst.slice_count):
        print('   %d: %-40s %s' % (i + 1, os.path.basename(inst.slices[i] or '-'),
                                  inst.check_slice(i)))


def cmd_list(inst, args):
    for f in inst.select(args.all, args.font):
        l = inst.locations[f['location']]
        flags = struct.unpack('<H', l[10])[0]
        kind = ('lzma' if flags & FLAG_COMPRESSED else 'stored') + \
               ('+x86' if flags & FLAG_CALLOPT else '')
        sl = '%d' % (l[0] + 1) if l[0] == l[1] else '%d-%d' % (l[0] + 1, l[1] + 1)
        print('%-9s bin%-4s %-10s %10s  %s' % (f['components'] or '-', sl, kind,
                                              fmt_mb(l[4]), rel_path(f['dest'])))


def run_files(inst, files, outdir, max_bytes):
    ok = bad = skipped = 0
    t0 = time.time()
    total = 0
    for n, f in enumerate(files, 1):
        loc = inst.locations[f['location']]
        name = rel_path(f['dest'])
        if max_bytes is not None and loc[4] > max_bytes:
            print('[%d/%d] SKIP (>%s) %s' % (n, len(files), fmt_mb(max_bytes), name))
            skipped += 1
            continue
        out_f = None
        tmp = None
        if outdir:
            dst = os.path.join(outdir, name)
            os.makedirs(os.path.dirname(dst), exist_ok=True)
            tmp = dst + '.part'
            out_f = open(tmp, 'wb')
            sink = out_f.write
        else:
            sink = lambda b: None
        t = time.time()
        try:
            r = inst.decode(f['location'], sink)
        except (UnpackError, lzma.LZMAError, OSError) as e:
            print('[%d/%d] FAIL %s: %s' % (n, len(files), name, e))
            bad += 1
            if out_f:
                out_f.close()
                os.remove(tmp)
            continue
        if out_f:
            out_f.close()
            if r['sha1_ok']:
                os.replace(tmp, dst)
            else:
                os.replace(tmp, dst + '.badsha1')
        dt = time.time() - t
        total += r['size']
        status = 'OK  ' if r['sha1_ok'] else 'SHA1-FAIL'
        if r['sha1_ok']:
            ok += 1
        else:
            bad += 1
        print('[%d/%d] %s %-6s%s %9s %5.1fs  %s' % (
            n, len(files), status, 'lzma' if r['compressed'] else 'stored',
            '+x86' if r['callopt'] else '    ', fmt_mb(r['size']), dt, name))
        sys.stdout.flush()
    dt = time.time() - t0
    print('\nResult: %d OK, %d failed, %d skipped; %s in %.0fs (%.1f MB/s)' % (
        ok, bad, skipped, fmt_mb(total), dt, total / 1e6 / max(dt, 0.001)))
    return 0 if bad == 0 else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('command', choices=['info', 'list', 'test', 'extract'])
    ap.add_argument('exe', help='NewBalanceMod.exe')
    ap.add_argument('outdir', nargs='?', help='output directory (extract)')
    ap.add_argument('--bin-dir', help='directory with the *.bin slices (default: next to exe)')
    ap.add_argument('--all', action='store_true', help='all files, not only what OpenGothic needs')
    ap.add_argument('--font', choices=sorted(FONT_COMPONENTS), default='original',
                    help='font package to take (installer offers one of three)')
    ap.add_argument('--max-mb', type=float, help='test: skip files larger than this')
    ap.add_argument('--only', help='regex filter on destination path')
    args = ap.parse_args()

    try:
        inst = Installer(args.exe, args.bin_dir)
    except UnpackError as e:
        print('error:', e)
        return 2
    if args.command == 'info':
        cmd_info(inst, args)
        return 0
    if args.command == 'list':
        cmd_list(inst, args)
        return 0
    files = inst.select(args.all, args.font)
    if args.only:
        rx = re.compile(args.only, re.I)
        files = [f for f in files if rx.search(f['dest'])]
    missing = [i + 1 for i in range(inst.slice_count) if not inst.slices[i]]
    if missing:
        print('warning: missing slices %s - files stored there will fail' % missing)
    if args.command == 'test':
        mb = None if args.max_mb is None else int(args.max_mb * 1e6)
        return run_files(inst, files, None, mb)
    if not args.outdir:
        ap.error('extract needs OUTDIR')
    return run_files(inst, files, args.outdir, None)


if __name__ == '__main__':
    sys.exit(main())
