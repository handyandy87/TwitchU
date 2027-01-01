# The console's half of the app through devkitPPC's compiler with -fsyntax-only: every source that
# includes wut, the engine's seam or the engine's media layer. Nothing is linked and nothing runs,
# but the check needs the headers built by make engine.
# usage: sh syntax.sh   (DEVKITPRO defaults to /opt/devkitpro, DEPS_PREFIX to the engine's deps-wiiu)
set -e
cd "$(dirname "$0")"
DEVKITPRO=${DEVKITPRO:-/opt/devkitpro}
CXX="$DEVKITPRO/devkitPPC/bin/powerpc-eabi-g++"
ENGINE=${BISCOTTI:-../../webkit}
PORT=$ENGINE/port/Source/WebKitLegacy/wiiu
DEPS=${DEPS_PREFIX:-$ENGINE/build/deps-wiiu}
FLAGS="-std=gnu++20 -mcpu=750 -meabi -mhard-float -ffunction-sections -fdata-sections -O0 -Wall -Wextra -Werror \
 -D__WIIU__ -D__WUT__ -DAPP_NAME=\"TwitchU\" -DAPP_TITLE=\"TwitchU\" -DAPP_FOLDER=\"twitchu\" \
 -isystem $DEVKITPRO/wut/include -isystem $DEVKITPRO/portlibs/ppc/include -isystem $DEVKITPRO/portlibs/wiiu/include \
 -isystem $DEPS/include -isystem $DEPS/include/cairo -isystem $DEPS/include/freetype2 -Isrc -I$PORT -I$ENGINE/present -I$ENGINE/media -I$ENGINE/deps/compat"
[ -x "$CXX" ] || { echo "no $CXX"; exit 1; }
failed=0
for file in src/main.cpp src/EngineThread.cpp src/ConsoleLanguage.cpp src/Log.cpp src/BootJingle.cpp src/ChatScreen.cpp src/EmoteImages.cpp src/EmotePng.cpp src/EmoteJpeg.cpp; do
    if "$CXX" $FLAGS -fsyntax-only "$file" 2>"${TMPDIR:-/tmp}/twitchu-syntax.err"; then
        echo "ok   $file"
    else
        echo "FAIL $file"
        head -20 "${TMPDIR:-/tmp}/twitchu-syntax.err"
        failed=1
    fi
done
exit $failed
