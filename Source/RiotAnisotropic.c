/*
 * RiotAnisotropic - anisotropic texture filtering for the game's device (0.6.64a, mips made on the CPU 0.6.66a)
 *
 * [AdvancedVideo] iAnisotropicFiltering = 2 to 16. The game filters its textures linearly (bilinear, with a mip filter): a floor or a wall seen at a slant gets blurred
 * as soon as the texture is minified more along one direction than the other. Anisotropic filtering samples along the longer direction instead.
 *
 * How: two calls of the device are watched, SetTexture and SetSamplerState (slots 65 and 69, the same ones the other modules watch). A texture counts when it is a flat 2D
 * texture with more than one mip level: that leaves out the render targets, the depth textures (INTZ) and the shadow maps, which have one level, and the cube maps, so
 * the effects of RiotFix itself and the game's own post passes keep the filter they ask for. For a stage whose texture counts and whose minification filter the game set to
 * LINEAR, the filter is changed to ANISOTROPIC and the sampler's MAXANISOTROPY to the degree asked for; when the mip filter is POINT it is changed to LINEAR (anisotropic
 * with a point mip filter shows bands where one level gives way to the next). The magnification filter is left as it is (anisotropy only matters for minification).
 * When another texture is set on the stage, or the game sets the filters again, the values the game asked for are what is looked at, and they are put back whenever the
 * stage's texture does not count. The game's own values are kept per stage for that.
 *
 * 0.6.64a measured (the log): 1 to 2 per cent of the SetTexture calls carried a texture with more than one level, and the game asks for a point or no mip filter almost
 * everywhere. GetLevelCount says 1 for a texture made with D3DUSAGE_AUTOGENMIPMAP, so that count alone could not tell "no mips" from "mips the card makes"; 0.6.64b therefore
 * watches CreateTexture (slot 23), which says what the game asked for, and the log lists what was asked (levels, usage, format, pool, how many).
 *
 * Mips (0.6.66a, [AdvancedVideo] iAnisotropicGenerateMips). 0.6.64c asked the card for automatic mip levels; the log showed it refuses them for DXT (CheckDeviceFormat answers
 * D3DOK_NOAUTOGEN), so the levels are now made on the CPU. A texture the game makes with one level, usage 0, in the managed pool, in DXT1, DXT3 or DXT5, with both sides a multiple of 4
 * and 8 or more, is made with the whole chain of levels (Levels 0) and the game writes level 0 as before. At the first SetTexture of it (and again at the first one after the game locks
 * level 0 once more) level 0 is read, decoded to RGBA, reduced by a 2 x 2 average (colour weighted by alpha, so the clear texels of a cut-out leaf do not darken its edge), and every
 * level below is encoded back to the same DXT format and written to the texture. The encoder is a fast one (bounding box of the colours inset by a sixteenth, the diagonal chosen from the
 * covariance, the nearest of four palette colours per texel; DXT5 alpha from its minimum and maximum), enough for levels that are seen small. The levels are ready before the game's
 * SetTexture goes on, so a draw never sees an empty level. The game's own mip filter is kept (none stays none: the interface is not made softer; point becomes linear only on a stage
 * whose texture counts). A texture counts when it has more than one level and is not a render target or a depth buffer. What the game does to a texture through a surface (not through the
 * texture's own LockRect) is not seen; the log says how many textures were written again after their first use through the texture.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotAnisotropic.h"
#include "RiotDevice.h"
#define COBJMACROS
#include <d3d9.h>
#include <string.h>
#include <stdlib.h>
#include <stddef.h>

enum { SlotCreateTexture = 23, SlotSetTexture = 65, SlotSetSamplerState = 69, Samplers = 16, MostLines = 4,
       SampMagFilter = 5, SampMinFilter = 6, SampMipFilter = 7, SampMaxAnisotropy = 10,
       FilterNone = 0, FilterPoint = 1, FilterLinear = 2, FilterAnisotropic = 3, Unknown = 0xFFFFFFFFu };

typedef HRESULT (STDMETHODCALLTYPE *SamplerFunctionType)(void *, DWORD, DWORD, DWORD);
typedef HRESULT (STDMETHODCALLTYPE *TextureFunctionType)(void *, DWORD, void *);
typedef HRESULT (STDMETHODCALLTYPE *CreateFunctionType)(void *, UINT, UINT, UINT, DWORD, D3DFORMAT, D3DPOOL, void **, HANDLE *);

static int Degree, GenerateMips;
static SamplerFunctionType OriginalSampler;
static TextureFunctionType OriginalTexture;
static CreateFunctionType OriginalCreate;
enum { TableSize = 65536, MostKinds = 24, MostProbes = 64 };
typedef struct { void *Pointer; unsigned short Width, Height; unsigned char Kind, Counts, Forced, Pending; } Entry;   /* Kind: 0 DXT1, 1 DXT3, 2 DXT5 */
static Entry Known[TableSize];
typedef HRESULT (STDMETHODCALLTYPE *UnlockFunctionType)(void *, UINT);
static UnlockFunctionType OriginalUnlock;
static struct { UINT Levels; DWORD Usage; D3DFORMAT Format; D3DPOOL Pool; unsigned Count; } Kinds[MostKinds];
static unsigned KindCount, KindsLost, Made, Forced, ForcedRefused, TableFull;
static unsigned Built, BuildFailed, Rewritten, NoneMips;
static double BuildMs, WorstBuildMs;
static DWORD GameMin[Samplers], GameMip[Samplers];   /* what the game asked for, Unknown before it did */
static unsigned char Counts[Samplers], Applied[Samplers];
static unsigned Frame, LinesWritten, Taken, NotMip, NotFlat, Empty, MipAsked[4];

