/*
 * RiotButtons - controller-button glyphs drawn by the game's own text
 *
 * The retail PC fonts hold no button icons. This module gives them some: the artwork lives inside the DLL (one page
 * for all the controller families, made by Scripts/ButtonAtlas.py), the game is handed it as the texture 5_014c - a 64x64 sheet
 * of Xbox buttons that the PC data carries and nothing uses - and every font gets one more page that points at it,
 * with one glyph record per button. A hint that carries the glyph's code then draws the icon.
 *
 * Licence: MIT
 */
#ifndef RiotButtonsHeader
#define RiotButtonsHeader

/* Where one input's icon is in the atlas, in game units: Shrink texels of the page each (see ButtonAtlas). */
typedef struct {
    unsigned char Input;     /* the pad's input number (the enum of RiotPad.c) */
    unsigned char X, Y;
    unsigned char Width, Height;
} ButtonGlyph;

/* The numbering RiotPad.c uses for the family of the pad in the hand. */
enum { ButtonFamilyXbox = 1, ButtonFamilyPlayStation = 2, ButtonFamilyNintendo = 3 };

/* One family's icons: which inputs have one, and where. */
typedef struct {
    const char *Name;
    unsigned FamilyIndex;
    const ButtonGlyph *Glyphs;
    unsigned GlyphCount;
} ButtonFamilyArt;

/* The one page every family shares (the game is handed one texture, and the family of the pad is not known when the
 * fonts are made). */
typedef struct {
    unsigned Size;                      /* the page is Size x Size texels */
    unsigned Shrink;                    /* texels per game unit: the game is told the page is Size / Shrink wide, so an icon
                                           of N units is drawn N units wide yet samples N * Shrink texels (1 = no trick) */
    const unsigned char *Blocks;        /* BC3, top row first */
    unsigned BlockBytes;
    const ButtonFamilyArt *Families;
    unsigned FamilyCount;
} ButtonAtlas;

extern const ButtonAtlas ButtonArt;

/* The code a family's glyph for Input answers to: 0xE300 + 0x100 * family + input. That is clear of the console's own
 * codes (0xE000 + input) and of the names RiotPad spells (0xE200 + input), so no font and no keyboard key shares one. */
enum { ButtonCodeBase = 0xE300, ButtonCodeFamilyStride = 0x100 };

/* Hooks the fonts and hands the texture over. Call once, after RiotTextureApply (it only patches memory). */
void RiotButtonsApply(void);

/* The code to put in a hint so that the fonts draw Input's icon for this family, or 0 when there is no such icon (the
 * family has no artwork yet, or the fonts could not be patched). */
unsigned RiotButtonCode(int FamilyIndex, int Input);

#endif
