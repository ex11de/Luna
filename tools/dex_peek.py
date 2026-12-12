#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Мини-разборщик dex: ищет классы и печатает вызовы/строки/поля в методах.
Свой разбор, без baksmali. Запуск:
  python3 tools/dex_peek.py classes.dex classes2.dex ... --class Lcom/foo/Bar;
  python3 tools/dex_peek.py classes*.dex --find zihao        # какие классы содержат подстроку
  python3 tools/dex_peek.py classes*.dex --strings loadLibrary
"""
import struct
import sys

# ширина инструкции в 16-битных словах по опкоду
W = [1] * 256
def _set(a, b, w):
    for i in range(a, b + 1): W[i] = w
_set(0x02, 0x02, 2); _set(0x03, 0x03, 3); _set(0x05, 0x05, 2); _set(0x06, 0x06, 3); _set(0x08, 0x08, 2); _set(0x09, 0x09, 3)
_set(0x13, 0x13, 2); _set(0x14, 0x14, 3); _set(0x15, 0x15, 2); _set(0x16, 0x16, 2); _set(0x17, 0x17, 3); _set(0x18, 0x18, 5)
_set(0x19, 0x19, 2); _set(0x1a, 0x1a, 2); _set(0x1b, 0x1b, 3); _set(0x1c, 0x1c, 2); _set(0x1f, 0x20, 2); _set(0x22, 0x23, 2)
_set(0x24, 0x26, 3); _set(0x29, 0x29, 2); _set(0x2a, 0x2c, 3); _set(0x2d, 0x31, 2); _set(0x32, 0x3d, 2); _set(0x44, 0x51, 2)
_set(0x52, 0x6d, 2); _set(0x6e, 0x72, 3); _set(0x74, 0x78, 3); _set(0x90, 0xaf, 2); _set(0xd0, 0xe2, 2)
_set(0xfa, 0xfb, 4); _set(0xfc, 0xfd, 3); _set(0xfe, 0xff, 2)
INVOKE = {0x6e: 'virtual', 0x6f: 'super', 0x70: 'direct', 0x71: 'static', 0x72: 'interface',
          0x74: 'virtual/r', 0x75: 'super/r', 0x76: 'direct/r', 0x77: 'static/r', 0x78: 'interface/r'}
SGET = {0x60: 'sget', 0x61: 'sget-wide', 0x62: 'sget-object', 0x63: 'sget-boolean', 0x64: 'sget-byte', 0x65: 'sget-char',
        0x66: 'sget-short', 0x67: 'sput', 0x68: 'sput-wide', 0x69: 'sput-object', 0x6a: 'sput-boolean', 0x6b: 'sput-byte',
        0x6c: 'sput-char', 0x6d: 'sput-short'}


def uleb(d, p):
    r = s = 0
    while True:
        b = d[p]; p += 1
        r |= (b & 0x7f) << s; s += 7
        if not b & 0x80: return r, p


class Dex:
    def __init__(self, path):
        self.path = path
        d = self.d = open(path, 'rb').read()
        (self.nstr, self.stro) = struct.unpack_from('<II', d, 56)
        (self.ntype, self.typo) = struct.unpack_from('<II', d, 64)
        (self.nproto, self.protoo) = struct.unpack_from('<II', d, 72)
        (self.nfield, self.fieldo) = struct.unpack_from('<II', d, 80)
        (self.nmeth, self.metho) = struct.unpack_from('<II', d, 88)
        (self.ncls, self.clso) = struct.unpack_from('<II', d, 96)
        self._s = {}

    def string(self, i):
        if i in self._s: return self._s[i]
        off, = struct.unpack_from('<I', self.d, self.stro + 4 * i)
        _, p = uleb(self.d, off)
        e = self.d.index(b'\0', p)
        s = self.d[p:e].decode('utf-8', 'replace')
        self._s[i] = s
        return s

    def type(self, i):
        sid, = struct.unpack_from('<I', self.d, self.typo + 4 * i)
        return self.string(sid)

    def proto(self, i):
        shorty, ret, params = struct.unpack_from('<III', self.d, self.protoo + 12 * i)
        ps = []
        if params:
            n, = struct.unpack_from('<I', self.d, params)
            ps = [self.type(struct.unpack_from('<H', self.d, params + 4 + 2 * k)[0]) for k in range(n)]
        return '(' + ''.join(ps) + ')' + self.type(ret)

    def method(self, i):
        c, p, n = struct.unpack_from('<HHI', self.d, self.metho + 8 * i)
        return '%s->%s%s' % (self.type(c), self.string(n), self.proto(p))

    def field(self, i):
        c, t, n = struct.unpack_from('<HHI', self.d, self.fieldo + 8 * i)
        return '%s->%s:%s' % (self.type(c), self.string(n), self.type(t))

    def classes(self):
        for i in range(self.ncls):
            ci, flags, sup, ifs, src, ann, data, sv = struct.unpack_from('<IIIIIIII', self.d, self.clso + 32 * i)
            yield self.type(ci), flags, (self.type(sup) if sup != 0xffffffff else None), data

    def class_methods(self, data):
        """[(method_idx, access, code_off)]"""
        if not data: return []
        d = self.d
        sf, p = uleb(d, data); inf, p = uleb(d, p); dm, p = uleb(d, p); vm, p = uleb(d, p)
        for _ in range(sf + inf):
            _, p = uleb(d, p); _, p = uleb(d, p)
        out = []
        for count in (dm, vm):
            idx = 0
            for _ in range(count):
                diff, p = uleb(d, p); acc, p = uleb(d, p); code, p = uleb(d, p)
                idx += diff
                out.append((idx, acc, code))
        return out

    def disasm(self, code_off):
        """Список интересных строк: invoke, const-string, sget/sput, new-instance, const-class."""
        d = self.d
        regs, ins, outs, tries, dbg, size = struct.unpack_from('<HHHHII', d, code_off)
        base = code_off + 16
        out = []
        i = 0
        while i < size:
            u, = struct.unpack_from('<H', d, base + 2 * i)
            op = u & 0xff
            if op == 0 and u != 0:
                if u == 0x0100: i += 4 + 2 * struct.unpack_from('<H', d, base + 2 * i + 2)[0]
                elif u == 0x0200: i += 2 + 4 * struct.unpack_from('<H', d, base + 2 * i + 2)[0]
                else:
                    n, wd = struct.unpack_from('<HH', d, base + 2 * i + 2)[0], struct.unpack_from('<H', d, base + 2 * i + 2)[0]
                    sz = struct.unpack_from('<I', d, base + 2 * i + 4)[0]
                    wdt = struct.unpack_from('<H', d, base + 2 * i + 2)[0]
                    i += 4 + (sz * wdt + 1) // 2
                continue
            arg = struct.unpack_from('<H', d, base + 2 * i + 2)[0] if W[op] > 1 else 0
            if op in INVOKE: out.append('invoke-%s %s' % (INVOKE[op], self.method(arg)))
            elif op == 0x1a: out.append('const-string "%s"' % self.string(arg))
            elif op == 0x1b: out.append('const-string "%s"' % self.string(struct.unpack_from('<I', d, base + 2 * i + 2)[0]))
            elif op in SGET: out.append('%s %s' % (SGET[op], self.field(arg)))
            elif op == 0x22: out.append('new-instance %s' % self.type(arg))
            elif op == 0x1c: out.append('const-class %s' % self.type(arg))
            i += W[op]
        return out


def main():
    a = sys.argv[1:]
    files = [x for x in a if x.endswith('.dex')]
    dexes = [Dex(f) for f in files]
    if '--find' in a:
        needle = a[a.index('--find') + 1]
        for dx in dexes:
            for name, fl, sup, data in dx.classes():
                if needle in name: print('%s  %s  extends %s' % (dx.path.split('/')[-1], name, sup))
    elif '--strings' in a:
        needle = a[a.index('--strings') + 1]
        for dx in dexes:
            for i in range(dx.nstr):
                s = dx.string(i)
                if needle in s: print(dx.path.split('/')[-1], repr(s[:160]))
    elif '--class' in a:
        want = a[a.index('--class') + 1]
        for dx in dexes:
            for name, fl, sup, data in dx.classes():
                if name != want: continue
                print('== %s in %s, extends %s' % (name, dx.path.split('/')[-1], sup))
                for idx, acc, code in dx.class_methods(data):
                    print('  method %s  (access 0x%x%s)' % (dx.method(idx), acc, '' if code else ', no code'))
                    if code:
                        for line in dx.disasm(code): print('      ' + line)


if __name__ == '__main__':
    main()
