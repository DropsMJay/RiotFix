/* How each setting is edited. See LauncherOptions.h. */
#include "LauncherOptions.h"
#include "LauncherNames.h"
#include <d3d9.h>
#include <dsound.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Switches: settings that are 0 or 1 and nothing between ---- */

/* Checked against the comment of each, and against "the comment names no value above 1". The debug settings with
 * more than two states (iShaderDump, iLightDebug, iSpotRewrite, iShadowMap, iShadowDraws) are not here. */
static const char *const Switches[] = {
    "iSkipIntro", "iShowVersion", "iBorderless", "iConfineCursorToScreen", "iHideCursor", "iIdleWhenInactive",
    "iWidescreen", "iOriginalHUDPos", "iOriginalCutsceneFraming", "iCinematicBlackBars",
    "iAnisotropicGenerateMips", "iFlashlightDynamicShadow", "iFlashlightShadowCascade", "iFlashlightCone", "iFresnel", "iPerPixelLightning", "iObjectsReceiveShadows",
    "iBlackAndWhite", "iColourGrading", "iConsoleRange",
    "iFontOutline", "iOutlineShadow", "iOutlineAll",
    "iFixVoiceEndDelay", "iFixSoundTailHold", "iEngineReverbThroughEax", "iReverbShortSounds",
    "iLogBudgetUse", "iModLoader", "iFlipTextures", "iLogLoadedFiles",
    "iRumble", "iAnalogWalk", "iAimAssist", "iEnable", "iControllerIcons", "iInvertLookX", "iInvertLookY",
    "iCrashLog", "iTrace", "iLightDump", "iPixelDump", "iPixelShaderTest", "iSpotRewriteTest", "iShadowProbe",
    "iDrawSurvey", "iDrawSkip", "iFullCrashDump", "iLogAudio", "iLogAllSounds", "iLogTime", "iLogStatus",
    "iLogActions", "iLogFiles", "iLogFog", "iLogBloom", "iLogDepth", "iDepthTest", "iLogDraws", "iBloomMask", "iLogVertexShaders", "iFogOff", "iWatchSize", "iLogAxes", "iDumpChunks", "iAmbientOcclusionView",
};

/* ---- Lists ---- */

#define Count(Array) ((int)(sizeof(Array) / sizeof((Array)[0])))