static int Hook(DWORD *Vtable, int Slot, void *Ours, void *Original) {
    *(DWORD *)Original = Vtable[Slot];
    const DWORD New = (DWORD)(size_t)Ours;
    return WriteCode((DWORD)(size_t)&Vtable[Slot], &New, 4);
}

static void Forget(void) {
    for (unsigned S = 0; S < Samplers; S++) { GameMin[S] = GameMip[S] = Unknown; Counts[S] = Applied[S] = 0; }
}

/* Puts the stage's filters as they should be now: anisotropic when its texture counts and the game's filter is linear, the game's own otherwise. */
static void Update(void *Self, DWORD S) {
    if (GameMin[S] == Unknown) return;
    if (Counts[S] && GameMin[S] == FilterLinear) {
        OriginalSampler(Self, S, SampMaxAnisotropy, (DWORD)Degree);
        OriginalSampler(Self, S, SampMinFilter, FilterAnisotropic);
        if (GameMip[S] == FilterPoint) OriginalSampler(Self, S, SampMipFilter, FilterLinear);
        Applied[S] = 1;
    } else if (Applied[S]) {
        OriginalSampler(Self, S, SampMinFilter, GameMin[S]);
        if (GameMip[S] != Unknown) OriginalSampler(Self, S, SampMipFilter, GameMip[S]);
        Applied[S] = 0;
    }
}

static HRESULT STDMETHODCALLTYPE WatchedSampler(void *Self, DWORD S, DWORD Type, DWORD Value) {
    if (S < Samplers && (Type == SampMinFilter || Type == SampMipFilter)) {
        if (Type == SampMinFilter) {
            GameMin[S] = Value;
            const HRESULT R = OriginalSampler(Self, S, Type, Value);
            Applied[S] = 0;
            Update(Self, S);
            return R;
        }
        GameMip[S] = Value;
        if (Value < 4) MipAsked[Value]++;
        if (Applied[S] && Value == FilterPoint) Value = FilterLinear;
    }
    return OriginalSampler(Self, S, Type, Value);
}

static int DxtIndex(D3DFORMAT Format) {
    if (Format == D3DFMT_DXT1) return 0;
    if (Format == D3DFMT_DXT3) return 1;
    if (Format == D3DFMT_DXT5) return 2;
    return -1;
}

