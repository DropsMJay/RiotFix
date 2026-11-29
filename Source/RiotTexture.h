/*
 * RiotTexture - the game's texture loading
 *
 * Licence: MIT
 */
#ifndef RiotTextureHeader
#define RiotTextureHeader

#include "RiotTextureFormat.h"

/* Reads [Textures] from RiotFix.ini and hooks the texture reader of CurrentGame. */
void RiotTextureApply(void);

/* A texture RiotFix carries itself (blocks top row first, as in a .dds) is what the game reads for resource Id, unless a
 * loose file already replaces it. Image must stay valid for the whole run. Call after RiotTextureApply.
 * Declared, when not 0, is the width and height the texture object is made to report once the game has made the texture
 * (the sprite drawing divides by them to get texture coordinates, so a page declared half its size is sampled twice as
 * widely by the same glyph table). The picture itself keeps its real size. */
void RiotTextureProvide(unsigned long Id, const TextureImage *Image, const char *Name, unsigned Declared);

#endif