static const OptionChoice ShadowFilter[] = {
    { "0", "0 - Sharp (One texel)" }, { "1", "1 - Smooth (2 x 2 texels)" }, { "2", "2 - Soft (4 x 4 texels)" }, { "3", "3 - PCSS (Sharp at the caster, soft away from it)" }, { "4", "4 - Rotated (16 taps on a disc, grain instead of steps)" },
};
static const OptionChoice ShadowCasters[] = {
    { "0", "0 - Original Behavior" }, { "1", "1 - Player only" }, { "2", "2 - Characters" }, { "3", "3 - All" },
};
static const OptionChoice ShadowSize[] = {
    { "128", NULL }, { "256", NULL }, { "512", NULL }, { "1024", NULL }, { "2048", NULL },
};
static const OptionChoice ReverbEnvironments[] = {
    { "off", NULL }, { "generic", NULL }, { "room", NULL }, { "paddedcell", NULL }, { "bathroom", NULL }, { "stoneroom", NULL },
    { "hallway", NULL }, { "stonecorridor", NULL }, { "cave", NULL }, { "hangar", NULL }, { "arena", NULL },
    { "sewerpipe", NULL }, { "alley", NULL }, { "forest", NULL }, { "city", NULL }, { "underwater", NULL },
};
static const OptionChoice VSyncModes[] = {
    { "game", "Original Behavior" }, { "on", "On (every frame waits for the screen)" }, { "off", "Off (frames shown at once, may tear)" },
};
static const OptionChoice BloomModes[] = {
    { "0", "Off" }, { "1", "On (the game's own, lit objects only)" }, { "3", "Enhanced" },
};
static const OptionChoice BloomThreshold[] = { { "0.0", NULL }, { "0.02", "0.02 - Default" }, { "0.1", NULL }, { "0.25", NULL }, { "0.4", NULL }, { "0.5", NULL }, { "0.75", NULL } };
static const OptionChoice BloomLevels[] = { { "1", NULL }, { "2", NULL }, { "3", "3 - Default" }, { "4", NULL } };
static const OptionChoice VolumeFogModes[] = { { "0", "Off" }, { "1", "On" }, { "2", "Debug View Mode" } };
static const OptionChoice AnisotropicModes[] = { { "0", "Original Behavior" }, { "2", NULL }, { "4", NULL }, { "8", NULL }, { "16", "16 (Recommended)" } };
static const OptionChoice SoftParticleModes[] = { { "0", "Off" }, { "1", "On" }, { "2", "Debug View Mode" } };
static const OptionChoice LightShare[] = { { "0", "Off" }, { "0.5", NULL }, { "1.0", "1.0 - Default" }, { "2.0", NULL }, { "4.0", NULL } };
static const OptionChoice LightIntensity[] = { { "0", "Off" }, { "0.5", NULL }, { "1.0", "1.0 - Default" }, { "2.0", NULL }, { "3.0", NULL } };
static const OptionChoice OcclusionRadius[] = { { "0.25", NULL }, { "0.5", "0.5 - Default" }, { "1.0", NULL }, { "2.0", NULL } };
static const OptionChoice OcclusionResolution[] = { { "1", "1 - Full" }, { "2", "2 - Half" }, { "4", "4 - Quarter" } };
static const OptionChoice OcclusionBias[] = { { "0", "Off" }, { "0.08", NULL }, { "0.15", "0.15 - Default" }, { "0.25", NULL }, { "0.4", NULL } };
static const OptionChoice OcclusionSmoothing[] = { { "1", "1 - light" }, { "2", "2 - Default" }, { "3", NULL }, { "4", NULL } };
static const OptionChoice FogType[] = { { "planar", "Planar - Default" }, { "radial", "Radial" } };
static const OptionChoice ReverbSounds[] = { { "3d", NULL }, { "all", NULL } };
static const OptionChoice ButtonNames[] = {
    { "auto", NULL }, { "generic", NULL }, { "xbox", NULL }, { "playstation", NULL }, { "nintendo", NULL }, { "off", NULL },
};
/* The two games read the same setting with different lists of layouts. */
static const OptionChoice LayoutsPIH[] = {
    { "doublestick", NULL }, { "doublestickflashlight", NULL }, { "throwjumpswap", NULL }, { "jumpontop", NULL }, { "singlestick", NULL },
    { "xboxdoublestick", NULL }, { "xboxdoublestickflashlight", NULL }, { "xboxthrowjumpswap", NULL }, { "xboxjumpontop", NULL }, { "xboxsinglestick", NULL },
};
static const OptionChoice LayoutsTTB[] = {
    { "ps2doublestick", NULL }, { "ps2roll", NULL }, { "ps2proximity", NULL }, { "ps2lefthanded", NULL }, { "ps2singlestick", NULL },
    { "xboxdoublestick", NULL }, { "xboxroll", NULL }, { "xboxproximity", NULL }, { "xboxlefthanded", NULL }, { "xboxsinglestick", NULL },
};

/* Settings that take a number, with the values worth trying. The last two are closed lists (only these values are right);
 * the others are suggestions, and "Other value..." lets any number be typed. A label says what a value is only where the
 * file's own comment does; the one the shipped file has, or that is advised, says so. */
static const OptionChoice FrameRates[] = { { "30", NULL }, { "45", NULL }, { "60", "60 (Recommended)" }, { "90", "90 (Breaks Logic)" }, { "120", "120 (Breaks Logic)" } };
static const OptionChoice SoftShadowSamples[] = { { "3", NULL }, { "5", NULL }, { "7", NULL }, { "9", NULL }, { "11", NULL }, { "13", NULL }, { "15", NULL } };

/* Horizontal degrees. The values marked for 16:9 and 21:9 keep the height of the picture the game shows on a 4:3 screen (tan(half angle) grows with the width), so nothing is cut at the top and bottom:
 * The Suffering 67 -> 83 and 100, Ties That Bind third person 69 -> 85 and 102, Ties That Bind first person 79 -> 96 and 111 (21:9 taken as 2560 x 1080). 0 does this by itself. */
