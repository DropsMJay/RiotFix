/*
 * RiotTexture - the game's texture loading
 *
 * Licence: MIT
 */
#ifndef RiotTextureHeader
#define RiotTextureHeader

#include "RiotTextureFormat.h"

/* Reads [Modding] from RiotFix.ini and hooks the texture reader of CurrentGame. */
void RiotTextureApply(void);

/* A texture RiotFix carries itself (blocks top row first, as in a .dds) is what the game reads for resource Id, unless a
 * loose file already replaces it. Image must stay valid for the whole run. Call after RiotTextureApply.
 * Declared, when not 0, is the width and height the texture object is made to report once the game has made the texture
 * (the sprite drawing divides by them to get texture coordinates, so a page declared half its size is sampled twice as
 * widely by the same glyph table). The picture itself keeps its real size. */
void RiotTextureProvide(unsigned long Id, const TextureImage *Image, const char *Name, unsigned Declared);

/* 0.6.70l: the id (package << 16 | resource) of the texture the calling thread is reading in the game's reader right now, 0 outside it. RiotTextureWatchReads hooks the reader
 * (when nothing else has) and returns 1 when it is hooked; call it before the first texture is made. Used to tell which Direct3D textures belong to which package. */
int RiotTextureWatchReads(void);
unsigned long RiotTextureReadingId(void);

#endif
