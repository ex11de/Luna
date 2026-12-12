# SPDX-License-Identifier: AGPL-3.0-only
# Запускатель Lumen внутри Minecraft. Подставляется в манифест вместо
# androidx.core.app.CoreComponentFactory и наследуется от него, поэтому игра работает как раньше.
# Фабрика создаётся раньше любых классов игры; её статический блок грузит liblumen.so.
# Если библиотека не загрузилась, игра просто запускается без Lumen.
# Сборка: scripts/build-loader.sh (smali 2.x); готовый dex лежит в experimental/patch-flow/loader.dex.

.class public Lorg/lumen/loader/LumenFactory;
.super Landroidx/core/app/CoreComponentFactory;
.source "LumenFactory.smali"

.method static constructor <clinit>()V
    .registers 3

    :try_start
    const-string v0, "lumen"
    invoke-static {v0}, Ljava/lang/System;->loadLibrary(Ljava/lang/String;)V
    :try_end
    .catchall {:try_start .. :try_end} :catch

    return-void

    :catch
    move-exception v0
    const-string v1, "Lumen"
    const-string v2, "liblumen.so did not load, the game starts without Lumen"
    invoke-static {v1, v2, v0}, Landroid/util/Log;->w(Ljava/lang/String;Ljava/lang/String;Ljava/lang/Throwable;)I
    return-void
.end method

.method public constructor <init>()V
    .registers 1

    invoke-direct {p0}, Landroidx/core/app/CoreComponentFactory;-><init>()V
    return-void
.end method