static const OptionChoice FieldOfView[] = {
    { "0", "0 - Original Behavior (widened to your screen)" }, { "60", NULL }, { "67", "67 - PIH, 4:3" },
    { "69", "69 - TTB, Third Person, 4:3" }, { "75", NULL }, { "79", "79 - TTB, First Person, 4:3" },
    { "83", "83 - PIH, ideal for 16:9" }, { "85", "85 - TTB, Third Person, ideal for 16:9" }, { "90", NULL },
    { "96", "96 - TTB, First Person, ideal for 16:9" }, { "100", "100 - PIH, ideal for 21:9" },
    { "102", "102 - TTB, Third Person, ideal for 21:9" }, { "111", "111 - TTB, First Person, ideal for 21:9" }, { "120", NULL },
};
static const OptionChoice DocumentScale[] = { { "0", "Original Behavior" }, { "0.6", NULL }, { "0.7", NULL }, { "0.84", "0.84 - Console Value (Recommended)" }, { "1.0", NULL } };
static const OptionChoice DocumentZoom[] = { { "1.0", "1.0 - Original Behavior" }, { "2.0", NULL }, { "3.0", "3.0 (Recommended)" }, { "4.0", NULL }, { "6.0", NULL } };
static const OptionChoice ShadowOpacity[] = { { "1", "1 - Original Behavior" }, { "0.8", NULL }, { "0.5", "0.5 - Lighter (Recommended)" }, { "0.3", NULL }, { "0.1", NULL } };
static const OptionChoice SoftShadowStrength[] = { { "0", "0 - Original Behavior (Sharp Shadows)" }, { "1", NULL }, { "2", "2 - Soft (Recommended)" }, { "3", NULL }, { "4", "4 - Very soft" } };
static const OptionChoice ShadowDistance[] = { { "1.0", "1.0 - Original Behavior" }, { "1.5", NULL }, { "2.0", "2.0 (Recommended)" }, { "3.0", NULL }, { "4.0", NULL } };
static const OptionChoice LodDistance[] = { { "0", "0 - always the full mesh" }, { "1.0", "1.0 - Original Behavior" }, { "2.0", NULL }, { "3.0", NULL } };
static const OptionChoice CullingDistance[] = { { "0", "0 - Original Behavior" }, { "1.5", NULL }, { "2.0", NULL }, { "3.0", "3.0 (Recommended)" }, { "4.0", NULL } };
static const OptionChoice CullingWindow[] = { { "0", "Automatic (Recommended)" }, { "1", "1 - Original Behavior" }, { "1.5", NULL } };
static const OptionChoice BloomIntensity[] = { { "0.0", "0.0 - none" }, { "0.25", NULL }, { "0.5", NULL }, { "0.75", NULL }, { "1.0", "1.0 - Default" }, { "1.5", NULL }, { "2.0", NULL }, { "3.0", NULL }, { "4.0", NULL } };
static const OptionChoice Saturation[] = { { "0.0", "0.0 - grey" }, { "0.5", NULL }, { "0.75", NULL }, { "1.0", "1.0 - as the game has it" }, { "1.25", NULL }, { "1.5", NULL }, { "2.0", "2.0 - twice as vivid" } };
static const OptionChoice Contrast[] = { { "0.8", NULL }, { "0.9", NULL }, { "1.0", "1.0 - as the game has it" }, { "1.1", NULL }, { "1.2", NULL }, { "1.3", NULL } };
static const OptionChoice InterfaceScale[] = { { "1", "1 - Default" }, { "1.25", NULL }, { "1.5", NULL }, { "2", NULL }, { "2.5", NULL }, { "3", NULL } };
static const OptionChoice FontThickness[] = { { "1", NULL }, { "2", "2 (Recommended)" }, { "3", NULL }, { "4", NULL } };
static const OptionChoice DeadZone[] = { { "3000", NULL }, { "4500", NULL }, { "6000", "6000 (Recommended)" }, { "8000", NULL }, { "10000", NULL }, { "12000", NULL } };
static const OptionChoice LookSpeed[] = { { "1.0", NULL }, { "1.5", NULL }, { "2.0", "2.0 (Recommended)" }, { "2.5", NULL }, { "3.0", NULL }, { "4.0", NULL } };

