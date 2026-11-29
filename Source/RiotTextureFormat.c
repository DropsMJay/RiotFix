/*
 * RiotTextureFormat - the game's texture chunk and the .dds files that replace it
 *
 * The chunk is the 48-byte header and the pixel blocks of the game's .tdu texture (see Docs/Textures.md). The blocks
 * are ordinary DXT1 / DXT5 blocks. Turning a picture upside down without recompressing it takes two steps: the rows
 * of blocks go in reverse order, and inside every block the four rows of pixels do too.
 *   DXT1 block, 8 bytes:  two 16-bit colours, then 4 bytes of 2-bit indices, one byte per row of pixels.
 *   DXT5 block, 16 bytes: two alpha bytes, then 48 bits of 3-bit alpha indices (a row of four is 12 bits, rows from
 *                         the low bits up), then the same 8 bytes as DXT1 for the colour.
 *
 * Licence: MIT
 */
#include "RiotTextureFormat.h"
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

static unsigned ReadWord(const unsigned char *At) {
    return (unsigned)At[0] | (unsigned)At[1] << 8 | (unsigned)At[2] << 16 | (unsigned)At[3] << 24;
}
static void WriteWord(unsigned char *At, unsigned Value) {
    At[0] = (unsigned char)Value; At[1] = (unsigned char)(Value >> 8); At[2] = (unsigned char)(Value >> 16); At[3] = (unsigned char)(Value >> 24);
}

int TextureReadDds(const unsigned char *File, size_t Size, TextureImage *Image, const char **Problem) {
    const char *Unused; if (!Problem) Problem = &Unused;
    if (Size < 128 || memcmp(File, "DDS ", 4) || ReadWord(File + 4) != 124) { *Problem = "not a .dds file"; return 0; }
    const unsigned Height = ReadWord(File + 12), Width = ReadWord(File + 16), PixelFlags = ReadWord(File + 80), FourCC = ReadWord(File + 84);
    size_t Offset = 128; unsigned Format = 0;   /* 1 = BC1, 3 = BC3 */
    if (!(PixelFlags & 4)) { *Problem = "not a compressed .dds (only BC1 / DXT1 and BC3 / DXT5 are accepted)"; return 0; }
    if (FourCC == 0x31545844u) Format = 1;                  /* "DXT1" */
    else if (FourCC == 0x35545844u) Format = 3;             /* "DXT5" */
    else if (FourCC == 0x30315844u) {                       /* "DX10": DXGI_FORMAT_BC1_UNORM 71, BC3_UNORM 77 */
        if (Size < 148) { *Problem = "truncated DX10 header"; return 0; }
        const unsigned Dxgi = ReadWord(File + 128); Offset = 148;
        if (Dxgi == 71) Format = 1; else if (Dxgi == 77) Format = 3;
    }
    if (!Format) { *Problem = "format is not BC1 / DXT1 or BC3 / DXT5"; return 0; }
    if (Width < 4 || Height < 4 || Width > 4096 || Height > 4096 || Width % 4 || Height % 4) { *Problem = "size must be a multiple of 4, from 4 to 4096"; return 0; }
    const size_t BlockSize = Format == 1 ? 8 : 16, Bytes = (size_t)(Width / 4) * (Height / 4) * BlockSize;
    if (Size - Offset < Bytes) { *Problem = "the file is shorter than its first mip level"; return 0; }
    Image->Width = Width; Image->Height = Height; Image->Bpp = Format == 1 ? 4 : 8; Image->Type = Format == 1 ? 2 : 3;
    Image->Blocks = File + Offset; Image->BlockBytes = Bytes;
    return 1;
}

size_t TextureChunkSize(const TextureImage *Image) { return TextureHeaderBytes + Image->BlockBytes; }

static void FlipBlock(const unsigned char *In, unsigned char *Out, int Alpha) {
    if (Alpha) {
        unsigned long long Bits = 0, Flipped = 0;
        for (int Index = 0; Index < 6; Index++) Bits |= (unsigned long long)In[2 + Index] << (8 * Index);
        for (int Row = 0; Row < 4; Row++) Flipped |= ((Bits >> (12 * Row)) & 0xFFF) << (12 * (3 - Row));
        Out[0] = In[0]; Out[1] = In[1];
        for (int Index = 0; Index < 6; Index++) Out[2 + Index] = (unsigned char)(Flipped >> (8 * Index));
        In += 8; Out += 8;
    }
    Out[0] = In[0]; Out[1] = In[1]; Out[2] = In[2]; Out[3] = In[3];
    Out[4] = In[7]; Out[5] = In[6]; Out[6] = In[5]; Out[7] = In[4];
}

void TextureBuildChunk(const unsigned char *Original, const TextureImage *Image, int FlipRows, unsigned char *Chunk) {
    memcpy(Chunk, Original, TextureHeaderBytes);
    const unsigned OriginalType = ReadWord(Original + 0x20);
    WriteWord(Chunk + 0x00, Image->Width);
    WriteWord(Chunk + 0x04, Image->Height);
    WriteWord(Chunk + 0x08, Image->Width * Image->Bpp / 8);
    WriteWord(Chunk + 0x0C, Image->Bpp);
    WriteWord(Chunk + 0x20, Image->Type);
    /* Another format than the original's: its alpha bits and the "compressed" flag are not the original's either. 4 is
     * what every DXT5 texture of the first game's menus carries (measured), 0 what its DXT1 ones do. */
    if (OriginalType != Image->Type) {
        WriteWord(Chunk + 0x10, Image->Type == 3 ? 4 : 0);
        WriteWord(Chunk + 0x18, ReadWord(Original + 0x18) | 0x200);
    }
    unsigned char *Out = Chunk + TextureHeaderBytes;
    if (!FlipRows) { memcpy(Out, Image->Blocks, Image->BlockBytes); return; }
    const size_t BlockSize = Image->Type == 2 ? 8 : 16, PerRow = (size_t)(Image->Width / 4), Rows = (size_t)(Image->Height / 4);
    for (size_t Row = 0; Row < Rows; Row++) {
        const unsigned char *In = Image->Blocks + (Rows - 1 - Row) * PerRow * BlockSize;
        for (size_t Column = 0; Column < PerRow; Column++) FlipBlock(In + Column * BlockSize, Out + (Row * PerRow + Column) * BlockSize, Image->Type == 3);
    }
}

int TextureParseName(const char *Name, unsigned long *Id) {
    char *End;
    const unsigned long Package = strtoul(Name, &End, 10);
    if (End == Name || *End != '_' || Package == 0 || Package > 0xFFFF) return 0;
    const char *Digits = End + 1;
    const unsigned long Index = strtoul(Digits, &End, 16);
    if (End == Digits || End - Digits > 4 || Index > 0xFFFF) return 0;
    if (strlen(End) != 4 || tolower((unsigned char)End[0]) != '.' || tolower((unsigned char)End[1]) != 'd' ||
        tolower((unsigned char)End[2]) != 'd' || tolower((unsigned char)End[3]) != 's') return 0;
    *Id = (Package << 16) | Index;
    return 1;
}
