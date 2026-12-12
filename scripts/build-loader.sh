#!/bin/sh
# Собирает загрузчик из smali в dex и проверяет результат обратной разборкой.
# Нужно: smali и baksmali (apt install smali). Готовый dex хранится в репозитории.
set -eu
cd "$(dirname "$0")/.."
OUT=experimental/patch-flow/loader.dex
smali assemble --api 29 -o "$OUT" experimental/patch-flow/LumenFactory.smali
# обратная разборка: класс, родитель и вызов loadLibrary должны быть на месте
TMP=$(mktemp -d)
baksmali disassemble -o "$TMP" "$OUT"
grep -q '^.super Landroidx/core/app/CoreComponentFactory;' "$TMP/org/lumen/loader/LumenFactory.smali"
grep -q 'Ljava/lang/System;->loadLibrary' "$TMP/org/lumen/loader/LumenFactory.smali"
rm -rf "$TMP"
ls -l "$OUT"