#define Entry(Key, Games, List) { Key, Games, List, Count(List) }
enum { ForPIH = 1, ForTTB = 2, ForBoth = 3 };

static const struct { const char *Key; int Games; const OptionChoice *Choices; int ChoiceCount; } Lists[] = {
    Entry("iFlashlightShadowFilter", ForBoth, ShadowFilter),
    Entry("iShadowCasters", ForBoth, ShadowCasters),
    Entry("iDynamicShadowsResolution", ForBoth, ShadowSize),
    Entry("sReverb", ForBoth, ReverbEnvironments),
    Entry("sType", ForBoth, FogType),
    Entry("iVolumetric", ForPIH, VolumeFogModes),
    Entry("iSoftParticles", ForPIH, SoftParticleModes),
    Entry("iBloom", ForPIH, BloomModes),
    Entry("iAnisotropicFiltering", ForPIH, AnisotropicModes),
    Entry("sVSync", ForBoth, VSyncModes),
    Entry("sReverbSounds", ForBoth, ReverbSounds),
    Entry("sButtonNames", ForBoth, ButtonNames),
    Entry("sLayout", ForPIH, LayoutsPIH),
    Entry("sLayout", ForTTB, LayoutsTTB),
    Entry("iMaxFrameRate", ForBoth, FrameRates),
    Entry("iSoftShadowsSamples", ForBoth, SoftShadowSamples),
};

static const struct { const char *Key; int Games; const OptionChoice *Choices; int ChoiceCount; } Suggestions[] = {
    Entry("fTPFOV", ForBoth, FieldOfView),
    Entry("fFPFOV", ForBoth, FieldOfView),
    Entry("fDocumentsScale", ForBoth, DocumentScale),
    Entry("fDocumentsZoom", ForBoth, DocumentZoom),
    Entry("fSoftShadows", ForBoth, SoftShadowStrength),
    Entry("fShadowOpacity", ForPIH, ShadowOpacity),
    Entry("fShadowRenderDistance", ForBoth, ShadowDistance),
    Entry("fLODRenderDistance", ForBoth, LodDistance),
    Entry("fCullingRenderDistance", ForPIH, CullingDistance),
    Entry("fCullingWindowWidth", ForPIH, CullingWindow),
    Entry("fBloomIntensity", ForPIH, BloomIntensity),
    Entry("fAmbientOcclusion", ForBoth, LightIntensity),
    Entry("fAmbientOcclusionRadius", ForBoth, OcclusionRadius),
    Entry("fAmbientOcclusionBias", ForBoth, OcclusionBias),
    Entry("fAmbientOcclusionSmoothing", ForBoth, OcclusionSmoothing),
    Entry("iAmbientOcclusionResolution", ForBoth, OcclusionResolution),
    Entry("fVolumetricLightning", ForBoth, LightIntensity),
    Entry("fVolumetricLightningBeam", ForBoth, LightShare),
    Entry("fVolumetricLightningEmissive", ForBoth, LightShare),
    Entry("fBloomThreshold", ForPIH, BloomThreshold),
    Entry("iBloomLevels", ForPIH, BloomLevels),
    Entry("fSaturation", ForBoth, Saturation),
    Entry("fContrast", ForBoth, Contrast),
    Entry("fInterfaceScale", ForBoth, InterfaceScale),
    Entry("fFontThickness", ForBoth, FontThickness),
    Entry("iDeadZone", ForBoth, DeadZone),
    Entry("fLookSpeed", ForBoth, LookSpeed),
};

int OptionValueIs(const char *Value, const char *ChoiceValue) {
    if (strcmp(Value, ChoiceValue) == 0) return 1;
    char *EndA, *EndB;
    const double A = strtod(Value, &EndA), B = strtod(ChoiceValue, &EndB);
    return *Value && *ChoiceValue && !*EndA && !*EndB && A == B;
}

/* ---- The refresh rates of the screen ---- */

/* iRefreshRate is a list too, but its values are not known in advance: they are the rates the screen offers, asked
 * of Windows once. The rates of every mode of the screen are listed (the game's resolution is its own business, and
 * not the launcher's to guess), each once, lowest first, after 0 = the game's own choice. */
