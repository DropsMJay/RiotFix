/* Test driver for Source/RiotTextureFormat.c: TextureFormatTest <in.dds> <original header, 48 bytes> <flip 0/1> <out chunk>
 * Scripts/TextureFormatTest.py builds it with the host compiler and checks the result. */
#include "../Source/RiotTextureFormat.h"
#include <stdio.h>
#include <stdlib.h>

static unsigned char *Load(const char *Path, size_t *Size) {
    FILE *File = fopen(Path, "rb"); if (!File) return NULL;
    fseek(File, 0, SEEK_END); *Size = (size_t)ftell(File); fseek(File, 0, SEEK_SET);
    unsigned char *Data = malloc(*Size ? *Size : 1);
    if (fread(Data, 1, *Size, File) != *Size) { fclose(File); return NULL; }
    fclose(File); return Data;
}

int main(int Count, char **Arguments) {
    if (Count == 3 && Arguments[1][0] == 'n') {   /* name test: TextureFormatTest n <file name> */
        unsigned long Id; if (!TextureParseName(Arguments[2], &Id)) { printf("no\n"); return 0; }
        printf("0x%08lX\n", Id); return 0;
    }
    if (Count != 5) return 2;
    size_t DdsSize, HeaderSize;
    unsigned char *Dds = Load(Arguments[1], &DdsSize), *Header = Load(Arguments[2], &HeaderSize);
    if (!Dds || !Header || HeaderSize != TextureHeaderBytes) return 2;
    TextureImage Image; const char *Problem = NULL;
    if (!TextureReadDds(Dds, DdsSize, &Image, &Problem)) { printf("refused: %s\n", Problem); return 1; }
    unsigned char *Chunk = malloc(TextureChunkSize(&Image));
    TextureBuildChunk(Header, &Image, atoi(Arguments[3]), Chunk);
    FILE *Out = fopen(Arguments[4], "wb"); fwrite(Chunk, 1, TextureChunkSize(&Image), Out); fclose(Out);
    printf("ok %ux%u type %u\n", Image.Width, Image.Height, Image.Type);
    return 0;
}
