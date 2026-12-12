#!/bin/sh
# Launcher rules on a plain JVM: the accepted Minecraft version and how packs are received/stored.
# Also compiles ALL app Java against the real android.jar when ANDROID_JAR points to it (API 35).
# Needs: a JDK (javac). Optional: ANDROID_JAR=/path/to/android.jar
set -eu
cd "$(dirname "$0")/.."
OUT=${LUMEN_BUILD_DIR:-build/launcher}
rm -rf "$OUT" && mkdir -p "$OUT/classes" "$OUT/all"
L=app/src/main/java/org/lumen/client/launcher
javac -encoding UTF-8 -Xlint:all -Werror -d "$OUT/classes" \
  $L/GameVersion.java $L/PackInbox.java $L/I18n.java $L/Palette.java $L/Stats.java tools/launcher_host_test/LauncherLogicTest.java
LC_ALL=C.UTF-8 java -ea -Dfile.encoding=UTF-8 -cp "$OUT/classes" org.lumen.client.launcher.LauncherLogicTest
if [ -n "${ANDROID_JAR:-}" ]; then
  javac -encoding UTF-8 --release 17 -nowarn -cp "$ANDROID_JAR" -d "$OUT/all" \
    $(find app/src/main/java app/src/debug/java -name '*.java')
  echo "all app Java compiles against $ANDROID_JAR"
fi
