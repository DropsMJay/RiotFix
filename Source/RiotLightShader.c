#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>
#include "RiotLightShader.h"

/* ================================================================ The text of the shader */

enum { MostLights = 11, MostText = 12288 };

static int Valid(const char *Order, int *Directionals, int *Points) {
    const size_t Length = strlen(Order);
    int D = 0, P = 0, Seen = 0;
    if (Length < 1 || Length > MostLights) return 0;
    for (size_t I = 0; I < Length; I++) {
        if (Order[I] == 'D') { if (Seen) return 0; D++; }
        else if (Order[I] == 'P' || Order[I] == 'G') { Seen = 1; P++; }
        else return 0;
    }
    if (D > 3 || P > 8) return 0;
    *Directionals = D; *Points = P;
    return 1;
}

unsigned RiotLightShaderText(const char *Order, char *Text, unsigned Size) {
    int D = 0, P = 0;
    if (!Valid(Order, &D, &P)) return 0;
    const int Lights = (int)strlen(Order), B = 2 * Lights;
    unsigned Used = 0;
#define Line(...) do { const int N_ = snprintf(Text + Used, Size - Used, __VA_ARGS__); if (N_ < 0 || (unsigned)N_ >= Size - Used) return 0; Used += (unsigned)N_; } while (0)
    int Gates = 0;
    for (const char *C = Order; *C; C++) Gates += *C == 'G';
    Line("ps_2_x\ndcl t0.xy\ndcl t1\n");
    if (P) Line("dcl t2\n");
    if (Gates) Line("dcl t3\n");
    if (Gates > 4) Line("dcl v1\n");
    Line("dcl v0\ndcl_2d s0\ntexld r0, t0, s0\nnrm r6, t1\n");
    Line("mul r5, v0, c%d\n", B + 4);
    int Gate = 0;
    for (int I = 0; I < Lights; I++) {
        const int K = 2 * I;
        if (Order[I] == 'D') {
            Line("dp3 r1.x, r6, c%d\nmax r1.x, r1.x, c%d.z\nmul r1.x, r1.x, c%d.x\nmad r5.xyz, c%d, r1.x, r5\n", K, B, B, K + 1);
            continue;
        }
        Line("add r1.xyz, c%d, -t2\ndp3 r2.x, r1, r1\nrsq r2.y, r2.x\nmul r3.xyz, r1, r2.y\ndp3 r2.z, r6, r3\nmax r2.z, r2.z, c%d.z\nmul r2.y, r2.y, r2.y\n"
             "mul r4.x, r2.y, c%d.w\nmin r4.x, r4.x, c%d.w\nmul r4.x, r4.x, r2.z\n", K, B, K, B + 2);
        if (Order[I] == 'G') {   /* lit on one side of a plane only: the vertex shader makes the game's gate for each vertex (0 or 1) and the triangle blends it, as in the game (0.6.48n) */
            if (Gate < 4) Line("mul r4.x, r4.x, t3.%c\n", "xyzw"[Gate]); else Line("mul r4.x, r4.x, v1.%c\n", "xyzw"[Gate - 4]);
            Gate++;
        }
        Line("mul r4.x, r4.x, c%d.x\nmad r5.xyz, c%d, r4.x, r5\n", B, K + 1);
    }
    Line("min r5, r5, c%d\nmul r0.xyz, r0, r5\nmul r0.xyz, r0, c%d.y\nadd r7.w, r0.w, -c%d.w\nmul r7.w, r7.w, c%d.x\nadd r7.w, r7.w, c%d.w\n"
         "add r7.z, v0.w, -c%d.w\nmul r7.z, r7.z, c%d.y\nadd r7.z, r7.z, c%d.w\nmul r0.w, r7.w, r7.z\nmul r0.w, r0.w, c%d.z\nmov oC0, r0\n",
         B + 1, B, B, B + 2, B, B, B + 2, B, B + 2);
#undef Line
    return Used;
}

/* ================================================================ The assembler (the subset the shaders above use; the same encodings as Tools/AssemblePixelShader.py) */

typedef struct { const char *Name; unsigned Opcode, Operands; } Opcode;
static const Opcode Opcodes[] = { { "mov", 1, 2 }, { "add", 2, 3 }, { "mad", 4, 4 }, { "mul", 5, 3 }, { "rsq", 7, 2 }, { "dp3", 8, 3 }, { "min", 10, 3 },
                                  { "max", 11, 3 }, { "cmp", 0x58, 4 }, { "texld", 0x42, 3 }, { "nrm", 0x24, 2 } };

typedef struct { int Negative, Type, Number; unsigned Mask, Swizzle; } Operand;

