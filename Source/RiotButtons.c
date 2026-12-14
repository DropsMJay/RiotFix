/*
 * RiotButtons - controller-button glyphs drawn by the game's own text
 *
 * Facts, from reading the executable (PIH) and from the running game (Docs/Textures.md, "Font pages"):
 * - A font object keeps its pages as resource ids at +0x224 (count at +0x228 and +0x22C), a table of rows at +0x230
 *   (count +0x234 and +0x238; a row is four bytes: u16 y, signed byte vertical offset, byte height), and its glyph
 *   records at +0x23C. A record is 14 bytes: +0 next in the hash chain, +4 u16 code, +6 u16 row, +8 u16 x, +0xA and
 *   +0xB bytes (bit 7 of +0xA: untinted), +0xC width, +0xD page. The chains start at +0x24, 128 of them, bucket
 *   (code * 3) & 0x7F, and a new record is put at the head of its chain, as the loader does.
 * - The loader of a font is 0x488F90, called from one place (0x4894F9). The font's arrays come from the game's heap
 *   (0x4E4910, size as the second argument; freed with 0x4E4A40), and the game frees them itself when it unloads the
 *   font, and releases every page id on the way - so a page added here is released properly.
 * - 5_014c, a 64x64 sheet of Xbox buttons, is in the PC package and nothing refers to it.
 *
 * What this does: after the game has read a font, the font gets one more page, 5_014c, whose texture RiotTexture
 * answers with the atlas carried in this DLL (Source/RiotButtonAtlas.c, made by Scripts/ButtonAtlas.py), and one
 * glyph record per icon of every family (the family of the pad is not known yet when the fonts are made, so all are
 * added; RiotPad puts the codes of the one in the hand in its hints). A glyph is drawn at (its size in the table) x
 * (the text scale); the page is declared half its size so that the table's units sample twice as many texels.
 *
 * Proven in play (0.6.28g to j): the game loads the added page by itself, the icons draw, and the declared size works.
 * Not yet proven: that it survives a reset of the device, and the Xbox art.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotButtons.h"
#include "RiotTexture.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    DWORD LoaderCall;   /* the call to the font loader inside the font's chunk reader */
    DWORD Loader;       /* the font loader */
    DWORD Alloc;        /* the game's heap: void *Alloc(0, size) */
    DWORD Free;         /* and Free(pointer) */
} ButtonAddresses;

static const ButtonAddresses Addresses[GameCount] = {
    [GamePIH] = { 0x4894F9, 0x488F90, 0x4E4910, 0x4E4A40 },
    /* Ties That Bind (read in Ghidra): the font reader is FUN_0048EFC0, called from one place (0x48F4FE), and it lays
       a font out as the first game's does - pages +0x224, rows +0x230, glyphs +0x23C of 14 bytes, the chains at +0x24
       by (code * 3) & 0x7F, new records at the head. The game's heap is FUN_00510830 (0, size), which starts with
       sub esp,0x80, and the CRT's free through the thunk the code calls at 0x510960. */
    [GameTTB] = { 0x48F4FE, 0x48EFC0, 0x510830, 0x510960 },
};

enum {
    FontId = 0x04, FontBuckets = 0x24,
    FontPages = 0x224, FontPageCount = 0x228, FontPageDrawCount = 0x22C,
    FontRows = 0x230, FontRowCount = 0x234, FontRowLimit = 0x238,
    FontGlyphs = 0x23C, FontGlyphCount = 0x240,
    GlyphBytes = 14, GlyphUntinted = 0x80,
    MostRows = 0x4000
};

static const DWORD ButtonPageId = 0x0005014C;

typedef DWORD (ThisCall *FontLoaderType)(void *Font, void *Stream);
typedef void *(*GameAllocType)(DWORD Zero, DWORD Size);
typedef void (*GameFreeType)(void *Block);

static FontLoaderType OriginalLoader;
static GameAllocType GameAlloc;
static GameFreeType GameFree;
static const ButtonAtlas *Atlas;
static DWORD GlyphTotal;                 /* the icons of every family */
static TextureImage AtlasImage;
static int IconOffset;
static volatile LONG Patched;