static void NoteKind(UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool) {
    for (unsigned K = 0; K < KindCount; K++)
        if (Kinds[K].Levels == Levels && Kinds[K].Usage == Usage && Kinds[K].Format == Format && Kinds[K].Pool == Pool) { Kinds[K].Count++; return; }
    if (KindCount >= MostKinds) { KindsLost++; return; }
    Kinds[KindCount].Levels = Levels; Kinds[KindCount].Usage = Usage; Kinds[KindCount].Format = Format; Kinds[KindCount].Pool = Pool; Kinds[KindCount].Count = 1;
    KindCount++;
}

/* The table of what the game made, by the texture's address (open addressing; a texture made again at an address already in the table takes its entry). */
static unsigned HashOf(const void *Pointer) { return (unsigned)(((size_t)Pointer >> 4) * 2654435761u) % TableSize; }

static Entry *Find(const void *Pointer) {
    unsigned Slot = HashOf(Pointer);
    for (int Probe = 0; Probe < MostProbes; Probe++, Slot = (Slot + 1) % TableSize) {
        if (Known[Slot].Pointer == Pointer) return &Known[Slot];
        if (!Known[Slot].Pointer) return NULL;
    }
    return NULL;
}

static Entry *Insert(void *Pointer) {
    unsigned Slot = HashOf(Pointer);
    for (int Probe = 0; Probe < MostProbes; Probe++, Slot = (Slot + 1) % TableSize)
        if (!Known[Slot].Pointer || Known[Slot].Pointer == Pointer) { Known[Slot].Pointer = NULL; return &Known[Slot]; }
    return NULL;
}

/* ---- DXT decoding and encoding (the mip levels are made on the CPU) ---- */
typedef struct { unsigned char R, G, B, A; } Pixel;

static void Expand565(unsigned Value, int Out[3]) {
    const int R = (int)((Value >> 11) & 31), G = (int)((Value >> 5) & 63), B = (int)(Value & 31);
    Out[0] = (R << 3) | (R >> 2); Out[1] = (G << 2) | (G >> 4); Out[2] = (B << 3) | (B >> 2);
}

static unsigned Pack565(const int Colour[3]) {
    return (unsigned)((((Colour[0] * 31 + 127) / 255) << 11) | (((Colour[1] * 63 + 127) / 255) << 5) | ((Colour[2] * 31 + 127) / 255));
}

/* The four colours (r, g, b, a) of a colour block; returns how many may be used (3 in the mode with a clear colour). */
static int Palette(unsigned C0, unsigned C1, int Kind, int P[4][4]) {
    Expand565(C0, P[0]); Expand565(C1, P[1]);
    P[0][3] = P[1][3] = P[2][3] = P[3][3] = 255;
    if (Kind != 0 || C0 > C1) {
        for (int I = 0; I < 3; I++) { P[2][I] = (2 * P[0][I] + P[1][I]) / 3; P[3][I] = (P[0][I] + 2 * P[1][I]) / 3; }
        return 4;
    }
    for (int I = 0; I < 3; I++) { P[2][I] = (P[0][I] + P[1][I]) / 2; P[3][I] = 0; }
    P[3][3] = 0;
    return 3;
}

static void DecodeBlock(const unsigned char *B, int Kind, Pixel *Out) {
    const unsigned char *Colour = Kind == 0 ? B : B + 8;
    int P[4][4];
    Palette((unsigned)(Colour[0] | (Colour[1] << 8)), (unsigned)(Colour[2] | (Colour[3] << 8)), Kind, P);
    const unsigned Bits = (unsigned)Colour[4] | ((unsigned)Colour[5] << 8) | ((unsigned)Colour[6] << 16) | ((unsigned)Colour[7] << 24);
    int Alpha[16];
    for (int I = 0; I < 16; I++) Alpha[I] = P[(Bits >> (2 * I)) & 3][3];
    if (Kind == 1) {
        for (int I = 0; I < 16; I++) Alpha[I] = ((B[I >> 1] >> ((I & 1) * 4)) & 15) * 17;
    } else if (Kind == 2) {
        int A[8];
        A[0] = B[0]; A[1] = B[1];
        if (A[0] > A[1]) for (int K = 2; K < 8; K++) A[K] = ((8 - K) * A[0] + (K - 1) * A[1]) / 7;
        else { for (int K = 2; K < 6; K++) A[K] = ((6 - K) * A[0] + (K - 1) * A[1]) / 5; A[6] = 0; A[7] = 255; }
        unsigned long long AlphaBits = 0;
        for (int I = 0; I < 6; I++) AlphaBits |= (unsigned long long)B[2 + I] << (8 * I);
        for (int I = 0; I < 16; I++) Alpha[I] = A[(AlphaBits >> (3 * I)) & 7];
    }
    for (int I = 0; I < 16; I++) {
        const int Index = (int)((Bits >> (2 * I)) & 3);
        Out[I].R = (unsigned char)P[Index][0]; Out[I].G = (unsigned char)P[Index][1]; Out[I].B = (unsigned char)P[Index][2]; Out[I].A = (unsigned char)Alpha[I];
    }
}

