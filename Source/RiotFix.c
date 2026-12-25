/*
 * RiotFix - runtime patches for The Suffering (2004) and The Suffering: Ties That Bind (2005)
 *
 * dinput8.dll proxy (or .asi plugin). On start-up it applies in memory the settings read from RiotFix.ini.
 * No game file is changed. Every address was confirmed by reverse engineering (RiotEngineNotes.md, section 9j)
 * and every hook checks the original bytes before changing anything.
 *
 * This file is only the entry point: the dinput8 proxy, the location of RiotFix.ini / RiotFix.log, and the order
 * in which the modules are applied. Each module owns its own per-game address table.
 *
 * The modules (one .c and one .h each), by what they are about:
 *
 *   Core and entry
 *     RiotCore            log, settings, game detection, memory helpers
 *     RiotSystem          debug output, registry flushes, DirectPlay check, free disk space;
 *                         also threads, locks, the frame rate limit and the frame hook
 *     RiotDiagnostics     crash log, minidump, memory report; also the log of the files the game opens
 *                         and the watch on who writes the display size
 *     RiotMemory          resource cache budgets
 *   Window, video and interface
 *     RiotDisplay         video modes, widescreen, HUD placement, message loops; also the window itself
 *     RiotAntiAlias       multisample anti-aliasing
 *     RiotAccessibility   interface size, text outline
 *     RiotButtons         controller-button glyphs in the game's fonts (RiotButtonAtlas.c: generated)
 *     RiotSettings        the display settings in the registry (only the parked GUI calls it)
 *   Direct3D, lights, shadows and fog
 *     RiotDevice          the one place that watches the Direct3D device
 *     RiotRendering       shadow settings, level of detail, draw distance; also the soft shadows and
 *                         the measurement of the game's shadows
 *     RiotFlashlightShadow  the flashlight's depth map and its lookup
 *     RiotPixelLight      the pixel shaders of RiotFix's own: lights per pixel and the cone mask
 *     RiotLightShader     the text of the light shaders (RiotPixelShaderData.c: generated)
 *     RiotLightTrace      measurement of the game's lights and pixel stages
 *     RiotVertexShader    the game's vertex shaders: measuring and the radial fog rewrite
 *     RiotFog             the game's fog
 *     RiotBloom            the game's bloom: off, on the whole scene, or turned down
 *     RiotShader          the shader the scene is drawn through (black and white, colour grading)
 *   Resources
 *     RiotTexture, RiotTextureFormat   texture loading and the .dds files that replace it
 *     RiotModel           model loading
 *   Audio and controls
 *     RiotAudio           DirectSound, reverb, voices, EAX
 *     RiotSdl, RiotPad    SDL3 and the console pad as a device of the engine
 *     RiotInput           mouse timing, menu cursor input
 *     RiotAimAssist       the auto-targeting the level library already carries
 *
 * Build: see Build.sh
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotMemory.h"
#include "RiotRendering.h"
#include "RiotShader.h"
#include "RiotSystem.h"
#include "RiotAccessibility.h"
#include "RiotDisplay.h"
#include "RiotInput.h"
#include "RiotPad.h"
#include "RiotAudio.h"
#include "RiotTexture.h"
#include "RiotModel.h"
#include "RiotMaterialGuard.h"
#include "RiotButtons.h"
#include "RiotAimAssist.h"
#include "RiotFog.h"
#include "RiotBloom.h"
#include "RiotDepth.h"
#include "RiotDrawCensus.h"
#include "RiotVolumeFog.h"
#include "RiotSoftParticles.h"
#include "RiotAnisotropic.h"
#include "RiotTargetLog.h"
#include "RiotPostTargets.h"
#include "RiotAntiAlias.h"
#include "RiotVertexShader.h"
#include "RiotLightTrace.h"
#include "RiotPixelLight.h"
#include "RiotDiagnostics.h"
#include "RiotSdl.h"
#include "RiotGui.h"
#include "RiotHitch.h"
#include "RiotHang.h"
#include "RiotLightWire.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>

/* ================================================================ dinput8 proxy
   Both games import only DirectInput8Create from dinput8.dll. */