static int ParseOperand(const char *Text, Operand *O) {
    static const struct { const char *Name; int Type; } Types[] = { { "oC", 8 }, { "r", 0 }, { "v", 1 }, { "c", 2 }, { "t", 3 }, { "s", 10 } };
    O->Negative = *Text == '-';
    if (O->Negative) Text++;
    O->Type = -1;
    for (unsigned I = 0; I < sizeof Types / sizeof Types[0]; I++) {
        const size_t L = strlen(Types[I].Name);
        if (!strncmp(Text, Types[I].Name, L)) { O->Type = Types[I].Type; Text += L; break; }
    }
    if (O->Type < 0 || !isdigit((unsigned char)*Text)) return 0;
    O->Number = (int)strtol(Text, (char **)&Text, 10);
    char Components[5] = "xyzw";
    if (*Text == '.') {
        Text++;
        size_t N = 0;
        for (; N < 4 && strchr("xyzw", *Text) && *Text; N++, Text++) Components[N] = *Text;
        if (!N) return 0;
        for (size_t I = N; I < 4; I++) Components[I] = Components[N - 1];
        Components[4] = 0;
    }
    if (*Text) return 0;
    O->Mask = 0; O->Swizzle = 0;
    for (int I = 0; I < 4; I++) {
        const unsigned Index = (unsigned)(strchr("xyzw", Components[I]) - "xyzw");
        O->Swizzle |= Index << (2 * I);
    }
    return 1;
}

static unsigned long RegisterToken(int Type, int Number) { return 0x80000000ul | ((unsigned long)(Type & 7) << 28) | ((unsigned long)((Type >> 3) & 3) << 11) | (unsigned long)Number; }

/* The destination mask is the written components ("r1.xyz"), not the swizzle: no suffix is all four. */
static unsigned MaskOf(const char *Text) {
    const char *Dot = strchr(Text, '.');
    unsigned Mask = 0;
    if (!Dot) return 0xF;
    for (Dot++; *Dot; Dot++) Mask |= 1u << (strchr("xyzw", *Dot) - "xyzw");
    return Mask;
}

unsigned RiotLightShaderAssemble(const char *Text, unsigned long *Out, unsigned Capacity) {
    unsigned N = 0;
#define Put(Value) do { if (N >= Capacity) return 0; Out[N++] = (Value); } while (0)
    while (*Text) {
        char Line[96];
        size_t Length = 0;
        while (Text[Length] && Text[Length] != '\n') Length++;
        if (Length >= sizeof Line) return 0;
        memcpy(Line, Text, Length); Line[Length] = 0;
        Text += Length + (Text[Length] ? 1 : 0);
        char *Cursor = Line;
        while (*Cursor == ' ') Cursor++;
        if (!*Cursor) continue;
        char Name[16] = "";
        size_t NameLength = 0;
        while (Cursor[NameLength] && Cursor[NameLength] != ' ') NameLength++;
        if (NameLength >= sizeof Name) return 0;
        memcpy(Name, Cursor, NameLength); Name[NameLength] = 0;
        Cursor += NameLength;
        if (!strcmp(Name, "ps_2_x")) { Put(0xFFFF0201ul); continue; }
        char *Parts[4] = { NULL, NULL, NULL, NULL };
        unsigned Count = 0;
        while (*Cursor) {   /* operands separated by commas, spaces around them skipped */
            while (*Cursor == ' ' || *Cursor == ',') Cursor++;
            if (!*Cursor) break;
            if (Count >= 4) return 0;
            Parts[Count++] = Cursor;
            while (*Cursor && *Cursor != ',' && *Cursor != ' ') Cursor++;
            if (*Cursor) *Cursor++ = 0;
        }
        if (!strncmp(Name, "dcl", 3)) {
            Operand O;
            if (Count != 1 || !ParseOperand(Parts[0], &O)) return 0;
            Put(0x0200001Ful);
            Put(!strcmp(Name, "dcl_2d") ? 0x80000000ul | (2ul << 27) : 0x80000000ul);
            Put(RegisterToken(O.Type, O.Number) | ((unsigned long)MaskOf(Parts[0]) << 16));
            continue;
        }
        const Opcode *Found = NULL;
        for (unsigned I = 0; I < sizeof Opcodes / sizeof Opcodes[0]; I++) if (!strcmp(Opcodes[I].Name, Name)) Found = &Opcodes[I];
        if (!Found || Count != Found->Operands) return 0;
        Put(Found->Opcode | (Found->Operands << 24));
        for (unsigned I = 0; I < Count; I++) {
            Operand O;
            if (!ParseOperand(Parts[I], &O)) return 0;
            if (I == 0) Put(RegisterToken(O.Type, O.Number) | ((unsigned long)MaskOf(Parts[0]) << 16));
            else Put(RegisterToken(O.Type, O.Number) | ((unsigned long)O.Swizzle << 16) | (O.Negative ? 1ul << 24 : 0));
        }
    }
    Put(0x0000FFFFul);
#undef Put
    return N;
}

