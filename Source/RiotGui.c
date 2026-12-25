/*
 * RiotGui - RiotFix's own window, drawn with Dear ImGui over the game
 *
 * Brought back in 0.6.61a from Parked/Gui (the window drew in play in 0.6.28n; what is new since then - the live settings,
 * the reload of RiotFix.ini - is not tried). Docs/ImGui.md has the design, what is known and what is not.
 *
 * What it does: [Debug] iGuiWindow=1 asks RiotDevice for the device. When the game makes it, Dear ImGui is started with the
 * device and the game's window, and the window procedure is replaced by one that (a) opens and shuts the window on
 * the key of [Debug] iGuiKey and (b) hands every message to Dear ImGui first. In front of each Present, while the window is
 * open, the bridge draws one frame. Nothing is drawn, and nothing but a key test is done, while it is shut.
 *
 * Input: the mouse and the keyboard are taken from the game's DirectInput reads (RiotInput calls RiotGuiMouse and
 * RiotGuiKeyboard). While the window is open they go to the window and the game is given nothing. The pad is not
 * cut yet.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotGui.h"
#include "RiotDevice.h"
#include "RiotGuiBridge.h"
#include "RiotInput.h"
#include "RiotSettings.h"
#include "RiotLive.h"
#include <stdio.h>

static volatile int Open;
static int Ready, Hotkey, ReloadKey, Unicode;
static WNDPROC GameWindowProc;
static RiotGuiStatus Status;
enum { MostModes = 128 };
static RiotGuiMode Modes[MostModes];
static char SaveMessage[160];

/* Reads what the game has saved, for the page to show; the answer of a failed read is "not available". */
static void RefreshSaved(void) {
    Status.DisplayAvailable = RiotSettingsReadDisplay(&Status.Windowed, &Status.Width, &Status.Height);
}

static int ActionSaveDisplay(int Windowed, int Width, int Height) {
    Log("Gui: Save asked for %s %dx%d", Windowed ? "windowed" : "full screen", Width, Height);
    const int Saved = RiotSettingsWriteDisplay(Windowed, Width, Height);
    RefreshSaved();
    RiotSettingsLogState("after saving");
    snprintf(SaveMessage, sizeof SaveMessage, Saved ? "Saved. The game uses it the next time it starts."
                                            : "It could not be saved. RiotFix.log says why.");
    Status.Message = SaveMessage;
    return Saved;
}

static void ActionSetShowFps(int Show) {
    Status.ShowFps = Show;
    IniWriteInt("Debug", "GuiShowFps", Show);
}

static void ActionSetShowGraph(int Show) {
    Status.ShowGraph = Show;
    IniWriteInt("Debug", "GuiShowGraph", Show);
}

static char ReloadMessage[160];
static void ActionReload(void) {
    const int Found = RiotLiveReload();
    snprintf(ReloadMessage, sizeof ReloadMessage, "RiotFix.ini read again: %d of %d live settings have a line in it. The others are read when the game starts.", Found, RiotLiveCount());
    Status.Message = ReloadMessage;
}
static char SaveIniMessage[160];
static void ActionSaveIni(void) {
    const int Written = RiotLiveSave();
    snprintf(SaveIniMessage, sizeof SaveIniMessage, Written == RiotLiveCount() ? "Saved %d live settings into RiotFix.ini (a copy of the old file is RiotFix.ini.bak)."
                                                  : "Only %d of %d live settings could be saved. RiotFix.log says why.", Written, RiotLiveCount());
    Status.Message = SaveIniMessage;
}
static char PresetMessage[320];
static void ActionApplyPreset(int Index) {
    RiotPresetApply(Index, PresetMessage, sizeof PresetMessage);
    Status.Message = PresetMessage;
}
static const RiotGuiActions Actions = { ActionSaveDisplay, ActionSetShowFps, ActionSetShowGraph, ActionReload, ActionSaveIni, RiotPresetCount, RiotPresetName, RiotPresetNote, ActionApplyPreset };

/* 0.6.70h: the window's key and the reload key are also read from the keyboard's state each frame (GetAsyncKeyState), because in full screen no key message reaches the game's
 * window (0.6.70g log: not one WM_KEYDOWN in a whole session; every log in which the window opened was a windowed one). A key that both ways see is taken once: a second press
 * within 250 ms of the first is the same press. */
static void ToggleWindow(const char *How) {
    static DWORD Last;
    const DWORD Now = GetTickCount();
    if (Last && Now - Last < 250) return;
    Last = Now;
    Open = !Open;
    Log("Gui: %s (%s)", Open ? "opened" : "closed", How);
    if (Open) { RefreshSaved(); Status.Message = NULL; Status.JustOpened = 1; RiotSettingsLogState("window opened"); }
    if (!Open) {   /* a button held when the window shuts must not stay down in it */
        static const unsigned char Up[8];
        RiotGuiBridgeMouse(0, 0, 0, Up, 8);
    }
}
static void PressReload(void) {
    static DWORD Last;
    const DWORD Now = GetTickCount();
    if (Last && Now - Last < 250) return;
    Last = Now;
    ActionReload();
}