typedef HRESULT (WINAPI *DirectInput8CreateFunctionType)(HINSTANCE, DWORD, const void *, void **, void *);
static DirectInput8CreateFunctionType RealDirectInput8Create;
static HMODULE RealDinput8;

__declspec(dllexport) HRESULT WINAPI DirectInput8Create(HINSTANCE Instance, DWORD Version, const void *Riid, void **Out, void *Outer) {
    if (!RealDirectInput8Create) return E_FAIL;
    const HRESULT Result = RealDirectInput8Create(Instance, Version, Riid, Out, Outer);
    if (SUCCEEDED(Result) && Out) RiotInputWatchDirectInput(*Out);
    return Result;
}

static void LoadRealDinput8(void) {
    char SystemDinput8[MAX_PATH]; GetSystemDirectoryA(SystemDinput8, MAX_PATH); strcat(SystemDinput8, "\\dinput8.dll");
    RealDinput8 = LoadLibraryA(SystemDinput8);
    if (RealDinput8) RealDirectInput8Create = (DirectInput8CreateFunctionType)GetProcAddress(RealDinput8, "DirectInput8Create");
}

/* ================================================================ Paths
   RiotFix.ini and RiotFix.log live next to the DLL (the exe folder, or the .asi loader's "scripts" folder);
   without an .ini there, the exe folder is tried. */
static void FindPaths(HINSTANCE Instance, char *Folder) {
    GetModuleFileNameA(Instance, Folder, MAX_PATH);
    char *Slash = strrchr(Folder, '\\'); if (Slash) Slash[1] = 0;
    snprintf(IniPath, MAX_PATH, "%sRiotFix.ini", Folder);
    if (GetFileAttributesA(IniPath) == INVALID_FILE_ATTRIBUTES) {
        char ExeFolder[MAX_PATH]; GetModuleFileNameA(NULL, ExeFolder, MAX_PATH);
        Slash = strrchr(ExeFolder, '\\'); if (Slash) Slash[1] = 0;
        char Alternative[MAX_PATH]; snprintf(Alternative, MAX_PATH, "%sRiotFix.ini", ExeFolder);
        if (GetFileAttributesA(Alternative) != INVALID_FILE_ATTRIBUTES) strcpy(IniPath, Alternative);
    }
    snprintf(LogPath, MAX_PATH, "%sRiotFix.log", Folder);
}