static void EncodeColour(const Pixel *In, int Kind, unsigned char *Out) {
    int Min[3] = { 255, 255, 255 }, Max[3] = { 0, 0, 0 }, Sum[3] = { 0, 0, 0 }, Count = 0, Cut = 0;
    for (int I = 0; I < 16; I++) {
        if (Kind == 0 && In[I].A < 128) { Cut = 1; continue; }
        const int V[3] = { In[I].R, In[I].G, In[I].B };
        for (int C = 0; C < 3; C++) { if (V[C] < Min[C]) Min[C] = V[C]; if (V[C] > Max[C]) Max[C] = V[C]; Sum[C] += V[C]; }
        Count++;
    }
    if (!Count) { memset(Out, 0, 4); Out[4] = Out[5] = Out[6] = Out[7] = 0xFF; return; }   /* c0 = c1 = 0: the mode with a clear colour, every texel index 3 */
    int Lo[3], Hi[3], Mean[3];
    for (int C = 0; C < 3; C++) {
        const int Inset = (Max[C] - Min[C]) >> 4;
        Lo[C] = Min[C] + Inset; Hi[C] = Max[C] - Inset; Mean[C] = Sum[C] / Count;
    }
    long CovX = 0, CovY = 0;
    for (int I = 0; I < 16; I++) {
        if (Kind == 0 && In[I].A < 128) continue;
        CovX += (long)(In[I].R - Mean[0]) * (In[I].B - Mean[2]);
        CovY += (long)(In[I].G - Mean[1]) * (In[I].B - Mean[2]);
    }
    if (CovX < 0) { const int T = Lo[2]; Lo[2] = Hi[2]; Hi[2] = T; }
    if (CovY < 0) { const int T = Lo[1]; Lo[1] = Hi[1]; Hi[1] = T; }
    unsigned C0 = Pack565(Hi), C1 = Pack565(Lo);
    if (Kind == 0) {
        if (Cut) { if (C0 > C1) { const unsigned T = C0; C0 = C1; C1 = T; } }
        else if (C0 < C1) { const unsigned T = C0; C0 = C1; C1 = T; }
    }
    int P[4][4];
    const int Usable = Palette(C0, C1, Kind, P);
    unsigned Bits = 0;
    for (int I = 0; I < 16; I++) {
        int Best = 0;
        if (Kind == 0 && In[I].A < 128) Best = 3;
        else {
            long BestDistance = 0x7FFFFFFF;
            for (int K = 0; K < Usable; K++) {
                const long DR = In[I].R - P[K][0], DG = In[I].G - P[K][1], DB = In[I].B - P[K][2];
                const long Distance = DR * DR + DG * DG + DB * DB;
                if (Distance < BestDistance) { BestDistance = Distance; Best = K; }
            }
        }
        Bits |= (unsigned)Best << (2 * I);
    }
    Out[0] = (unsigned char)C0; Out[1] = (unsigned char)(C0 >> 8); Out[2] = (unsigned char)C1; Out[3] = (unsigned char)(C1 >> 8);
    Out[4] = (unsigned char)Bits; Out[5] = (unsigned char)(Bits >> 8); Out[6] = (unsigned char)(Bits >> 16); Out[7] = (unsigned char)(Bits >> 24);
}