#define MaxRates 48
static char RateValue[MaxRates][8], RateLabel[MaxRates][16];
static OptionChoice RateChoices[MaxRates + 1];
static int RateCount;

static void FindRefreshRates(void) {
    static int Done;
    if (Done) return;
    Done = 1;
    RateChoices[0].Value = "0";
    RateChoices[0].Label = "0 - Default";
    RateCount = 1;

    int Rates[MaxRates], Found = 0;
    DEVMODEW Mode;
    memset(&Mode, 0, sizeof Mode);
    Mode.dmSize = sizeof Mode;
    for (DWORD Index = 0; EnumDisplaySettingsW(NULL, Index, &Mode); Index++) {
        int Rate = (int)Mode.dmDisplayFrequency;
        if (Rate < 20 || Rate > 1000) continue;              /* 0 and 1 mean "the hardware's default" */
        int Place = 0;
        while (Place < Found && Rates[Place] < Rate) Place++;
        if (Place < Found && Rates[Place] == Rate) continue; /* already there */
        if (Found == MaxRates) break;
        memmove(&Rates[Place + 1], &Rates[Place], (size_t)(Found - Place) * sizeof Rates[0]);
        Rates[Place] = Rate;
        Found++;
    }
    for (int Index = 0; Index < Found; Index++) {
        snprintf(RateValue[Index], sizeof RateValue[0], "%d", Rates[Index]);
        snprintf(RateLabel[Index], sizeof RateLabel[0], "%d Hz", Rates[Index]);
        RateChoices[RateCount].Value = RateValue[Index];
        RateChoices[RateCount].Label = RateLabel[Index];
        RateCount++;
    }
}

/* ---- The sound device: what DirectSound lists ---- */

/* sAudioDevice is the description of a playback device, as DirectSound lists it. The list is asked of the dsound.dll
 * the game would load: the launcher sits in the game's folder, so a DSOAL there answers with OpenAL's devices, and
 * the names are the ones RiotFix will look for. The file keeps the name in UTF-8. The entry for the default device
 * has no GUID and is not a choice of its own: the empty value is "the game's own choice". If DirectSound cannot be
 * asked, the list is the empty choice alone, and a name already in the file is still edited as text. */
#define MaxDevices 24
static char DeviceName[MaxDevices][384];
static OptionChoice DeviceChoices[MaxDevices + 1];
static int DeviceCount;

static BOOL CALLBACK DeviceListed(LPGUID Guid, LPCWSTR Description, LPCWSTR Module, LPVOID Context) {
    (void)Module; (void)Context;
    if (!Guid || !Description || DeviceCount >= MaxDevices + 1) return TRUE;
    char *Name = DeviceName[DeviceCount - 1];
    if (!WideCharToMultiByte(CP_UTF8, 0, Description, -1, Name, (int)sizeof DeviceName[0], NULL, NULL)) return TRUE;
    DeviceChoices[DeviceCount].Value = Name;
    DeviceChoices[DeviceCount].Label = NULL;
    DeviceCount++;
    return TRUE;
}

static void FindAudioDevices(void) {
    static int Done;
    if (Done) return;
    Done = 1;
    DeviceChoices[0].Value = "";
    DeviceChoices[0].Label = "Default device";
    DeviceCount = 1;
    HMODULE Module = LoadLibraryW(L"dsound.dll");
    typedef HRESULT (WINAPI *EnumerateFunction)(LPDSENUMCALLBACKW, LPVOID);
    EnumerateFunction Enumerate = Module ? (EnumerateFunction)(void *)GetProcAddress(Module, "DirectSoundEnumerateW") : NULL;
    if (Enumerate) Enumerate(DeviceListed, NULL);
}

/* ---- Anti-aliasing: what the video card offers ---- */

/* sMSAA takes 0, a number of samples from 2 to 16, or "game". Which numbers the card has is asked of Direct3D 9, the
 * way the game's own is: Direct3D is loaded by name, so the launcher starts on a machine without it. What is asked is
 * the back buffer format X8R8G8B8 on the default adapter, windowed; the format the game uses was not measured, so a
 * card that offers a count for another format only is not told apart. When Direct3D cannot be asked, 2, 4, 8 and 16
 * are listed and RiotFix itself keeps the most the card has below the number asked for. */