static LRESULT CALLBACK GuiWindowProc(HWND Handle, UINT Message, WPARAM WParam, LPARAM LParam) {
    {   /* 0.6.70g: which keys reach the window, so a key that does not open it can be told from one that never arrives */
        static int KeyLines;
        if ((Message == WM_KEYDOWN || Message == WM_SYSKEYDOWN) && !(LParam & 0x40000000) && KeyLines < 30) {
            KeyLines++;
            Log("Gui: key 0x%lX arrived at the game's window (%s; the window key is 0x%X%s)", (unsigned long)WParam, Message == WM_SYSKEYDOWN ? "system key" : "key", Hotkey, WParam == (WPARAM)Hotkey ? ", this one" : "");
        }
    }
    if (ReloadKey > 0 && Message == WM_KEYDOWN && WParam == (WPARAM)ReloadKey && !(LParam & 0x40000000)) {   /* works with the window shut as well */
        PressReload();
        return 0;
    }
    if (Message == WM_KEYDOWN && WParam == (WPARAM)Hotkey && !(LParam & 0x40000000)) {   /* bit 30: a repeat */
        ToggleWindow("key message");
        return 0;
    }
    if (RiotGuiBridgeMessage(Handle, Message, WParam, LParam, Open)) return 0;
    return Unicode ? CallWindowProcW(GameWindowProc, Handle, Message, WParam, LParam)
                   : CallWindowProcA(GameWindowProc, Handle, Message, WParam, LParam);
}

static void GuiCreated(void *Device, HWND Handle) {
    if (Ready) return;   /* the first device only */
    if (!RiotGuiBridgeInit(Device, Handle)) { Log("Gui: Dear ImGui could not be started"); return; }
    Unicode = IsWindowUnicode(Handle);
    GameWindowProc = (WNDPROC)(Unicode ? SetWindowLongPtrW(Handle, GWLP_WNDPROC, (LONG_PTR)GuiWindowProc)
                                       : SetWindowLongPtrA(Handle, GWLP_WNDPROC, (LONG_PTR)GuiWindowProc));
    if (!GameWindowProc) { Log("Gui: the window procedure could not be replaced"); RiotGuiBridgeShutdown(); return; }
    Ready = 1;
    RiotSettingsLogState("at start-up");
    {   /* the sizes the adapter lists, for the Display page */
        int Widths[MostModes], Heights[MostModes];
        const int Count = RiotSettingsListModes(Device, Widths, Heights, MostModes);
        for (int Index = 0; Index < Count; Index++) { Modes[Index].Width = Widths[Index]; Modes[Index].Height = Heights[Index]; }
        Status.Modes = Modes; Status.ModeCount = Count;
    }
    Log("Gui: ready (window %p, %s procedure); the key is 0x%X", (void *)Handle, Unicode ? "wide" : "ANSI", Hotkey);
}

static void GuiBeforeReset(void *Device) { (void)Device; if (Ready) RiotGuiBridgeBeforeReset(); }
static void GuiAfterReset(void *Device, long Result) { (void)Device; if (Ready) RiotGuiBridgeAfterReset(Result >= 0); }
static void GuiBeforePresent(void *Device) {
    if (!Ready) return;
    {   /* 0.6.70h: the keys, read from the keyboard's state (an edge: down now, not down the frame before) */
        static int HotDown, ReloadDown;
        const int Hot = (GetAsyncKeyState(Hotkey) & 0x8000) != 0, Reload = ReloadKey > 0 && (GetAsyncKeyState(ReloadKey) & 0x8000) != 0;
        if (Hot && !HotDown) ToggleWindow("keyboard state");
        if (Reload && !ReloadDown) PressReload();
        HotDown = Hot; ReloadDown = Reload;
    }
    if (!Open && !Status.ShowFps && !Status.ShowGraph) return;
    static int FrameLines;
    if (Open && FrameLines < 3) { FrameLines++; Log("Gui: drawing the window (frame %d after opening)", FrameLines); }
    RiotGuiBridgeFrame(Device, &Status, &Actions, Open);
    Status.JustOpened = 0;
}

void RiotGuiApply(void) {
    if (CurrentGame == GameUnknown || !IniInt("Debug", "GuiWindow", 0)) return;
    if (!RiotGuiBridgeAvailable()) {
        Log("Gui: this build has no Dear ImGui (Vendor/imgui was not there when it was built), so there is no window");
        return;
    }
    Hotkey = IniInt("Debug", "GuiKey", VK_INSERT);
    ReloadKey = IniInt("Debug", "GuiReloadKey", 119);   /* F8; 0 = no key, only the button */
    RiotInputWatchForGui();
    Status.Version = RiotFixVersion;
    Status.Game = GameName(CurrentGame);
    Status.ShowFps = IniInt("Debug", "GuiShowFps", 0) != 0;
    Status.ShowGraph = IniInt("Debug", "GuiShowGraph", 0) != 0;
    static const RiotDeviceHooks Hooks = { .Created = GuiCreated, .BeforeReset = GuiBeforeReset, .AfterReset = GuiAfterReset, .BeforePresent = GuiBeforePresent };
    if (RiotDeviceWatch(&Hooks)) Log("Gui ([Debug] iGuiWindow): waiting for the device; window key 0x%X, reload key 0x%X", Hotkey, ReloadKey);
}

int RiotGuiIsOpen(void) { return Open; }

void RiotGuiMouse(long *Axes, unsigned char *Buttons, int ButtonCount) {
    if (!Ready || !Open) return;
    RiotGuiBridgeMouse(Axes[0], Axes[1], Axes[2], Buttons, ButtonCount);
    Axes[0] = Axes[1] = Axes[2] = 0;
    for (int Index = 0; Index < ButtonCount; Index++) Buttons[Index] = 0;
}

void RiotGuiKeyboard(unsigned char *Keys) {
    if (!Ready || !Open) return;
    for (int Key = 0; Key < 256; Key++) Keys[Key] = 0;
}

void RiotGuiKeyboardEvents(unsigned long *Count) {
    if (Ready && Open && Count) *Count = 0;
}