static void EncodeBlock(const Pixel *In, int Kind, unsigned char *Out) {
    if (Kind == 0) { EncodeColour(In, 0, Out); return; }
    if (Kind == 1) {
        for (int I = 0; I < 16; I += 2) {
            const int A0 = (In[I].A * 15 + 127) / 255, A1 = (In[I + 1].A * 15 + 127) / 255;
            Out[I >> 1] = (unsigned char)(A0 | (A1 << 4));
        }
        EncodeColour(In, 1, Out + 8);
        return;
    }
    int Low = 255, High = 0;
    for (int I = 0; I < 16; I++) { if (In[I].A < Low) Low = In[I].A; if (In[I].A > High) High = In[I].A; }
    int A[8];
    A[0] = High; A[1] = Low;
    if (High > Low) for (int K = 2; K < 8; K++) A[K] = ((8 - K) * A[0] + (K - 1) * A[1]) / 7;
    unsigned long long Bits = 0;
    if (High > Low) {
        for (int I = 0; I < 16; I++) {
            int Best = 0, BestDistance = 0x7FFFFFFF;
            for (int K = 0; K < 8; K++) { const int D = In[I].A - A[K]; if (D * D < BestDistance) { BestDistance = D * D; Best = K; } }
            Bits |= (unsigned long long)Best << (3 * I);
        }
    }
    Out[0] = (unsigned char)High; Out[1] = (unsigned char)Low;
    for (int I = 0; I < 6; I++) Out[2 + I] = (unsigned char)(Bits >> (8 * I));
    EncodeColour(In, 2, Out + 8);
}

/* One level reduced to the next: the average of 2 x 2 texels (the edge texel again where the side is odd), the colour weighted by alpha. */
static void Reduce(const Pixel *Source, int SourceWidth, int SourceHeight, Pixel *Target, int Width, int Height) {
    for (int Y = 0; Y < Height; Y++) for (int X = 0; X < Width; X++) {
        int SumR = 0, SumG = 0, SumB = 0, SumA = 0, WeightedR = 0, WeightedG = 0, WeightedB = 0;
        for (int Dy = 0; Dy < 2; Dy++) for (int Dx = 0; Dx < 2; Dx++) {
            int Sx = 2 * X + Dx, Sy = 2 * Y + Dy;
            if (Sx >= SourceWidth) Sx = SourceWidth - 1;
            if (Sy >= SourceHeight) Sy = SourceHeight - 1;
            const Pixel *T = &Source[Sy * SourceWidth + Sx];
            SumR += T->R; SumG += T->G; SumB += T->B; SumA += T->A;
            WeightedR += T->R * T->A; WeightedG += T->G * T->A; WeightedB += T->B * T->A;
        }
        Pixel *Out = &Target[Y * Width + X];
        Out->A = (unsigned char)((SumA + 2) / 4);
        if (SumA > 0) { Out->R = (unsigned char)((WeightedR + SumA / 2) / SumA); Out->G = (unsigned char)((WeightedG + SumA / 2) / SumA); Out->B = (unsigned char)((WeightedB + SumA / 2) / SumA); }
        else { Out->R = (unsigned char)((SumR + 2) / 4); Out->G = (unsigned char)((SumG + 2) / 4); Out->B = (unsigned char)((SumB + 2) / 4); }
    }
}

static double Milliseconds(void) {
    static LARGE_INTEGER Frequency;
    LARGE_INTEGER Now;
    if (!Frequency.QuadPart) QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Now);
    return (double)Now.QuadPart * 1000.0 / (double)Frequency.QuadPart;
}