#define MaxMsaa 16
static char MsaaValue[MaxMsaa + 2][8], MsaaLabel[MaxMsaa + 2][16];
static OptionChoice MsaaChoices[2][MaxMsaa + 3];     /* [0] without the "game" entry, [1] with it (The Suffering) */
static int MsaaCount[2];

typedef IDirect3D9 *(WINAPI *Direct3DCreate9Function)(UINT);

static void FindMsaa(void) {
    static int Done;
    if (Done) return;
    Done = 1;
    int Offered[MaxMsaa + 1], Found = 0;
    HMODULE Module = LoadLibraryW(L"d3d9.dll");
    Direct3DCreate9Function Create = Module ? (Direct3DCreate9Function)(void *)GetProcAddress(Module, "Direct3DCreate9") : NULL;
    IDirect3D9 *Direct3D = Create ? Create(D3D_SDK_VERSION) : NULL;
    if (Direct3D) {
        for (int Samples = 2; Samples <= MaxMsaa; Samples++) {
            DWORD Quality = 0;
            if (IDirect3D9_CheckDeviceMultiSampleType(Direct3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, TRUE,
                                                      (D3DMULTISAMPLE_TYPE)Samples, &Quality) == D3D_OK) Offered[Found++] = Samples;
        }
        IDirect3D9_Release(Direct3D);
    } else {
        for (int Samples = 2; Samples <= MaxMsaa; Samples *= 2) Offered[Found++] = Samples;
    }
    if (Module) FreeLibrary(Module);

    for (int Game = 0; Game < 2; Game++) {
        OptionChoice *List = MsaaChoices[Game];
        int Count = 0;
        List[Count].Value = "0";
        List[Count++].Label = "Off";
        for (int Index = 0; Index < Found; Index++) {
            snprintf(MsaaValue[Index], sizeof MsaaValue[0], "%d", Offered[Index]);
            snprintf(MsaaLabel[Index], sizeof MsaaLabel[0], "%dx", Offered[Index]);
            List[Count].Value = MsaaValue[Index];
            List[Count++].Label = MsaaLabel[Index];
        }
        if (Game == 1) {
            List[Count].Value = "game";
            List[Count++].Label = "Follow the game's option (does nothing)";
        }
        MsaaCount[Game] = Count;
    }
}

/* ---- Lookup ---- */

OptionEditor OptionEditorFor(const char *Key, const char *Value, GameId Game) {
    OptionEditor Editor = { EditPlain, NULL, 0, 0 };
    int Mask = Game == GamePIH ? ForPIH : Game == GameTTB ? ForTTB : ForBoth;

    for (int Index = 0; Index < Count(Switches); Index++) {
        if (strcmp(Switches[Index], Key) != 0) continue;
        if (strcmp(Value, "0") == 0 || strcmp(Value, "1") == 0) Editor.Kind = EditSwitch;
        return Editor;
    }
    if (strcmp(Key, "sMSAA") == 0) {
        FindMsaa();
        int WithGame = Game == GamePIH;     /* "game" is known only in The Suffering */
        Editor.Kind = EditChoice;
        Editor.Choices = MsaaChoices[WithGame];
        Editor.ChoiceCount = MsaaCount[WithGame];
        return Editor;
    }
    if (strcmp(Key, "sAudioDevice") == 0) {
        FindAudioDevices();
        Editor.Kind = EditChoice;
        Editor.Choices = DeviceChoices;
        Editor.ChoiceCount = DeviceCount;
        return Editor;
    }
    if (strcmp(Key, "iRefreshRate") == 0) {
        FindRefreshRates();
        Editor.Kind = EditChoice;
        Editor.Choices = RateChoices;
        Editor.ChoiceCount = RateCount;
        return Editor;
    }
    for (int Index = 0; Index < Count(Suggestions); Index++) {
        if (strcmp(Suggestions[Index].Key, Key) != 0 || !(Suggestions[Index].Games & Mask)) continue;
        Editor.Kind = EditChoice;
        Editor.Choices = Suggestions[Index].Choices;
        Editor.ChoiceCount = Suggestions[Index].ChoiceCount;
        Editor.Open = 1;
        return Editor;
    }
    for (int Index = 0; Index < Count(Lists); Index++) {
        if (strcmp(Lists[Index].Key, Key) != 0 || !(Lists[Index].Games & Mask)) continue;
        Editor.Kind = EditChoice;
        Editor.Choices = Lists[Index].Choices;
        Editor.ChoiceCount = Lists[Index].ChoiceCount;
        return Editor;
    }
    return Editor;
}

