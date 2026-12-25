/*
 * RiotMaterialGuard - a crash guard for the model draw of Ties That Bind
 *
 * The crash. SufferingTTB.exe+0x95175 (VA 0x495175), an access violation reading address 0xC, seen in play when an enemy grabs the
 * character and the button sequence starts (log and dump of 0.6.77g). Read from the dump and from the decompiled code (Ghidra, by the user):
 *   - FUN_00496D20 draws one model instance (thiscall; the instance is its "this"). It calls FUN_00494FA0 once, at 0x49715C, a stdcall of
 *     15 arguments (RET 0x3C): the instance is the 14th and the first is the model's list of batches.
 *   - FUN_00494FA0 goes through the batches (the list has the count at +8 and the array at +0xC, 0x1C bytes each) and, for each one, takes
 *     the material from the instance's material table: instance + 0xC4 is the table, the table's +4 an array of 12-byte entries, and the
 *     material is the pointer at +8 of the entry the batch's index (at batch +4) names. It reads the material's field +0xC at 0x495175.
 *   - In the dump the table had 1 entry and its pointer was 0: the batch asked for entry 0 and there was no material.
 *   - The game itself calls such a table not ready (FUN_0044B2A0 and FUN_0044B0C0 both answer "1, not ready" for an entry whose pointer is 0),
 *     and FUN_00496D20 does not draw a model whose table is not ready, but only when it runs that check: it is skipped when the instance
 *     already has the bit 0x400 in its word at +8, or when its fifth argument is not 0.
 *   - FUN_0044B170 (the release) clears every material pointer of a table when its use count (the short at table+0x10) reaches 0.
 * NOT proven: which release leaves an instance with its bit 0x400 and an emptied table.
 *
 * What this does. The call at 0x49715C goes to a function of this module with the same 15 arguments. For each batch it looks up the
 * material the way the game does, and when that pointer is 0 it does not call the game's drawing function for this instance in this
 * frame (the game's own answer for a table that is not ready). That function takes the model's resource and gives it back inside itself,
 * so nothing is left unbalanced by not calling it. It writes nothing to the game. The first 20 times, and then every 100th, a line
 * [materialguard] says which instance, table and batch it was, the table's use count and the instance's flag words, to find the cause.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotMaterialGuard.h"
#include <string.h>

typedef void (__stdcall *DrawBatchesType)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
static DrawBatchesType OriginalDraw;
static const DWORD DrawBatchesFunction = 0x494FA0, DrawBatchesCall = 0x49715C;
static volatile LONG SkippedCount;

static int Read32(DWORD Address, DWORD *Value) {
    SIZE_T Got = 0;
    return Address >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(size_t)Address, Value, sizeof *Value, &Got) && Got == sizeof *Value;
}

/* 1 when a batch of the list asks for a material that the instance's table does not hold; the batch and the table are described for the log. */
static int MissingMaterial(DWORD Batches, DWORD Instance, DWORD *Table, DWORD *Entries, DWORD *Index, DWORD *Which) {
    DWORD Count = 0, Array = 0;
    if (!Instance || !Batches || !Read32(Instance + 0xC4, Table) || !*Table) return 0;
    if (!Read32(Batches + 8, &Count) || !Read32(Batches + 0xC, &Array) || Count > 4096 || !Array) return 0;
    DWORD Total = 0, Items = 0;
    if (!Read32(*Table + 0xC, &Total) || !Read32(*Table + 4, &Items) || !Items) return 0;
    *Entries = Total;
    for (DWORD Batch = 0; Batch < Count; Batch++) {
        DWORD Slot = 0, Material = 0;
        if (!Read32(Array + Batch * 0x1C + 4, &Slot) || Slot >= Total) continue;   /* an index outside the table is not what was seen: left alone */
        if (!Read32(Items + 8 + Slot * 12, &Material)) continue;
        if (Material == 0) { *Index = Slot; *Which = Batch; return 1; }
    }
    return 0;
}

static void __stdcall GuardedDraw(DWORD A1, DWORD A2, DWORD A3, DWORD A4, DWORD A5, DWORD A6, DWORD A7, DWORD A8, DWORD A9, DWORD A10, DWORD A11, DWORD A12,
                                  DWORD A13, DWORD A14, DWORD A15) {
    DWORD Table = 0, Entries = 0, Index = 0, Which = 0;
    if (MissingMaterial(A1, A14, &Table, &Entries, &Index, &Which)) {
        const LONG Number = InterlockedIncrement(&SkippedCount);
        if (Number <= 20 || Number % 100 == 0) {
            DWORD Uses = 0, Word2 = 0, Word3 = 0;
            Read32(Table + 0x10, &Uses); Read32(A14 + 8, &Word2); Read32(A14 + 0xC, &Word3);
            Log("[materialguard] draw %ld skipped: instance %08lX, material table %08lX (%lu entr%s, use count word %08lX), batch %lu wants entry %lu, whose material is empty; the instance's words +8 %08lX (bit 0x400 %s), +C %08lX",
                (long)Number, (unsigned long)A14, (unsigned long)Table, (unsigned long)Entries, Entries == 1 ? "y" : "ies", (unsigned long)Uses, (unsigned long)Which,
                (unsigned long)Index, (unsigned long)Word2, (Word2 & 0x400) ? "on" : "off", (unsigned long)Word3);
        }
        return;
    }
    OriginalDraw(A1, A2, A3, A4, A5, A6, A7, A8, A9, A10, A11, A12, A13, A14, A15);
}

void RiotMaterialGuardApply(void) {
    if (CurrentGame != GameTTB) return;
    if (!IniInt("General", "MaterialGuard", 1)) { Log("Material guard: off"); return; }
    OriginalDraw = (DrawBatchesType)(size_t)DrawBatchesFunction;
    const int Ok = RedirectCall(DrawBatchesCall, DrawBatchesFunction, (DWORD)(size_t)GuardedDraw);
    Log("Material guard: the model draw (FUN_00494FA0) is skipped for an instance whose material table has an empty entry a batch asks for: %s", Ok ? "ok" : "FAILED (unexpected bytes)");
}