/* Makes every level below 0 of the texture from level 0. Returns 1 when all of them were written. */
static int BuildMips(void *Texture, Entry *E) {
    IDirect3DTexture9 *const T = (IDirect3DTexture9 *)Texture;
    const int Width = E->Width, Height = E->Height, Kind = E->Kind, BlockBytes = Kind == 0 ? 8 : 16;
    int Levels = 1;
    for (int Side = Width > Height ? Width : Height; Side > 1; Side >>= 1) Levels++;
    size_t Total = 0;
    for (int L = 0; L < Levels; L++) { const int W = Width >> L ? Width >> L : 1, H = Height >> L ? Height >> L : 1; Total += (size_t)W * (size_t)H; }
    Pixel *const Chain = (Pixel *)malloc(Total * sizeof(Pixel));
    if (!Chain) return 0;
    int Ok = 1;
    D3DLOCKED_RECT Rect;
    if (FAILED(IDirect3DTexture9_LockRect(T, 0, &Rect, NULL, D3DLOCK_READONLY))) { free(Chain); return 0; }
    for (int By = 0; By < Height / 4; By++) for (int Bx = 0; Bx < Width / 4; Bx++) {
        Pixel Block[16];
        DecodeBlock((const unsigned char *)Rect.pBits + (size_t)By * (size_t)Rect.Pitch + (size_t)Bx * (size_t)BlockBytes, Kind, Block);
        for (int I = 0; I < 16; I++) Chain[(size_t)(By * 4 + (I >> 2)) * (size_t)Width + (size_t)(Bx * 4 + (I & 3))] = Block[I];
    }
    OriginalUnlock(T, 0);
    Pixel *Level[16];
    int LevelWidth[16], LevelHeight[16];
    Level[0] = Chain; LevelWidth[0] = Width; LevelHeight[0] = Height;
    for (int L = 1; L < Levels && L < 16; L++) {
        LevelWidth[L] = Width >> L ? Width >> L : 1; LevelHeight[L] = Height >> L ? Height >> L : 1;
        Level[L] = Level[L - 1] + (size_t)LevelWidth[L - 1] * (size_t)LevelHeight[L - 1];
        Reduce(Level[L - 1], LevelWidth[L - 1], LevelHeight[L - 1], Level[L], LevelWidth[L], LevelHeight[L]);
    }
    for (int L = 1; L < Levels && L < 16; L++) {
        if (FAILED(IDirect3DTexture9_LockRect(T, (UINT)L, &Rect, NULL, 0))) { Ok = 0; continue; }
        const int W = LevelWidth[L], H = LevelHeight[L], BlocksX = (W + 3) / 4, BlocksY = (H + 3) / 4;
        for (int By = 0; By < BlocksY; By++) for (int Bx = 0; Bx < BlocksX; Bx++) {
            Pixel Block[16];
            for (int I = 0; I < 16; I++) {
                int X = Bx * 4 + (I & 3), Y = By * 4 + (I >> 2);
                if (X >= W) X = W - 1;
                if (Y >= H) Y = H - 1;
                Block[I] = Level[L][(size_t)Y * (size_t)W + (size_t)X];
            }
            EncodeBlock(Block, Kind, (unsigned char *)Rect.pBits + (size_t)By * (size_t)Rect.Pitch + (size_t)Bx * (size_t)BlockBytes);
        }
        OriginalUnlock(T, (UINT)L);
    }
    free(Chain);
    return Ok;
}

static void BuildNow(void *Texture, Entry *E) {
    const double Start = Milliseconds();
    const int Ok = BuildMips(Texture, E);
    const double Took = Milliseconds() - Start;
    E->Pending = 0;
    if (Ok) Built++; else BuildFailed++;
    BuildMs += Took;
    if (Took > WorstBuildMs) WorstBuildMs = Took;
}

static HRESULT STDMETHODCALLTYPE WatchedUnlock(void *Self, UINT Level) {
    if (Level == 0) {
        Entry *const E = Find(Self);
        if (E && E->Forced && !E->Pending) { E->Pending = 1; Rewritten++; }
    }
    return OriginalUnlock(Self, Level);
}

