/*
 * RiotAimAssist - turns on the auto-targeting the level library already carries
 *
 * Facts, from reading Suffering.rfl (Ghidra, image base 0x6DB00000 there) and from the running game; the offsets are
 * from the start of the library, whatever address it was loaded at:
 * - The library has a flags word at +0x17AC6C. One place tests its bit 0x40, at +0x284E6, inside the weapon
 *   controller's update (+0x28490). No instruction in the library sets or clears that bit (the only write to the
 *   word ORs 0x400), so the bit comes from the data or from outside the library, and in the retail game it is off.
 * - With the bit off, the update aims the weapon at the point where the crosshair's ray ends (+0x9E230) and hands the
 *   weapon no target. With it on, a target handle the controller keeps at +0xC is used instead, and the aim point is
 *   that object's position (+0x9E0F0). The weapon's fire routine (+0x127B30) then tests the point against a cone.
 * - Setting the bit by hand in a running game (Cheat Engine, +0x17AC6C |= 0x40) made the aim assist work. That is
 *   the whole of the evidence that the bit is the switch; what else reads it from outside the library is not known.
 * Not facts: the target finder (+0x4AD20, called by the update before it reads the handle) was read as "a ray, and if
 * it hits nothing valid a search in a cone", from the shape of its decompile, whose arithmetic is garbled.
 *
 * What this does: when [Controller] AimAssist is on, or off (0 keeps the bit clear, and logs if it was ever found set), waits for the library to load, checks that the test at +0x284E6
 * is the one expected (which also proves the flags word is where it was measured, since the instruction names it),
 * and sets the bit. The word is looked at every frame afterwards and the bit put back if something clears it, which
 * is also written to the log, so whether anything does is learned rather than assumed.
 * Ties That Bind (read in Ghidra, SufferingTTB.rfl, image base 0x6DD00000): the flags word is at +0x1B10A0 and its
 * bit 0x40 is tested in two places, both on the weapon component's class (hash -0x68EF27EA, the same as in the
 * first game). +0x20EF6 is inside the weapon controller's update (FUN_6DD20EA0), shaped exactly like the first game's:
 * bit off, no target and the point is where the crosshair's ray ends; bit on, the target handle at controller+0xC
 * gives the point. +0x2A102 is inside the target finder (FUN_6DD2A0A0), which releases its handle at +0x718 and
 * returns when the bit is off, so there the same bit is also what lets the finder search at all. That the bit
 * works as a switch in this game is a deduction from the two tests; the play test is the proof.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotAimAssist.h"
#include "RiotSystem.h"
#include <string.h>

typedef struct {
    DWORD Flags;   /* .rfl offset of the flags word */
    DWORD Test;    /* .rfl offset of "test byte ptr [Flags], 0x40", which names the word */
    DWORD Other;   /* a second such test, or 0 (looked at and logged, never required) */
    const char *Module;
} AimAssistAddresses;

static const AimAssistAddresses Addresses[GameCount] = {
    [GamePIH] = { 0x17AC6C, 0x284E6, 0, "Suffering.rfl" },
    [GameTTB] = { 0x1B10A0, 0x20EF6, 0x2A102, "SufferingTTB.rfl" },
};

enum { TargetingBit = 0x40, MostLogged = 5 };

static const AimAssistAddresses *A;
static volatile DWORD *Flags;
static int Wanted;   /* [Controller] iAimAssist: 1 keeps the bit on, 0 keeps it off */

static void AimAssistFrame(void) {
    static int Refused, Cleared;
    if (Refused) return;
    if (!Flags) {
        const HMODULE Rfl = RflModule();
        if (!Rfl) return;
        const DWORD Base = (DWORD)(size_t)Rfl, Word = Base + A->Flags;
        /* F6 05 <address> 40: the loader has fixed the address up, so it is where the word really is. */
        unsigned char Test[7] = { 0xF6, 0x05, 0, 0, 0, 0, TargetingBit };
        memcpy(Test + 2, &Word, 4);
        if (!BytesAre(Base + A->Test, Test, sizeof Test) || IsBadWritePtr((void *)(size_t)Word, 4)) {
            Refused = 1;
            Log("Aim assist: the library is not the one it was measured in (no test of the targeting bit at +0x%lX), so nothing was changed",
                (unsigned long)A->Test);
            return;
        }
        Flags = (volatile DWORD *)(size_t)Word;
        Log("Aim assist: the library's flags word is at %s+0x%lX and holds 0x%lX", A->Module, (unsigned long)A->Flags, (unsigned long)*Flags);
        if (A->Other) Log("Aim assist: the second test of the bit at +0x%lX is %s", (unsigned long)A->Other,
                          BytesAre(Base + A->Other, Test, sizeof Test) ? "the one expected" : "NOT the one expected");
    }
    if (!Wanted) {
        /* Off means off: the bit is kept clear, and the log says whenever it was found set, which would mean the game
         * (or something else) turns the assist on by itself - in the retail game the word was measured with it off. */
        if (!(*Flags & TargetingBit)) return;
        const DWORD Before = *Flags;
        *Flags = Before & ~(DWORD)TargetingBit;
        if (!Cleared++) Log("Aim assist: the targeting bit (0x40) was on without RiotFix and is now off (the word held 0x%lX)", (unsigned long)Before);
        else if (Cleared <= MostLogged) Log("Aim assist: the targeting bit was on again (the word held 0x%lX); cleared again, %d time(s) so far", (unsigned long)Before, Cleared - 1);
        return;
    }
    if (*Flags & TargetingBit) return;
    const DWORD Before = *Flags;
    *Flags = Before | TargetingBit;
    if (!Cleared++) Log("Aim assist: the targeting bit (0x40) was off and is now on (the word held 0x%lX)", (unsigned long)Before);
    else if (Cleared <= MostLogged) Log("Aim assist: something cleared the targeting bit again (the word held 0x%lX); set again, %d time(s) so far", (unsigned long)Before, Cleared - 1);
}

void RiotAimAssistApply(void) {
    if (CurrentGame == GameUnknown) return;
    Wanted = IniInt("Controller", "AimAssist", 0);
    A = &Addresses[CurrentGame];
    if (!A->Flags) { Log("Aim assist: not measured for %s, so nothing was changed", GameName(CurrentGame)); return; }
    RiotTimingOnFrame(AimAssistFrame);
    Log("Aim assist ([Controller] AimAssist): %s, waiting for the level library", Wanted ? "on" : "off (the targeting bit is kept clear)");
}
