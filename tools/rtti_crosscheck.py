#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Независимая сверка tools/rtti_probe: свой разбор ELF и релокаций на Python.

Не использует код из core/. Идея: в файле нет «живых» указателей, их задают релокации.
  имя класса  -> слот typeinfo с R_AARCH64_RELATIVE (addend = адрес строки имени)
  typeinfo    -> слот vtable с RELATIVE (addend = адрес typeinfo), перед ним offset_to_top
  функции     -> подряд идущие слоты с RELATIVE в кодовый сегмент или импортом

Запуск:  python3 tools/rtti_crosscheck.py libminecraftpe.so ClientInstance LocalPlayer ...
(имена без префикса длины: он считается сам; probe ожидается в /tmp/rtti_probe)
"""
import mmap
import re
import struct
import subprocess
import sys

R_RELATIVE, R_ABS64, R_GLOB_DAT, R_JUMP_SLOT = 1027, 257, 1025, 1026
PT_LOAD, PT_DYNAMIC, PF_X = 1, 2, 1
DT_NULL, DT_RELA, DT_RELASZ = 0, 7, 8


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    path, names = sys.argv[1], sys.argv[2:]
    f = open(path, 'rb')
    m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
    assert m[:4] == b'\x7fELF' and m[4] == 2, 'не 64-битный ELF'
    phoff, = struct.unpack_from('<Q', m, 32)
    phentsize, phnum = struct.unpack_from('<HH', m, 54)
    loads, dyn = [], None
    for i in range(phnum):
        t, fl, off, va, pa, fs, ms, al = struct.unpack_from('<IIQQQQQQ', m, phoff + i * phentsize)
        if t == PT_LOAD:
            loads.append((va, va + ms, off, fs, fl))
        elif t == PT_DYNAMIC:
            dyn = (off, fs)

    def v2o(va):  # адрес в памяти -> смещение в файле (None если .bss или вне файла)
        for lo, hi, off, fs, _ in loads:
            if lo <= va < hi and va - lo < fs:
                return off + va - lo
        return None

    def in_code(va):
        return any(lo <= va < hi and fl & PF_X for lo, hi, _, _, fl in loads)

    rela = relasz = 0
    off, size = dyn
    for i in range(0, size, 16):
        tag, val = struct.unpack_from('<qQ', m, off + i)
        if tag == DT_NULL:
            break
        if tag == DT_RELA:
            rela = val
        elif tag == DT_RELASZ:
            relasz = val
    ro = v2o(rela)
    print(f'.rela.dyn: {relasz // 24} записей')
    # slot -> ('rel', addend) | ('imp', sym)
    relocs = {}
    by_addend = {}  # addend -> [slot]
    for r_off, info, add in struct.iter_unpack('<QQq', m[ro:ro + relasz]):
        typ, sym = info & 0xffffffff, info >> 32
        if typ == R_RELATIVE:
            relocs[r_off] = ('rel', add)
            by_addend.setdefault(add, []).append(r_off)
        elif sym and typ in (R_ABS64, R_GLOB_DAT, R_JUMP_SLOT):
            relocs[r_off] = ('imp', sym)
    print(f'RELATIVE: {sum(1 for v in relocs.values() if v[0] == "rel")}, импорты: '
          f'{sum(1 for v in relocs.values() if v[0] == "imp")}')

    def is_func(slot):
        r = relocs.get(slot)
        return bool(r) and (r[0] == 'imp' or in_code(r[1]))

    expected = {}
    for n in names:
        abi = f'{len(n)}{n}'
        needle = b'\0' + abi.encode() + b'\0'
        ti = None
        pos = 0
        while ti is None:
            i = m.find(needle, pos)
            if i < 0:
                break
            pos = i + 1
            # смещение в файле -> адрес: ищем PT_LOAD, куда попала строка
            for lo, hi, off, fs, _ in loads:
                if off <= i + 1 < off + fs:
                    name_va = lo + (i + 1 - off)
                    for slot in by_addend.get(name_va, []):
                        ti = slot - 8
                        break
                    break
        if ti is None:
            expected[abi] = None
            continue
        vts = []
        for slot in by_addend.get(ti, []):
            top = slot - 8
            if top in relocs:  # перед слотом указатель, а не offset_to_top: это поле base_type другого typeinfo
                continue
            o = v2o(top)
            if o is None:
                continue
            otop, = struct.unpack_from('<q', m, o)
            if abs(otop) > 0x10000 or not is_func(slot + 8):
                continue
            cnt = 0
            while cnt < 4096 and is_func(slot + 8 + cnt * 8):
                cnt += 1
            vts.append((otop != 0, slot + 8, otop, cnt))
        vts.sort(key=lambda t: t[0])  # основная таблица (offset_to_top == 0) первой
        expected[abi] = (ti, vts)

    out = subprocess.run(['/tmp/rtti_probe', path] + list(expected), capture_output=True, text=True, check=True).stdout
    probe = {}
    for line in out.splitlines():
        t = line.split()
        if len(t) >= 2 and re.match(r'^\d+\w+$', t[0]):
            probe[t[0]] = t[1:]
    bad = 0
    print(f'\n{"класс":<24}{"typeinfo":<12}{"vtable":<8}{"основная":<12}{"функций":<8}результат')
    for abi, exp in expected.items():
        got = probe.get(abi)
        if exp is None:
            ok = got == ['NOT', 'FOUND']
            print(f'{abi:<24}{"нет":<12}{"-":<8}{"-":<12}{"-":<8}{"совпало" if ok else "РАСХОДИТСЯ " + str(got)}')
            bad += not ok
            continue
        ti, vts = exp
        want = [hex(ti), str(len(vts)), hex(vts[0][1]) if vts else '-', str(vts[0][3]) if vts else '-']
        ok = got == want
        bad += not ok
        print(f'{abi:<24}{want[0]:<12}{want[1]:<8}{want[2]:<12}{want[3]:<8}{"совпало" if ok else "РАСХОДИТСЯ: probe " + str(got)}')
    print(f'\nрасхождений: {bad}')
    sys.exit(1 if bad else 0)


main()