/* ---- Names and hidden sections ---- */

const char *OptionName(const char *Key) {
    for (int Index = 0; Index < LauncherNameCount; Index++)
        if (LauncherNames[Index][0] && strcmp(LauncherNames[Index][0], Key) == 0) return LauncherNames[Index][1];
    return NULL;
}

/* [Shader] is not shown: the shader settings are for the person who works on the shaders, not for the player. */
int OptionSectionHidden(const char *Section) {
    return strcmp(Section, "Shader") == 0;
}

/* Settings that are not shown, in any tab: they are for the person who tests or works on the game, not for the player.
 * They stay in the file, and in it, untouched. */
static const char *const HiddenKeys[] = { "sOutlineSkipFonts", "sReverbCycleKey", "iBindings", "iBindGroups", "sTtbLook",
    "iSwapSticks", "iInvertMoveX", "iInvertMoveY", "iControllerIconOffset",
    "fSoftShadows", "sReverbSounds", "iReverbShortSounds", "iFixVoiceEndDelay", "iFixSoundTailHold", "iEngineReverbThroughEax", "iAnalogWalk", "iEngineReverbBoost" };

int OptionHidden(const char *Key, GameId Game) {
    if (Game == GamePIH && strcmp(Key, "sReverb") == 0) return 1;       /* RiotFix puts the stone corridor on The Suffering whatever the file says */
    for (int Index = 0; Index < Count(HiddenKeys); Index++) if (strcmp(HiddenKeys[Index], Key) == 0) return 1;
    return 0;
}

/* The category a setting is listed under, a path of folders separated by "/" ("Graphics/Shadows"): the launcher shows the paths as a tree, and a folder lists
 * everything in the folders under it. The rules are tried in order for a setting of the section named; the first whose text is in the key (or, with no text,
 * any key of that section) wins. A setting no rule takes is listed under its section's own name, and [AdvancedVideo]'s under "Graphics/Other". */
static const struct { const char *Section; const char *Contains; const char *Path; } Categories[] = {
    { "AdvancedVideo", "Fresnel",             "Graphics/Fresnel" },
    { "AdvancedVideo", "Anisotropic",         "Video" },
    { "AdvancedVideo", "Shadow",              "Graphics/Shadows" },
    { "AdvancedVideo", "AmbientOcclusion",    "Graphics/Ambient Occlusion" },
    { "AdvancedVideo", "VolumetricLightning", "Graphics/Volumetric Lightning" },
    { "AdvancedVideo", "Bloom",               "Graphics/Bloom" },
    { "AdvancedVideo", "Flashlight",          "Graphics/Lighting" },
    { "AdvancedVideo", "PerPixelLightning",   "Graphics/Lighting" },
    { "AdvancedVideo", "MSAA",                "Graphics/Anti-Aliasing" },
    { "AdvancedVideo", "LODRender",           "Graphics/Distance and Detail" },
    { "AdvancedVideo", "CullingRender",       "Graphics/Distance and Detail" },
    { "AdvancedVideo", "CullingWindow",       "Graphics/Distance and Detail" },
    { "Fog",           NULL,                  "Graphics/Volumetric Fog" },
    { "Particles",     NULL,                  "Graphics/Particles" },
    { "Water",         NULL,                  "Graphics/Water" },
};

const char *OptionTab(const char *Key, const char *Section) {
    for (int Index = 0; Index < Count(Categories); Index++) {
        if (strcmp(Categories[Index].Section, Section) != 0) continue;
        if (!Categories[Index].Contains || strstr(Key, Categories[Index].Contains)) return Categories[Index].Path;
    }
    return strcmp(Section, "AdvancedVideo") == 0 ? "Graphics/Other" : Section;
}
