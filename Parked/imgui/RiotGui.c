/*
 * RiotGui - RiotFix's own window, drawn with Dear ImGui over the game
 *
 * DRAFT (not compiled, not tried in play). Docs/ImGui.md has the design, what is known and what is not.
 *
 * What it does: [Gui] Enable=1 asks RiotDevice for the device. When the game makes it, Dear ImGui is started with the
 * device and the game's window, and the window procedure is replaced by one that (a) opens and shuts the window on
 * the key of [Gui] Key and (b) hands every message to Dear ImGui first. In front of each Present, while the window is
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
#include <stdio.h>

static volatile int Open;
static int Ready, Hotkey, Unicode;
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
    IniWriteInt("Gui", "ShowFps", Show);
}
static const RiotGuiActions Actions = { ActionSaveDisplay, ActionSetShowFps };

static LRESULT CALLBACK GuiWindowProc(HWND Handle, UINT Message, WPARAM WParam, LPARAM LParam) {
    if (Message == WM_KEYDOWN && WParam == (WPARAM)Hotkey && !(LParam & 0x40000000)) {   /* bit 30: a repeat */
        Open = !Open;
        Log("Gui: %s", Open ? "opened" : "closed");
        if (Open) { RefreshSaved(); Status.Message = NULL; Status.JustOpened = 1; RiotSettingsLogState("window opened"); }
        if (!Open) {   /* a button held when the window shuts must not stay down in it */
            static const unsigned char Up[8];
            RiotGuiBridgeMouse(0, 0, 0, Up, 8);
        }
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
    if (!Ready || (!Open && !Status.ShowFps)) return;
    RiotGuiBridgeFrame(Device, &Status, &Actions, Open);
    Status.JustOpened = 0;
}

void RiotGuiApply(void) {
    if (CurrentGame == GameUnknown || !IniInt("Gui", "Enable", 0)) return;
    if (!RiotGuiBridgeAvailable()) {
        Log("Gui: this build has no Dear ImGui (Vendor/imgui was not there when it was built), so there is no window");
        return;
    }
    Hotkey = IniInt("Gui", "Key", VK_INSERT);
    RiotInputWatchForGui();
    Status.Version = RiotFixVersion;
    Status.Game = GameName(CurrentGame);
    Status.ShowFps = IniInt("Gui", "ShowFps", 0) != 0;
    static const RiotDeviceHooks Hooks = { GuiCreated, GuiBeforeReset, GuiAfterReset, GuiBeforePresent };
    if (RiotDeviceWatch(&Hooks)) Log("Gui ([Gui] Enable): waiting for the device");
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