static DWORD Get(const unsigned char *Font, int Offset) { DWORD Value; memcpy(&Value, Font + Offset, 4); return Value; }
static void Put(unsigned char *Font, int Offset, DWORD Value) { memcpy(Font + Offset, &Value, 4); }

/* The font has just been read: give it the page, the rows and the glyphs. Anything that does not look as measured is
   left exactly as the game made it. */
static void AddButtonPage(unsigned char *Font) {
    const DWORD Id = Get(Font, FontId);
    const DWORD Pages = Get(Font, FontPages), PageCount = Get(Font, FontPageCount);
    const DWORD Rows = Get(Font, FontRows), RowCount = Get(Font, FontRowCount);
    const DWORD Glyphs = Get(Font, FontGlyphs);
    if (!Pages || !Rows || !Glyphs || PageCount < 1 || PageCount > 16 || PageCount != Get(Font, FontPageDrawCount) ||
        RowCount < 1 || RowCount != Get(Font, FontRowLimit) || RowCount + GlyphTotal > MostRows) {
        Log("Buttons: font %lu_%04lX does not look as expected (pages %lu/%lu, rows %lu/%lu); left alone", Id >> 16, Id & 0xFFFF,
            PageCount, Get(Font, FontPageDrawCount), RowCount, Get(Font, FontRowLimit));
        return;
    }
    const DWORD *Existing = (const DWORD *)(size_t)Pages;
    for (DWORD Index = 0; Index < PageCount; Index++) if (Existing[Index] == ButtonPageId) return;   /* already done */

    const DWORD Added = GlyphTotal;
    DWORD *NewPages = GameAlloc(0, (PageCount + 1) * 4);
    unsigned char *NewRows = GameAlloc(0, (RowCount + Added) * 4);
    unsigned char *Records = GameAlloc(0, Added * GlyphBytes);
    if (!NewPages || !NewRows || !Records) { Log("Buttons: no memory for font %lu_%04lX", Id >> 16, Id & 0xFFFF); return; }

    memcpy(NewPages, Existing, PageCount * 4);
    NewPages[PageCount] = ButtonPageId;
    memcpy(NewRows, (const void *)(size_t)Rows, RowCount * 4);
    memset(Records, 0, Added * GlyphBytes);

    DWORD Linked = 0;
    for (unsigned FamilyNumber = 0; FamilyNumber < Atlas->FamilyCount; FamilyNumber++) {
        const ButtonFamilyArt *Family = &Atlas->Families[FamilyNumber];
        for (unsigned Number = 0; Number < Family->GlyphCount; Number++) {
            const DWORD Index = Linked;
            const ButtonGlyph *Glyph = &Family->Glyphs[Number];
            const unsigned short Code = (unsigned short)RiotButtonCode((int)Family->FamilyIndex, Glyph->Input);
            const unsigned short Row = (unsigned short)(RowCount + Index), X = Glyph->X, Y = Glyph->Y;
            unsigned char *RowBytes = NewRows + (size_t)Row * 4;
            memcpy(RowBytes, &Y, 2); RowBytes[2] = (unsigned char)(signed char)IconOffset; RowBytes[3] = Glyph->Height;
            unsigned char *Record = Records + (size_t)Index * GlyphBytes;
            memcpy(Record + 4, &Code, 2); memcpy(Record + 6, &Row, 2); memcpy(Record + 8, &X, 2);
            Record[0xA] = GlyphUntinted;   /* white, with the text's alpha; the two spacing fields stay 0 */
            Record[0xB] = 0;
            Record[0xC] = Glyph->Width;
            Record[0xD] = (unsigned char)PageCount;
            const DWORD Bucket = ((DWORD)Code * 3) & 0x7F;
            const DWORD Head = Get(Font, FontBuckets + (int)Bucket * 4);
            memcpy(Record, &Head, 4);
            Put(Font, FontBuckets + (int)Bucket * 4, (DWORD)(size_t)Record);
            Linked++;
        }
    }

    Put(Font, FontPages, (DWORD)(size_t)NewPages);
    Put(Font, FontPageCount, PageCount + 1); Put(Font, FontPageDrawCount, PageCount + 1);
    Put(Font, FontRows, (DWORD)(size_t)NewRows);
    Put(Font, FontRowCount, RowCount + Added); Put(Font, FontRowLimit, RowCount + Added);
    GameFree((void *)(size_t)Pages);
    GameFree((void *)(size_t)Rows);
    InterlockedIncrement(&Patched);
    Log("Buttons: font %lu_%04lX got page %lu (%lu_%04lX) and %lu glyph(s): rows %lu -> %lu",
        Id >> 16, Id & 0xFFFF, PageCount, ButtonPageId >> 16, ButtonPageId & 0xFFFF, Linked, RowCount, RowCount + Added);
}

