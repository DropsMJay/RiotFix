#!/bin/sh
# Builds RiotFix with MinGW-w64 (i686). Output: Build/dinput8.dll and Build/RiotFix.asi (same file), and the
# launcher, Build/RiotFixLauncher.exe (see Docs/Launcher.md).
# Pass "debug" to keep symbols (used to check hook calling conventions with objdump).
set -e
cd "$(dirname "$0")"
mkdir -p Build
Strip=-s
[ "$1" = "debug" ] && Strip=
# The build stamp goes into the version string, so two builds of one version can be told apart. It is written in
# the time zone the project is worked in, with the offset shown, so it lines up with a tester's own clock and
# with the times in RiotFix.log. Override with RiotFixTimeZone when building elsewhere.
Stamp=$(TZ=${RiotFixTimeZone:-America/Sao_Paulo} date "+%Y-%m-%d %H:%M %z")
# The game is 32-bit, so the compiler has to target i686 - and that is asked of it rather than assumed from its
# name, because a 64-bit gcc builds a DLL the game simply will not load, with nothing anywhere saying why. The
# candidates are the cross-prefixed name first (MSYS2, Linux) and then a plain gcc (a standalone WinLibs build,
# where it is the only compiler in the folder). CC overrides the search.
Compiler=
for Candidate in ${CC:-i686-w64-mingw32-gcc gcc}; do
    command -v "$Candidate" >/dev/null 2>&1 || continue
    case $("$Candidate" -dumpmachine 2>/dev/null) in i686-*) Compiler=$Candidate; break;; esac
done
if [ -z "$Compiler" ]; then
    echo "Build.sh: found no compiler that targets i686 (tried: ${CC:-i686-w64-mingw32-gcc gcc})." >&2
    echo "  The game is 32-bit. A compiler whose -dumpmachine answers x86_64 cannot build this." >&2
    echo "  MSYS2 has dropped its 32-bit environment; winlibs.com has a standalone i686 build - unzip it" >&2
    echo "  and put its bin folder on the PATH, or point CC straight at the compiler." >&2
    exit 1
fi
Sources="Source/RiotFix.c Source/RiotCore.c Source/RiotMemory.c Source/RiotRendering.c Source/RiotShader.c Source/RiotSystem.c Source/RiotDisplay.c Source/RiotAccessibility.c Source/RiotAudio.c Source/RiotSdl.c Source/RiotInput.c Source/RiotPad.c Source/RiotTexture.c Source/RiotTextureFormat.c Source/RiotModel.c Source/RiotDevice.c Source/RiotSettings.c Source/RiotAimAssist.c Source/RiotFog.c Source/RiotAntiAlias.c Source/RiotVertexShader.c Source/RiotLightTrace.c Source/RiotPixelLight.c Source/RiotLightShader.c Source/RiotFlashlightShadow.c Source/RiotPixelShaderData.c Source/RiotButtons.c Source/RiotButtonAtlas.c Source/RiotDiagnostics.c"
# The C sources are compiled as C by the C compiler, one object each, then everything is linked.
mkdir -p Build/obj
CObjects=
for Source in $Sources; do
    Object=Build/obj/$(basename "${Source%.c}").o
    "$Compiler" -O2 -Wall -Wextra -DRiotFixBuild="\"$Stamp\"" -c "$Source" -o "$Object"
    CObjects="$CObjects $Object"
done
"$Compiler" -shared $Strip -static-libgcc -o Build/dinput8.dll $CObjects Source/dinput8.def -lole32 -luuid
cp Build/dinput8.dll Build/RiotFix.asi

# The launcher is a separate program, built from its own folder. It is 32-bit like the game, so that it can tell
# 32-bit Windows from 64-bit and read the game's executable the way the game is read. Its manifest (the look of the
# controls, and sharp drawing on a scaled display) is a resource made by windres, which sits beside the compiler.
LauncherSources="Launcher/Launcher.c Launcher/LauncherGame.c Launcher/LauncherIni.c Launcher/LauncherOptions.c Launcher/LauncherDisplay.c Launcher/LauncherNames.c"
LauncherObjects=
for Source in $LauncherSources; do
    Object=Build/obj/$(basename "${Source%.c}").o
    "$Compiler" -O2 -Wall -Wextra -municode -DUNICODE -D_UNICODE -c "$Source" -o "$Object"
    LauncherObjects="$LauncherObjects $Object"
done
Windres=${Compiler%gcc}windres
if command -v "$Windres" >/dev/null 2>&1; then
    "$Windres" -O coff -I Launcher -i Launcher/Launcher.rc -o Build/obj/LauncherResource.o
    LauncherObjects="$LauncherObjects Build/obj/LauncherResource.o"
else
    echo "Build.sh: $Windres was not found, so the launcher is built without its manifest (older look, blurry on a scaled display)." >&2
fi
"$Compiler" -mwindows -municode $Strip -static-libgcc -o Build/RiotFixLauncher.exe $LauncherObjects -lcomctl32 -lcomdlg32 -luxtheme -lshell32 -luser32 -lgdi32
echo "Built RiotFix $Stamp with $Compiler  -->  Build/dinput8.dll, Build/RiotFix.asi and Build/RiotFixLauncher.exe"