static HRESULT STDMETHODCALLTYPE WatchedCreate(void *Self, UINT Width, UINT Height, UINT Levels, DWORD Usage, D3DFORMAT Format, D3DPOOL Pool, void **Out, HANDLE *Shared) {
    const int Plain = !(Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL | D3DUSAGE_DYNAMIC));
    const int Kind = DxtIndex(Format);
    int Change = GenerateMips && Usage == 0 && Levels == 1 && Pool == D3DPOOL_MANAGED && Kind >= 0 && Width >= 8 && Height >= 8 && Width <= 4096 && Height <= 4096 && (Width % 4) == 0 && (Height % 4) == 0;
    HRESULT R = OriginalCreate(Self, Width, Height, Change ? 0 : Levels, Usage, Format, Pool, Out, Shared);
    if (FAILED(R) && Change) {
        ForcedRefused++;
        Change = 0;
        R = OriginalCreate(Self, Width, Height, Levels, Usage, Format, Pool, Out, Shared);
    }
    if (SUCCEEDED(R) && Out && *Out) {
        Entry *E = Insert(*Out);
        if (!E && Change) {   /* no room in the table: a texture with empty levels must not be left unwatched, so it is made again as the game asked */
            TableFull++;
            IDirect3DTexture9_Release((IDirect3DTexture9 *)*Out);
            *Out = NULL;
            Change = 0;
            R = OriginalCreate(Self, Width, Height, Levels, Usage, Format, Pool, Out, Shared);
            if (SUCCEEDED(R) && Out && *Out) E = Insert(*Out);
        }
        if (SUCCEEDED(R) && Out && *Out) {
            Made++;
            if (Change) Forced++;
            NoteKind(Levels, Usage, Format, Pool);
            if (E) {
                E->Width = (unsigned short)Width; E->Height = (unsigned short)Height; E->Kind = (unsigned char)(Kind < 0 ? 0 : Kind);
                E->Forced = (unsigned char)Change; E->Pending = (unsigned char)Change;
                E->Counts = (unsigned char)(Plain && (Change || (Usage & D3DUSAGE_AUTOGENMIPMAP) || Levels != 1));
                __sync_synchronize();
                E->Pointer = *Out;
            } else TableFull++;
            if (!OriginalUnlock && GenerateMips) {
                DWORD *const Vtable = *(DWORD **)*Out;
                const int Slot = (int)(offsetof(IDirect3DTexture9Vtbl, UnlockRect) / sizeof(DWORD));
                if (!Hook(Vtable, Slot, (void *)WatchedUnlock, (void *)&OriginalUnlock)) { OriginalUnlock = NULL; Log("[aniso] the texture's UnlockRect could not be watched"); }
            }
        }
    }
    return R;
}

static HRESULT STDMETHODCALLTYPE WatchedTexture(void *Self, DWORD S, void *Texture) {
    Entry *const E = Texture ? Find(Texture) : NULL;
    if (E && E->Forced && E->Pending && OriginalUnlock) {
        /* an entry left by a texture that was released, at an address a texture of another kind now has, is not built */
        if (IDirect3DBaseTexture9_GetType((IDirect3DBaseTexture9 *)Texture) == D3DRTYPE_TEXTURE && IDirect3DBaseTexture9_GetLevelCount((IDirect3DBaseTexture9 *)Texture) >= 2) BuildNow(Texture, E);
        else E->Pending = E->Forced = E->Counts = 0;
    }
    const HRESULT R = OriginalTexture(Self, S, Texture);
    if (S >= Samplers) return R;
    int Counts_ = 0;
    if (!Texture) Empty++;
    else if (E) { if (E->Counts) { Counts_ = 1; Taken++; } else NotMip++; }
    else if (IDirect3DBaseTexture9_GetType((IDirect3DBaseTexture9 *)Texture) != D3DRTYPE_TEXTURE) NotFlat++;
    else if (IDirect3DBaseTexture9_GetLevelCount((IDirect3DBaseTexture9 *)Texture) < 2) NotMip++;
    else { Counts_ = 1; Taken++; }
    if (Counts_ && E && E->Forced && GameMip[S] == FilterNone) NoneMips++;
    if (Counts_ != Counts[S]) { Counts[S] = (unsigned char)Counts_; Update(Self, S); }
    else if (Counts_ && !Applied[S]) Update(Self, S);
    return R;
}

