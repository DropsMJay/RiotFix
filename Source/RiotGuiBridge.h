/*
 * RiotGuiBridge - the only place that knows Dear ImGui
 *
 * Dear ImGui is C++; RiotFix is C. This header is the whole of what the C side sees, so the C++ stays in one
 * file (RiotGuiBridge.cpp) and a build without Dear ImGui links RiotGuiStub.c in its place.
 *
 * Licence: MIT
 */
#ifndef RiotGuiBridgeHeader
#define RiotGuiBridgeHeader

#ifdef __cplusplus
extern "C" {
#endif

/* One size the adapter lists. */
typedef struct { int Width, Height; } RiotGuiMode;

/* What the window shows; filled by the C side, read here. */
typedef struct {
    const char *Version;
    const char *Game;
    int JustOpened;               /* 1 for the first frame after the window was opened; the C side clears it */
    int ShowFps;                  /* 1 = the frame rate is shown in a corner, with the window shut as well */
    int ShowGraph;                /* 1 = the frame time graph is shown under it, with the window shut as well */
    int DisplayAvailable;         /* 1 when the saved display type and size can be read and written */
    int Windowed, Width, Height;  /* what is saved now (Windowed: 1 = window, 0 = full screen) */
    const RiotGuiMode *Modes;     /* what the adapter lists */
    int ModeCount;
    const char *Message;          /* result of the last save, or NULL */
} RiotGuiStatus;

/* What the window can ask the C side to do. */
typedef struct {
    int  (*SaveDisplay)(int Windowed, int Width, int Height);   /* 1 = saved */
    void (*SetShowFps)(int Show);
    void (*SetShowGraph)(int Show);
    void (*ReloadIni)(void);                                    /* the live settings are read from RiotFix.ini again */
    void (*SaveIni)(void);                                      /* the live settings are written into RiotFix.ini */
    int  (*PresetCount)(void);                                  /* 0.6.62a: the presets in the Presets folder */
    const char *(*PresetName)(int Index);
    const char *(*PresetNote)(int Index);
    void (*ApplyPreset)(int Index);                             /* writes the preset into RiotFix.ini; the result is in Status.Message */
} RiotGuiActions;

int  RiotGuiBridgeAvailable(void);                    /* 1 when built with Dear ImGui, 0 for the stub */
int  RiotGuiBridgeInit(void *Device, void *Window);   /* 1 on success */
void RiotGuiBridgeShutdown(void);
void RiotGuiBridgeBeforeReset(void);                  /* drop the device objects */
void RiotGuiBridgeAfterReset(int Succeeded);          /* make them again */
/* Feeds a window message to Dear ImGui. Returns 1 when the message is to be kept from the game: only while the
 * window is open, and only for mouse or keyboard messages Dear ImGui wants for itself. */
int  RiotGuiBridgeMessage(void *Window, unsigned Message, unsigned long WParam, long LParam, int Open);
/* The mouse, as the game's own DirectInput device reads it: counts of movement, wheel counts (120 to a notch) and
 * buttons (bit 7 set = down). The Win32 backend reads the system cursor, which the game keeps in the middle of the
 * screen, so the window's cursor is kept here instead, from these. */
void RiotGuiBridgeMouse(long Dx, long Dy, long Wheel, const unsigned char *Buttons, int ButtonCount);
/* Builds and draws one frame, inside its own BeginScene/EndScene: the window when Open is 1, and the frame rate
 * when Status->ShowFps is 1. Does nothing when the device is not usable. */
void RiotGuiBridgeFrame(void *Device, const RiotGuiStatus *Status, const RiotGuiActions *Actions, int Open);

#ifdef __cplusplus
}
#endif
#endif
