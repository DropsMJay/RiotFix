/*
 * RiotTextureFormat - the game's texture chunk and the .dds files that replace it
 *
 * Pure data code with no Windows calls, so it can be tested outside the game (Scripts/TextureFormatTest.c).
 *
 * Licence: MIT
 */
#ifndef RiotTextureFormatHeader
#define RiotTextureFormatHeader

#include <stddef.h>

/* The 48-byte header the game's texture reader consumes, in 32-bit words. */
enum { TextureHeaderBytes = 48 };

/* The block-compressed image of a .dds file: the first mip level only. */
typedef struct {
    unsigned Width, Height;
    unsigned Bpp;                 /* 4 = BC1 / DXT1, 8 = BC3 / DXT5 */
    unsigned Type;                /* the chunk's type word: 2 = DXT1, 3 = DXT5 */
    const unsigned char *Blocks;  /* inside the file buffer */
    size_t BlockBytes;
} TextureImage;

/* Reads a .dds (classic header with the FourCC DXT1 or DXT5, or the DX10 header for BC1 / BC3). Returns 1 and
 * fills Image, or returns 0 with Problem naming why not. Width and height must be multiples of 4, 4 to 4096. */
int TextureReadDds(const unsigned char *File, size_t Size, TextureImage *Image, const char **Problem);

/* Size of the chunk TextureBuildChunk writes: the header and the blocks. */
size_t TextureChunkSize(const TextureImage *Image);

/* Writes the chunk the game's reader takes: Original's header with only what depends on the image changed (width,
 * height, bytes per row, bits per pixel and the type word - and, only when the format changes, the alpha bits), then the
 * blocks. FlipRows turns the picture upside down inside the blocks, without recompressing. */
void TextureBuildChunk(const unsigned char *Original, const TextureImage *Image, int FlipRows, unsigned char *Chunk);

/* "5_0457.dds" -> id 0x00050457 (package in decimal, resource in hexadecimal, as the editor writes it). */
int TextureParseName(const char *Name, unsigned long *Id);

#endif
