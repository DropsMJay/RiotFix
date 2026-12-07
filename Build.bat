@echo off
rem Builds RiotFix with MinGW-w64 (i686), the Windows twin of Build.sh.
rem Output: Build\dinput8.dll and Build\RiotFix.asi (the same file under two names), and the launcher,
rem Build\RiotFixLauncher.exe (see Docs\Launcher.md).
rem Pass "debug" to keep the symbols (used to check hook calling conventions with objdump).
setlocal enabledelayedexpansion
cd /d "%~dp0"
if not exist Build mkdir Build

set "Strip=-s"
if /i "%~1"=="debug" set "Strip="

rem The build stamp goes into the version string, so two builds of one version can be told apart. The shell
rem script takes it from `date`; here PowerShell gives the same shape, local time with the offset after it.
for /f "delims=" %%S in ('powershell -NoProfile -Command "(Get-Date -Format 'yyyy-MM-dd HH:mm ') + (Get-Date -Format 'zzz').Replace(':','')"') do set "Stamp=%%S"
if not defined Stamp set "Stamp=unknown"

rem The game is 32-bit, so the compiler has to target i686 - and that is asked of it rather than assumed from
rem its name, because a 64-bit gcc builds a DLL the game simply will not load, with nothing anywhere saying
rem why. The cross-prefixed name comes first, then a plain gcc (a standalone WinLibs build, where it is the
rem only compiler in the folder). Set CC to point straight at one and the search is skipped.
set "Compiler="
for %%C in (%CC% i686-w64-mingw32-gcc gcc) do (
    if not defined Compiler (
        for /f "delims=" %%M in ('%%C -dumpmachine 2^>nul') do (
            echo.%%M| findstr /b /c:"i686-" >nul && set "Compiler=%%C"
        )
    )
)

if not defined Compiler (
    echo.
    echo Found no compiler that targets i686 ^(tried: %CC% i686-w64-mingw32-gcc gcc^).
    echo The game is 32-bit. A compiler whose -dumpmachine answers x86_64 cannot build this.
    echo.
    echo MSYS2 has dropped its 32-bit environment. winlibs.com has a standalone i686 build:
    echo unzip it and add its bin folder to the PATH, or set CC to the compiler itself.
    echo.
    exit /b 1
)

set "Sources=Source\RiotFix.c Source\RiotCore.c Source\RiotMemory.c Source\RiotRendering.c Source\RiotShader.c Source\RiotSystem.c Source\RiotDisplay.c Source\RiotAccessibility.c Source\RiotAudio.c Source\RiotSdl.c Source\RiotInput.c Source\RiotPad.c Source\RiotTexture.c Source\RiotTextureFormat.c Source\RiotModel.c Source\RiotDevice.c Source\RiotSettings.c Source\RiotAimAssist.c Source\RiotFog.c Source\RiotAntiAlias.c Source\RiotVertexShader.c Source\RiotLightTrace.c Source\RiotPixelLight.c Source\RiotLightShader.c Source\RiotFlashlightShadow.c Source\RiotPixelShaderData.c Source\RiotButtons.c Source\RiotButtonAtlas.c Source\RiotDiagnostics.c"

rem The C sources are compiled as C by the C compiler, one object each, then everything is linked.
if not exist Build\obj mkdir Build\obj
set "CObjects="
for %%S in (%Sources%) do (
    %Compiler% -O2 -Wall -Wextra -DRiotFixBuild="\"%Stamp%\"" -c "%%S" -o "Build\obj\%%~nS.o"
    if errorlevel 1 goto Failed
    set "CObjects=!CObjects! Build\obj\%%~nS.o"
)
%Compiler% -shared %Strip% -static-libgcc -o Build\dinput8.dll !CObjects! Source\dinput8.def -lole32 -luuid
if errorlevel 1 goto Failed

copy /y Build\dinput8.dll Build\RiotFix.asi >nul

rem The launcher is a separate program, built from its own folder (the shell script says why it is 32-bit). Its
rem manifest is a resource made by windres, which sits beside the compiler.
set "LauncherSources=Launcher\Launcher.c Launcher\LauncherGame.c Launcher\LauncherIni.c Launcher\LauncherOptions.c Launcher\LauncherDisplay.c Launcher\LauncherNames.c"
set "LauncherObjects="
for %%S in (%LauncherSources%) do (
    %Compiler% -O2 -Wall -Wextra -municode -DUNICODE -D_UNICODE -c "%%S" -o "Build\obj\%%~nS.o"
    if errorlevel 1 goto Failed
    set "LauncherObjects=!LauncherObjects! Build\obj\%%~nS.o"
)
set "Windres=%Compiler:gcc=windres%"
where "%Windres%" >nul 2>&1
if errorlevel 1 (
    echo Build.bat: %Windres% was not found, so the launcher is built without its manifest.
) else (
    %Windres% -O coff -I Launcher -i Launcher\Launcher.rc -o Build\obj\LauncherResource.o
    if errorlevel 1 goto Failed
    set "LauncherObjects=!LauncherObjects! Build\obj\LauncherResource.o"
)
%Compiler% -mwindows -municode %Strip% -static-libgcc -o Build\RiotFixLauncher.exe !LauncherObjects! -lcomctl32 -lcomdlg32 -luxtheme -lshell32 -luser32 -lgdi32
if errorlevel 1 goto Failed
echo Built RiotFix %Stamp% with %Compiler%  --^>  Build\dinput8.dll, Build\RiotFix.asi and Build\RiotFixLauncher.exe
endlocal
exit /b 0

:Failed
echo.
echo The build FAILED. Nothing in Build\ was replaced.
endlocal
exit /b 1
