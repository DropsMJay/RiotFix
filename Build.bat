@echo off
rem Builds RiotFix with MinGW-w64 (i686), the Windows twin of Build.sh.
rem Output: Build\dinput8.dll and Build\RiotFix.asi (the same file under two names).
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

set "Sources=Source\RiotFix.c Source\RiotCore.c Source\RiotMemory.c Source\RiotRendering.c Source\RiotShader.c Source\RiotSystem.c Source\RiotDisplay.c Source\RiotAccessibility.c Source\RiotWindow.c Source\RiotAudio.c Source\RiotSdl.c Source\RiotInput.c Source\RiotPad.c Source\RiotTiming.c Source\RiotTexture.c Source\RiotTextureFormat.c Source\RiotDevice.c Source\RiotFiles.c Source\RiotTrap.c Source\RiotSettings.c Source\RiotAimAssist.c Source\RiotButtons.c Source\RiotButtonAtlas.c Source\RiotDiagnostics.c"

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
echo Built RiotFix %Stamp% with %Compiler%  --^>  Build\dinput8.dll and Build\RiotFix.asi
endlocal
exit /b 0

:Failed
echo.
echo The build FAILED. Nothing in Build\ was replaced.
endlocal
exit /b 1
