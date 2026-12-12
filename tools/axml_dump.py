#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Читает бинарный AndroidManifest.xml (AXML) и печатает его как обычный XML.
Свой разбор, без aapt: нужен как образец для патчера манифеста.
Запуск: python3 tools/axml_dump.py AndroidManifest.xml"""
import struct
import sys

RES_XML, RES_STRING_POOL, RES_XML_RESOURCE_MAP = 0x0003, 0x0001, 0x0180
START_NS, END_NS, START_EL, END_EL, CDATA = 0x0100, 0x0101, 0x0102, 0x0103, 0x0104
UTF8_FLAG = 1 << 8

ANDROID_ATTRS = {  # resource id -> name (нужное нам)
    0x01010003: 'name', 0x0101000f: 'debuggable', 0x01010280: 'allowBackup', 0x0101021b: 'versionCode',
    0x0101021c: 'versionName', 0x0101020c: 'minSdkVersion', 0x01010270: 'targetSdkVersion',
    0x0101057a: 'appComponentFactory', 0x010104ea: 'usesCleartextTraffic', 0x01010004: 'exported',
    0x01010010: 'exported', 0x010104d3: 'extractNativeLibs', 0x01010024: 'value', 0x01010025: 'resource',
}


def read_pool(d, off):
    typ, hsize, size = struct.unpack_from('<HHI', d, off)
    count, style_count, flags, strings_start, styles_start = struct.unpack_from('<IIIII', d, off + 8)
    offs = struct.unpack_from('<%dI' % count, d, off + hsize)
    base = off + strings_start
    out = []
    for o in offs:
        p = base + o
        if flags & UTF8_FLAG:
            n = d[p]; p += 1
            if n & 0x80: n = ((n & 0x7f) << 8) | d[p]; p += 1
            u = d[p]; p += 1
            if u & 0x80: u = ((u & 0x7f) << 8) | d[p]; p += 1
            out.append(d[p:p + u].decode('utf-8', 'replace'))
        else:
            n = struct.unpack_from('<H', d, p)[0]; p += 2
            if n & 0x8000: n = ((n & 0x7fff) << 16) | struct.unpack_from('<H', d, p)[0]; p += 2
            out.append(d[p:p + n * 2].decode('utf-16le', 'replace'))
    return out, flags, size


def parse(path):
    d = open(path, 'rb').read()
    typ, hsize, total = struct.unpack_from('<HHI', d, 0)
    assert typ == RES_XML, 'не AXML'
    off = hsize
    strings, resmap, events = [], [], []
    info = {}
    while off < len(d):
        typ, hs, size = struct.unpack_from('<HHI', d, off)
        if typ == RES_STRING_POOL:
            strings, flags, _ = read_pool(d, off)
            info['utf8'] = bool(flags & UTF8_FLAG)
        elif typ == RES_XML_RESOURCE_MAP:
            resmap = list(struct.unpack_from('<%dI' % ((size - hs) // 4), d, off + hs))
        elif typ == START_EL:
            line, comment, ns, name, attr_start, attr_size, count, idi, ci, si = struct.unpack_from('<IIiiHHHHHH', d, off + 8)
            attrs = []
            for i in range(count):
                a_ns, a_name, a_raw, a_size, a_res0, a_type, a_data = struct.unpack_from('<iiiHBBI', d, off + hs + attr_start - 0 + i * attr_size - (hs - 16) * 0)
                attrs.append((a_ns, a_name, a_raw, a_type, a_data))
            events.append(('start', ns, name, attrs))
        elif typ == END_EL:
            events.append(('end', *struct.unpack_from('<ii', d, off + 16)))
        off += size
    return strings, resmap, events, info


def val(strings, raw, t, data):
    if raw != -1 and raw < len(strings): return strings[raw]
    if t == 0x12: return 'true' if data else 'false'
    if t == 0x10: return str(struct.unpack('<i', struct.pack('<I', data))[0])
    if t == 0x11: return hex(data)
    if t == 0x01: return '@0x%08x' % data
    if t == 0x03 and data < len(strings): return strings[data]
    return 'type%x:%d' % (t, data)


def main():
    strings, resmap, events, info = parse(sys.argv[1])
    depth = 0
    for e in events:
        if e[0] == 'start':
            _, ns, name, attrs = e
            parts = []
            for a_ns, a_name, a_raw, a_t, a_d in attrs:
                rid = resmap[a_name] if a_name < len(resmap) else 0
                nm = strings[a_name]
                prefix = 'android:' if a_ns != -1 else ''
                parts.append('%s%s="%s"' % (prefix, nm, val(strings, a_raw, a_t, a_d)))
            print('  ' * depth + '<' + strings[name] + (' ' + ' '.join(parts) if parts else '') + '>')
            depth += 1
        else:
            depth -= 1
    print('\n# строк в пуле: %d, utf8: %s, записей карты ресурсов: %d' % (len(strings), info.get('utf8'), len(resmap)), file=sys.stderr)


if __name__ == '__main__':
    main()
