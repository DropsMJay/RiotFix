/*
 * RiotGlow - the game's glow: off, on the whole scene, or turned down
 *
 * What the game has. It is a masked glow of lit objects, not a bloom on the whole picture (read in Ghidra, The Suffering,
 * and tried in play with Cheat Engine, 0.6.53 notes; Docs/Graphics.md has the whole account):
 *   FUN_0049D5D0 is the renderer's end-of-frame method, once a frame. It builds the alpha mask of the lit objects (FUN_0049C030,
 *   from the stencil), then, if the debug table's entry 0x39 is not 0, calls FUN_0048D0A0 at 0x49D625 with ecx = 0x5BA0A4,
 *   the glow object, and then puts the scene texture on the back buffer.
 *   FUN_0048D0A0 (a thiscall, nothing on the stack) blurs the scene into three 256 x 256 render targets (the glow object's
 *   fields 4 to 6, made by FUN_0048CCE0) in four passes of seven taps (a hexagon of offsets, weights 0x40 and 0x48 grey), and
 *   draws the last one over the scene.
 *
 * The glow object, a static one at 0x5BA0A4 (dwords): [0] a colour, 0xFFFFFFFF as the exe holds it and as it was in play, passed
 * as the colour of the quad of every pass and of the last one; [1] 2; [2] 0; [3] 0; [4] to [6] the three targets. [3] and [2]
 * both 0 make FUN_0048D0A0 read the debug table's entry 0x39 (read only at 0x49D610 and 0x48D253, found by a search of the
 * code and by the watch of Cheat Engine in play); any other value of either takes the same branch as the entry being 2.
 *
 * Measured in play (Cheat Engine, written while the game ran; the pictures are in the notes of 0.6.53):
 *   - entry 0x39 = 0: no glow at all (the lamps have hard edges). = 1: the game's glow, only round the lit objects. = 2: the
 *     glow acts on the whole scene and the picture blows out. = 3: the same as 1. So the entry is a mode, not a scale.
 *   - [0] = 0xFF808080 with the entry at 1: the halo is much smaller. So [0] works as the glow's intensity. The value stayed
 *     where it was written, the game did not put it back, and in the watch only FUN_0048D0A0 read it (at 0x48D52F once per pass
 *     and 0x48D5B7 once at the end: 4 to 1 in the counts).
 *
 * Not facts: that the glow's blend is additive and so that the colour is a plain gain (the effect of 0xFF808080 is what is
 * seen); that the game never changes [0] or the entry itself in some sequence (the table at 0x58CA70 holds thunks that call
 * methods of the glow object with ecx = 0x5BA0A4 - FUN_0048CDE0 writes [3] - and nothing in the watched scenes called them;
 * [Debug] iLogGlow writes a line whenever the object's fields change, to see it happen).
 *
 * What it does, with the call at 0x49D625 redirected to a function of this module that calls FUN_0048D0A0 itself, so
 * nothing in the engine is patched and the game's own value is put back after each draw:
 *   [AdvancedVideo] iGlow = 0   the glow is not drawn at all (what the entry at 0 does).
 *                         1   the game's own (the default).
 *                         2   the glow on the whole scene: field [2] is 1 during the call, which is the branch the entry at 2 takes.
 *   [AdvancedVideo] fGlowIntensity  0.0 to 1.0, the red, green and blue of [0] multiplied by it during the call (the alpha is
 *                         left as it is). 1.0 is the game's own. It cannot go above the game's 0xFF: a brighter glow needs
 *                         another way, and 2 at 1.0 is already too bright on its own, so a smaller value is the use of both.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotGlow.h"
#include <string.h>

enum { GlowOff = 0, GlowGame = 1, GlowWholeScene = 2 };
enum { ColourField = 0, ModeField = 2, FieldCount = 4, MostLines = 16 };

typedef struct {
    DWORD DrawCall;   /* the one call of the glow's draw function, in the renderer's end-of-frame method */
    DWORD Draw;       /* the glow's draw function: a thiscall with the glow object in ecx, nothing on the stack */
} GlowAddresses;

static const GlowAddresses Addresses[GameCount] = {
    [GamePIH] = { 0x49D625, 0x48D0A0 },
    [GameTTB] = { 0, 0 },   /* not read in this game yet */
};

typedef void (ThisCall *GlowDrawFunctionType)(unsigned *);
static GlowDrawFunctionType OriginalDraw;
static int Mode = GlowGame, Logging;
static float Intensity = 1.0f;
static unsigned Draws, Lines, Seen[FieldCount];
static int SeenKnown;

/* Red, green and blue multiplied by Scale (0 to 1); the alpha is not touched. */
static unsigned ScaleColour(unsigned Colour, float Scale) {
    unsigned Result = Colour & 0xFF000000u;
    for (int Shift = 0; Shift < 24; Shift += 8) {
        float Channel = (float)((Colour >> Shift) & 0xFF) * Scale + 0.5f;
        if (Channel > 255.0f) Channel = 255.0f;
        Result |= (unsigned)Channel << Shift;
    }
    return Result;
}

static void ThisCall GlowDraw(unsigned *Glow) {
    Draws++;
    if (Logging && (!SeenKnown || memcmp(Seen, Glow, sizeof Seen) != 0)) {
        if (Lines < MostLines) {
            Lines++;
            Log("[glow] draw %u: the game's glow object: colour 0x%08X, [1] %u, [2] %u, [3] %u%s", Draws, Glow[0], Glow[1], Glow[2], Glow[3],
                SeenKnown ? " (changed)" : "");
            if (Lines == MostLines) Log("[glow] enough lines written; further changes are not logged");
        }
        memcpy(Seen, Glow, sizeof Seen);
        SeenKnown = 1;
    }
    if (Mode == GlowOff) return;
    const unsigned Colour = Glow[ColourField], Flag = Glow[ModeField];
    if (Intensity < 1.0f) Glow[ColourField] = ScaleColour(Colour, Intensity);
    if (Mode == GlowWholeScene && Flag == 0) Glow[ModeField] = 1;
    OriginalDraw(Glow);
    Glow[ColourField] = Colour;
    Glow[ModeField] = Flag;
}

void RiotGlowApply(void) {
    if (CurrentGame == GameUnknown) return;
    Mode = IniInt("AdvancedVideo", "Glow", GlowGame);
    Intensity = IniFloat("AdvancedVideo", "GlowIntensity", 1.0f);
    Logging = IniInt("Debug", "LogGlow", 0);
    if (Mode < GlowOff || Mode > GlowWholeScene) { Log("Glow: iGlow %d is not 0, 1 or 2; the game's own is used", Mode); Mode = GlowGame; }
    if (!(Intensity >= 0.0f)) Intensity = 0.0f;   /* also a number that is not one */
    if (Intensity > 1.0f) { Log("Glow: fGlowIntensity %g is above 1.0, which is the most the game's colour holds; 1.0 is used", Intensity); Intensity = 1.0f; }
    if (Mode == GlowGame && Intensity >= 1.0f && !Logging) return;   /* the game's own: nothing to install */

    const GlowAddresses *const A = &Addresses[CurrentGame];
    if (!A->DrawCall) { Log("Glow: not available in this game yet"); return; }
    OriginalDraw = (GlowDrawFunctionType)A->Draw;
    Log("Glow: %s, intensity %g%s: %s", Mode == GlowOff ? "off" : Mode == GlowGame ? "the game's own" : "on the whole scene", Intensity,
        Logging ? " (changes of the glow object logged)" : "", RedirectCall(A->DrawCall, A->Draw, (DWORD)GlowDraw) ? "ok" : "FAILED (unexpected call site)");
}