static DWORD ThisCall FontLoaderHook(void *Font, void *Stream) {
    const DWORD Result = OriginalLoader(Font, Stream);
    AddButtonPage(Font);
    return Result;
}

unsigned RiotButtonCode(int FamilyIndex, int Input) {
    if (!Atlas) return 0;
    for (unsigned Number = 0; Number < Atlas->FamilyCount; Number++) {
        const ButtonFamilyArt *Family = &Atlas->Families[Number];
        if ((unsigned)FamilyIndex != Family->FamilyIndex) continue;
        for (unsigned Index = 0; Index < Family->GlyphCount; Index++)
            if (Family->Glyphs[Index].Input == Input)
                return ButtonCodeBase + ButtonCodeFamilyStride * (unsigned)FamilyIndex + (unsigned)Input;
    }
    return 0;
}

void RiotButtonsApply(void) {
    if (CurrentGame == GameUnknown || !IniInt("Controller", "ControllerIcons", 1)) return;
    const ButtonAddresses *A = &Addresses[CurrentGame];
    if (!A->Loader) return;
    IconOffset = IniInt("Controller", "ControllerIconOffset", 3);
    if (IconOffset < -32 || IconOffset > 31) IconOffset = 3;

    static const unsigned char AllocStart[] = { 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00 };   /* sub esp,0x80 */
    static const unsigned char FreeStart[] = { 0xFF, 0x25 };                              /* jmp [import] */
    if (!BytesAre(A->Alloc, AllocStart, sizeof AllocStart) || !BytesAre(A->Free, FreeStart, sizeof FreeStart)) {
        Log("Buttons: the game's heap is not where it was measured; no glyphs");
        return;
    }
    GameAlloc = (GameAllocType)A->Alloc;
    GameFree = (GameFreeType)A->Free;
    OriginalLoader = (FontLoaderType)A->Loader;

    /* The atlas is the texture 5_014c from now on; the loader of the texture reads it from here. */
    const ButtonAtlas *Candidate = &ButtonArt;
    GlyphTotal = 0;
    char Families[128] = "";
    for (unsigned Number = 0; Number < Candidate->FamilyCount; Number++) {
        GlyphTotal += Candidate->Families[Number].GlyphCount;
        snprintf(Families + strlen(Families), sizeof Families - strlen(Families), "%s%s %u", Number ? ", " : "",
                 Candidate->Families[Number].Name, Candidate->Families[Number].GlyphCount);
    }
    AtlasImage.Width = AtlasImage.Height = Candidate->Size;
    AtlasImage.Bpp = 8; AtlasImage.Type = 3;
    AtlasImage.Blocks = Candidate->Blocks; AtlasImage.BlockBytes = Candidate->BlockBytes;
    Atlas = Candidate;
    RiotTextureProvide(ButtonPageId, &AtlasImage, "the controller buttons built into RiotFix",
                       Candidate->Shrink > 1 ? Candidate->Size / Candidate->Shrink : 0);

    const int Ok = RedirectCall(A->LoaderCall, A->Loader, (DWORD)(void *)FontLoaderHook);
    Log("Buttons: glyphs (%s; page %ux%u texels declared %ux%u, as %lu_%04lX, vertical offset %d): font loader hook %s",
        Families, Candidate->Size, Candidate->Size, Candidate->Size / Candidate->Shrink, Candidate->Size / Candidate->Shrink,
        ButtonPageId >> 16, ButtonPageId & 0xFFFF, IconOffset, Ok ? "ok" : "FAILED");
    if (!Ok) Atlas = NULL;
}