/* 0.6.48o: the lights as a piece to put into the flashlight's pixel shader (RiotLightShader.h). It adds each light to r5, the colour the flashlight shader has just made, and
 * uses r1 to r4 and r6 as scratch, which the flashlight shader no longer needs there. The normal is t2 and the position t1 (the flashlight's own inputs). */
unsigned RiotLightShaderFragmentText(const char *Order, int Base, char *Dcl, unsigned DclSize, char *Text, unsigned Size) {
    int D = 0, P = 0;
    if (!Valid(Order, &D, &P)) return 0;
    const int Lights = (int)strlen(Order), B = Base + 2 * Lights;
    int Gates = 0;
    for (const char *C = Order; *C; C++) Gates += *C == 'G';
    unsigned Used = 0, DclUsed = 0;
#define Line(...) do { const int N_ = snprintf(Text + Used, Size - Used, __VA_ARGS__); if (N_ < 0 || (unsigned)N_ >= Size - Used) return 0; Used += (unsigned)N_; } while (0)
    if (Gates) { const int N_ = snprintf(Dcl + DclUsed, DclSize - DclUsed, "dcl t3\n"); if (N_ < 0 || (unsigned)N_ >= DclSize - DclUsed) return 0; DclUsed += (unsigned)N_; }
    if (Gates > 4) { const int N_ = snprintf(Dcl + DclUsed, DclSize - DclUsed, "dcl v1\n"); if (N_ < 0 || (unsigned)N_ >= DclSize - DclUsed) return 0; DclUsed += (unsigned)N_; }
    Dcl[DclUsed] = 0;
    Line("nrm r6, t2\n");
    int Gate = 0;
    for (int I = 0; I < Lights; I++) {
        const int K = Base + 2 * I;
        if (Order[I] == 'D') {
            Line("dp3 r1.x, r6, c%d\nmax r1.x, r1.x, c%d.z\nmul r1.x, r1.x, c%d.x\nmad r5.xyz, c%d, r1.x, r5\n", K, B, B, K + 1);
            continue;
        }
        Line("add r1.xyz, c%d, -t1\ndp3 r2.x, r1, r1\nrsq r2.y, r2.x\nmul r3.xyz, r1, r2.y\ndp3 r2.z, r6, r3\nmax r2.z, r2.z, c%d.z\nmul r2.y, r2.y, r2.y\n"
             "mul r4.x, r2.y, c%d.w\nmin r4.x, r4.x, c%d.y\nmul r4.x, r4.x, r2.z\n", K, B, K, B);
        if (Order[I] == 'G') {
            if (Gate < 4) Line("mul r4.x, r4.x, t3.%c\n", "xyzw"[Gate]); else Line("mul r4.x, r4.x, v1.%c\n", "xyzw"[Gate - 4]);
            Gate++;
        }
        Line("mul r4.x, r4.x, c%d.x\nmad r5.xyz, c%d, r4.x, r5\n", B, K + 1);
    }
#undef Line
    return Used;
}

unsigned RiotLightShaderFragment(const char *Order, int Base, unsigned long *Dcl, unsigned *DclCount, unsigned long *Body, unsigned Capacity) {
    char *Text = malloc(MostText), DclText[32];
    if (!Text) return 0;
    unsigned Result = 0;
    *DclCount = 0;
    if (RiotLightShaderFragmentText(Order, Base, DclText, sizeof DclText, Text, MostText)) {
        unsigned long Tokens[8];
        unsigned Made = DclText[0] ? RiotLightShaderAssemble(DclText, Tokens, 8) : 1;   /* every assembled text ends with the end token: dropped */
        if (Made && Made - 1 <= 6) {
            if (DclText[0]) { memcpy(Dcl, Tokens, (Made - 1) * sizeof Tokens[0]); *DclCount = Made - 1; }
            const unsigned Length = RiotLightShaderAssemble(Text, Body, Capacity);
            if (Length) Result = Length - 1;
        }
    }
    free(Text);
    return Result;
}

unsigned RiotLightShaderBuild(const char *Order, unsigned long *Out, unsigned Capacity) {
    char *Text = malloc(MostText);
    if (!Text) return 0;
    unsigned Result = 0;
    if (RiotLightShaderText(Order, Text, MostText)) Result = RiotLightShaderAssemble(Text, Out, Capacity);
    free(Text);
    return Result;
}