/* ================================================================ Start-up */
static void Start(HINSTANCE Instance) {
    LogInitialize();
    LoadRealDinput8();

    char Folder[MAX_PATH];
    FindPaths(Instance, Folder);
    /* One named mutex per folder: when another game process with RiotFix is already running from this folder,
       this one writes RiotFix.<process id>.log and leaves the shared log and its rotation alone. */
    int OtherInstance = 0;
    {
        char Name[MAX_PATH + 32] = "Local\\RiotFix_"; DWORD Hash = 2166136261u;
        for (const char *Character = Folder; *Character; Character++) Hash = (Hash ^ (unsigned char)tolower((unsigned char)*Character)) * 16777619u;   /* FNV-1a */
        snprintf(Name + strlen(Name), 16, "%08lx", Hash);
        CreateMutexA(NULL, FALSE, Name);   /* kept open for the life of the process */
        OtherInstance = GetLastError() == ERROR_ALREADY_EXISTS;
    }
    if (OtherInstance) snprintf(LogPath, MAX_PATH, "%sRiotFix.%lu.log", Folder, GetCurrentProcessId());
    else RotateLogs(Folder);
    LogOpen();
    Log("RiotFix " RiotFixBuildVersion "  ini: %s", IniPath);
    if (OtherInstance) Log("Another game process with RiotFix is running from this folder: this one logs here.");
    if (GetFileAttributesA(IniPath) == INVALID_FILE_ATTRIBUTES) Log("RiotFix.ini not found: using the original values.");
    TraceEnabled = IniInt("Debug", "Trace", 0);
    { char Exe[MAX_PATH]; GetModuleFileNameA(NULL, Exe, MAX_PATH); Log("exe: %s", Exe); }
    Log("DLL loaded at %p", Instance);
    RiotDiagnosticsLogStartup();

    CurrentGame = DetectGame();
    if (CurrentGame == GameUnknown) Log("Unknown executable; nothing applied.");
    else {
        Log("Game: %s", GameName(CurrentGame));
        RiotMemoryApply();
        RiotRenderingApply();
        RiotShaderApply();
        RiotSystemApply();
        RiotAccessibilityRead();
        RiotDisplayApply();
        RiotAccessibilityApply();
        RiotPadApply();   /* before the input module, which leaves its own pad path alone when this one is on */
        RiotInputApply();
        RiotWindowApply();
        RiotAudioApply();
        RiotSdlApply();
        RiotAimAssistApply();   /* before the timing module, whose frame hook runs what is registered */
        RiotFogApply();         /* a measurement only; asks RiotDevice for the device before the game makes it */
        RiotAntiAliasApply();   /* like the fog and the shaders, it only asks RiotDevice for the device */
        RiotAnisotropicApply();  /* 0.6.64a: anisotropic texture filtering; watches SetTexture and SetSamplerState */
        RiotBloomApply();        /* redirects the one call that draws the bloom; needs nothing from the others */
        RiotDepthApply();          /* a measurement and a test: the depth buffer and the depth texture formats */
        RiotDrawCensusApply();
        RiotVolumeFogApply();      /* the depth fog: asks for the INTZ depth and for a pass at the bloom's call */     /* a measurement only: how the game's draws are made, in groups */
        RiotSoftParticlesApply();   /* soft particles: the big sprites fade where the scene touches them */
        RiotHangApply();           /* 0.6.70af: a watchdog: when no frame is presented for [Debug] iHangSeconds, where every thread is stopped */
        RiotTargetLogApply();      /* 0.6.78c: [Debug] iLogRenderTargets, a [target] line for every render target the device is asked for */
        RiotPostTargetsApply();    /* 0.6.78d: [Debug] iLogPostTargets / iForcePostTargets (Ties That Bind): the two full-screen targets of the end of the frame */
        RiotHitchApply();          /* 0.6.61k: [Debug] iLogHitches, a log line for every long frame and what it was spent on */
        RiotGuiApply();            /* 0.6.61a: the window (Dear ImGui) and the live settings; the modules above have registered theirs by now */
        RiotVertexShaderApply();   /* a measurement only, too: the vertex shaders the game creates */
        RiotShadowSoftApply();     /* soft shadows: only asks RiotDevice to tell it about a Reset */
        RiotShadowTraceApply();    /* a measurement only: the shadow textures and the receivers' draw states */
        RiotPixelLightApply();     /* the test of a pixel shader of ours; a measurement only */
        RiotLightWireApply();      /* 0.6.67f: [Debug] iLightWireframe, the flashlight's length and pool drawn over the frame */
        RiotLightTraceApply();     /* a measurement only: the lights' vertex shader constants; after the fog, whose hook it chains to */
        RiotTimingApply();
        RiotTextureApply();
        RiotModelApply();     /* a measurement only for now: the model chunks the game reads */
        RiotMaterialGuardApply();   /* 0.6.78a: Ties That Bind only; skips a model draw that would read an empty material */
        RiotButtonsApply();   /* after the texture module, whose reader it hands the atlas to */
        RiotFilesApply();     /* a diagnostic: it only writes to the log */
    }

    RiotDiagnosticsApply();
    RiotTrapApply();   /* after the crash diagnostics: the last handler added is called first, and this one must not be seen by theirs */
    LogClose();
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved) {
    if (Reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(Instance);
        Start(Instance);
    } else if (Reason == DLL_PROCESS_DETACH) {
        RiotSystemReport();
        RiotAudioReport();
        /* Reserved is not NULL when the process itself is ending, which is the only way this game unloads us. Then
         * the loader lock is held and every other thread is already gone, so anything that waits on a thread or
         * touches a library deadlocks here - and the first build with SDL did exactly that, leaving the process
         * alive in the task list with the lines below never written. Windows reclaims the threads and unmaps the
         * libraries on its own, so there is nothing here worth the risk; SDL is shut down only on a real
         * FreeLibrary, which nothing in either game performs. */
        if (!Reserved) RiotSdlStop();
        RiotDiagnosticsLogMemory("at exit");
        Log("Game closed normally.");
    }
    return TRUE;
}