static void Created(void *Device, HWND Window) {
    (void)Window;
    if (OriginalSampler) return;
    D3DCAPS9 Caps;
    if (FAILED(IDirect3DDevice9_GetDeviceCaps((IDirect3DDevice9 *)Device, &Caps))) { Log("[aniso] the card's caps could not be read; the game's filters are kept"); return; }
    if (!(Caps.TextureFilterCaps & D3DPTFILTERCAPS_MINFANISOTROPIC) || Caps.MaxAnisotropy < 2) {
        Log("[aniso] the card offers no anisotropic minification (caps 0x%08lX, most %lu); the game's filters are kept", (unsigned long)Caps.TextureFilterCaps, (unsigned long)Caps.MaxAnisotropy);
        return;
    }
    if ((DWORD)Degree > Caps.MaxAnisotropy) { Log("[aniso] %dx asked for, the card's most is %lux; that is used", Degree, (unsigned long)Caps.MaxAnisotropy); Degree = (int)Caps.MaxAnisotropy; }
    Forget();
    DWORD *const Vtable = *(DWORD **)Device;
    if (!Hook(Vtable, SlotCreateTexture, (void *)WatchedCreate, (void *)&OriginalCreate) ||
        !Hook(Vtable, SlotSetSamplerState, (void *)WatchedSampler, (void *)&OriginalSampler) ||
        !Hook(Vtable, SlotSetTexture, (void *)WatchedTexture, (void *)&OriginalTexture)) {
        Log("[aniso] the device's CreateTexture, SetSamplerState and SetTexture could not be watched");
        OriginalSampler = NULL;
        return;
    }
    Log("[aniso] anisotropic filtering %dx in place (the card's most is %lux)", Degree, (unsigned long)Caps.MaxAnisotropy);
}

static void AfterReset(void *Device, long Result) {
    (void)Device; (void)Result;
    Forget();   /* a Reset puts every sampler back to its defaults; the game sets its own again */
}

static void BeforePresent(void *Device) {
    (void)Device;
    Frame++;
    if (OriginalSampler && LinesWritten < MostLines && (Frame % 600) == 0) {
        LinesWritten++;
        Log("[aniso] frame %u: %u textures taken (2D, with mip levels), left alone: %u with one level, %u not flat, %u empty; the game's mip filters: %u none, %u point, %u linear",
            Frame, Taken, NotMip, NotFlat, Empty, MipAsked[FilterNone], MipAsked[FilterPoint], MipAsked[FilterLinear]);
        Log("[aniso] textures the game made so far: %u, of which %u were made with all their levels (%u refused by the card and made as the game asked, %u not recorded for want of room); by (levels, usage, format, pool):", Made, Forced, ForcedRefused, TableFull);
        Log("[aniso] mip levels made on the CPU so far: %u textures, %.1f ms in all (the worst %.1f ms), %u failed; %u textures written again by the game after their first use (made again); %u times a textured stage with them had the game's mip filter none", Built, BuildMs, WorstBuildMs, BuildFailed, Rewritten, NoneMips);
        for (unsigned K = 0; K < KindCount; K++)
            Log("[aniso]   levels %u usage 0x%lX format %lu pool %lu: %u", Kinds[K].Levels, (unsigned long)Kinds[K].Usage, (unsigned long)Kinds[K].Format, (unsigned long)Kinds[K].Pool, Kinds[K].Count);
        if (KindsLost) Log("[aniso]   (%u more kinds not listed)", KindsLost);
        Taken = NotMip = NotFlat = Empty = NoneMips = 0;
        memset(MipAsked, 0, sizeof MipAsked);
    }
}

void RiotAnisotropicApply(void) {
    if (CurrentGame == GameUnknown) return;
    Degree = IniInt("AdvancedVideo", "AnisotropicFiltering", 0);
    if (Degree < 2) return;
    GenerateMips = IniInt("AdvancedVideo", "AnisotropicGenerateMips", 1) != 0;
    if (Degree > 16) { Log("[aniso] [AdvancedVideo] iAnisotropicFiltering %d is over 16; 16 is used", Degree); Degree = 16; }
    static const RiotDeviceHooks Hooks = { .Created = Created, .AfterReset = AfterReset, .BeforePresent = BeforePresent };
    if (!RiotDeviceWatch(&Hooks)) { Log("[aniso] the device could not be watched; no anisotropic filtering"); Degree = 0; return; }
    Log("[aniso] anisotropic filtering %dx wanted ([AdvancedVideo] iAnisotropicFiltering), mip levels made on the CPU for textures that have one: %s", Degree, GenerateMips ? "yes (iAnisotropicGenerateMips)" : "no");
}
