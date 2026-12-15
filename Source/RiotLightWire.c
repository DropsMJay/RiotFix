/* RiotLightWire - see RiotLightWire.h. Licence: MIT */
#include <math.h>
#include <float.h>
#include "RiotLightWire.h"
#include "RiotCore.h"
#include "RiotDevice.h"
#include "RiotLive.h"
#include "RiotFlashlightShadow.h"
#define COBJMACROS
#include <d3d9.h>

enum { MostPoses = 256, MostDrawn = 16, Colours = 6, MostVertices = 2048, RingSegments = 64, RingSteps = 8, MostLogLines = 3 };

typedef struct { double Matrix[4][4], Light[3], Direction[3], Falloff, Strength; unsigned Uses; } Pose;
typedef struct { float X, Y, Z, Rhw; DWORD Colour; } Vertex;

static int On, Key, WasDown, Depth, Others;
static float Threshold = 0.5f;            /* the light level the rings mark, in the units of the pixel shader's result */
static Pose Poses[MostPoses];
static int PoseCount;
static Vertex Lines[MostVertices];
static int LineVertices;
static double ViewX, ViewY, ViewWidth, ViewHeight;
static const Pose *Current;
static unsigned Frames, LogLines, NextLogFrame;

static void Subtract(double *Out, const double *A, const double *B) { for (int I = 0; I < 3; I++) Out[I] = A[I] - B[I]; }
static double Dot(const double *A, const double *B) { return A[0] * B[0] + A[1] * B[1] + A[2] * B[2]; }
static void Cross(double *Out, const double *A, const double *B) {
    Out[0] = A[1] * B[2] - A[2] * B[1]; Out[1] = A[2] * B[0] - A[0] * B[2]; Out[2] = A[0] * B[1] - A[1] * B[0];
}
static int Normalise(double *V) {
    const double Length = sqrt(Dot(V, V));
    if (!(Length > 1.0e-12)) return 0;
    for (int I = 0; I < 3; I++) V[I] /= Length;
    return 1;
}

/* Object space to clip space with the draw's own c0 to c3: clip = M * (x, y, z, 1), the same reading the shadow map uses. */
static void ClipOf(const double Point[3], double Clip[4]) {
    for (int Row = 0; Row < 4; Row++) Clip[Row] = Current->Matrix[Row][0] * Point[0] + Current->Matrix[Row][1] * Point[1] + Current->Matrix[Row][2] * Point[2] + Current->Matrix[Row][3];
}

/* A line cut to what the camera sees, in clip space (so a line from a point behind the camera, which is where the flashlight's light is in first person, still reaches the screen): the
 * planes are w > 0.01, -w < x < w and -w < y < w. */
static void AddLine(const double A[3], const double B[3], DWORD Colour) {
    static const double NearW = 0.01;
    double Ca[4], Cb[4];
    ClipOf(A, Ca); ClipOf(B, Cb);
    double T0 = 0.0, T1 = 1.0;
    for (int Plane = 0; Plane < (Depth ? 7 : 5); Plane++) {
        double Fa, Fb;
        switch (Plane) {
        case 0: Fa = Ca[3] - NearW; Fb = Cb[3] - NearW; break;
        case 1: Fa = Ca[3] - Ca[0]; Fb = Cb[3] - Cb[0]; break;
        case 2: Fa = Ca[3] + Ca[0]; Fb = Cb[3] + Cb[0]; break;
        case 3: Fa = Ca[3] - Ca[1]; Fb = Cb[3] - Cb[1]; break;
        case 4: Fa = Ca[3] + Ca[1]; Fb = Cb[3] + Cb[1]; break;
        case 5: Fa = Ca[2]; Fb = Cb[2]; break;                    /* the depth range of Direct3D: 0 <= z <= w */
        default: Fa = Ca[3] - Ca[2]; Fb = Cb[3] - Cb[2]; break;
        }
        if (Fa < 0.0 && Fb < 0.0) return;
        if (Fa < 0.0) { const double T = Fa / (Fa - Fb); if (T > T0) T0 = T; }
        else if (Fb < 0.0) { const double T = Fa / (Fa - Fb); if (T < T1) T1 = T; }
    }
    if (T0 >= T1 || LineVertices + 2 > MostVertices) return;
    double P[2][4];
    for (int I = 0; I < 4; I++) { P[0][I] = Ca[I] + (Cb[I] - Ca[I]) * T0; P[1][I] = Ca[I] + (Cb[I] - Ca[I]) * T1; }
    for (int End = 0; End < 2; End++) {
        const double W = P[End][3] > NearW ? P[End][3] : NearW;
        Lines[LineVertices++] = (Vertex){ (float)(ViewX + (P[End][0] / W * 0.5 + 0.5) * ViewWidth), (float)(ViewY + (0.5 - P[End][1] / W * 0.5) * ViewHeight), Depth ? (float)fmin(fmax(P[End][2] / W - 0.0005, 0.0), 1.0) : 0.0f, 1.0f, Colour };
    }
}

static void Flush(void *Device) {
    if (LineVertices >= 2) IDirect3DDevice9_DrawPrimitiveUP((IDirect3DDevice9 *)Device, D3DPT_LINELIST, (UINT)(LineVertices / 2), Lines, sizeof(Vertex));
    LineVertices = 0;
}

/* Where a point of a ring is: the light, Along the axis, Radius out from it at Angle. */
static void RingPoint(double Out[3], const double Light[3], const double Axis[3], const double Right[3], const double Up[3], double Along, double Radius, double Angle) {
    const double C = cos(Angle) * Radius, S = sin(Angle) * Radius;
    for (int I = 0; I < 3; I++) Out[I] = Light[I] + Axis[I] * Along + Right[I] * C + Up[I] * S;
}

static void DrawPose(void *Device, const Pose *P, int Index) {
    static const DWORD Rings[Colours] = { 0xFFFFD800, 0xFFFF8000, 0xFFFF40FF, 0xFF80FF80, 0xFFFF5050, 0xFFB0B0FF };
    const DWORD White = 0xFFFFFFFF, Cyan = 0xFF40E0FF;
    Current = P;
    double Axis[3] = { P->Direction[0], P->Direction[1], P->Direction[2] };
    if (!Normalise(Axis) || !(P->Falloff > 0.0)) return;
    const double Reach = 1.0 / sqrt(P->Falloff);
    if (!(Reach > 0.01 && Reach < 1.0e8)) return;
    const double Helper[3] = { fabs(Axis[0]) < 0.6 ? 1.0 : 0.0, fabs(Axis[0]) < 0.6 ? 0.0 : 1.0, 0.0 };
    double Right[3], Up[3];
    Cross(Right, Axis, Helper);
    if (!Normalise(Right)) return;
    Cross(Up, Axis, Right);
    const double *const Light = P->Light;
    double Tip[3], A[3], B[3];
    for (int I = 0; I < 3; I++) Tip[I] = Light[I] + Axis[I] * Reach;
    AddLine(Light, Tip, White);   /* the length */

    /* The pool: where (1 - F a^2) a^2 W / r^2 = T, so r = a * sqrt((1 - F a^2) W / T) at each distance a along the axis. */
    const double Edge = Threshold > 0.001f ? (double)Threshold : 0.001;
    double Radius[RingSteps + 1];
    for (int K = 0; K <= RingSteps; K++) {
        const double Along = Reach * K / RingSteps, Factor = (1.0 - P->Falloff * Along * Along) * P->Strength / Edge;
        Radius[K] = Factor > 0.0 ? Along * sqrt(Factor) : 0.0;
    }
    for (int K = 1; K < RingSteps; K++) {
        const double Along = Reach * K / RingSteps;
        for (int S = 0; S < RingSegments; S++) {
            RingPoint(A, Light, Axis, Right, Up, Along, Radius[K], 6.283185307179586 * S / RingSegments);
            RingPoint(B, Light, Axis, Right, Up, Along, Radius[K], 6.283185307179586 * (S + 1) / RingSegments);
            AddLine(A, B, Rings[Index % Colours]);
        }
    }
    for (int Meridian = 0; Meridian < 4; Meridian++) {
        const double Angle = 1.5707963267948966 * Meridian;
        for (int K = 0; K < RingSteps; K++) {
            RingPoint(A, Light, Axis, Right, Up, Reach * K / RingSteps, Radius[K], Angle);
            RingPoint(B, Light, Axis, Right, Up, Reach * (K + 1) / RingSteps, Radius[K + 1], Angle);
            AddLine(A, B, Rings[Index % Colours]);
        }
    }
    if (RiotFlashlightShadowWanted()) {   /* what the depth map covers: a square pyramid, drawn as the circle inside it and four lines to it */
        const double Cone = Reach * tan((double)RiotFlashlightShadowHalfAngle() * 3.14159265358979 / 180.0);
        for (int S = 0; S < RingSegments; S++) {
            RingPoint(A, Light, Axis, Right, Up, Reach, Cone, 6.283185307179586 * S / RingSegments);
            RingPoint(B, Light, Axis, Right, Up, Reach, Cone, 6.283185307179586 * (S + 1) / RingSegments);
            AddLine(A, B, Cyan);
        }
        for (int Edge4 = 0; Edge4 < 4; Edge4++) {
            RingPoint(A, Light, Axis, Right, Up, Reach, Cone, 0.7853981633974483 + 1.5707963267948966 * Edge4);
            AddLine(Light, A, Cyan);
        }
    }
    Flush(Device);
}

static int SameClip(const double A[4], const double B[4]) {   /* the same point to a tolerance of 0.2 % of its size */
    double Size = 1.0, Far = 0.0;
    for (int C = 0; C < 4; C++) {
        if (fabs(A[C]) > Size) Size = fabs(A[C]);
        if (fabs(A[C] - B[C]) > Far) Far = fabs(A[C] - B[C]);
    }
    return Far <= 0.002 * Size;
}

static void DrawFrame(void *Device) {
    IDirect3DDevice9 *const D = (IDirect3DDevice9 *)Device;
    D3DVIEWPORT9 View;
    if (FAILED(IDirect3DDevice9_GetViewport(D, &View)) || View.Width == 0 || View.Height == 0) return;
    ViewX = (double)View.X; ViewY = (double)View.Y; ViewWidth = (double)View.Width; ViewHeight = (double)View.Height;

    /* The poses of this frame that are not the same light seen twice: with one camera every draw's c0 to c3 takes the same point to the same clip-space 4-vector, so the light of
     * two draws is one light when those agree (the light itself may be behind the camera, which it is in first person, so it is not projected). Each group adds up the draws that used it. */
    int Chosen[MostDrawn], Count = 0;
    unsigned Uses[MostDrawn];
    double Seen[MostDrawn][4];
    for (int I = 0; I < PoseCount; I++) {
        Current = &Poses[I];
        double Here[4];
        ClipOf(Poses[I].Light, Here);
        int Found = -1;
        for (int J = 0; J < Count && Found < 0; J++) if (SameClip(Here, Seen[J])) Found = J;
        if (Found >= 0) { Uses[Found] += Poses[I].Uses; continue; }
        if (Count >= MostDrawn) continue;
        for (int C = 0; C < 4; C++) Seen[Count][C] = Here[C];
        Uses[Count] = Poses[I].Uses;
        Chosen[Count++] = I;
    }

    /* Which group is the player's flashlight. First choice: the group the shadow map's last spot pose belongs to (the map takes the pose from the draws that agree with the place most draws
     * of the previous frame agreed on, which is the flashlight's; it matched the most-draws group in all 9 frames logged with 0.6.67j). The map has no pose when the lookup is off
     * (iFlashlightDynamicShadow=0), and then the group with the strongest light is taken (the flashlight 0.05, the tower's searchlight 0.01 in the logs), the one that lit the most draws on a tie.
     * Counting draws alone (0.6.67j) took the searchlight in frame 845 of the FlashLightOff log (102 draws against the flashlight's 75), and the smallest depth (0.6.67i) took it when the
     * flashlight was behind the camera. */
    int Flashlight = -1, SpotGroup = -1;
    float Spot[6][4];
    const int HaveSpot = RiotFlashlightShadowSpotPose(Spot);
    if (HaveSpot) {
        Pose Probe;
        memset(&Probe, 0, sizeof Probe);
        for (int Row = 0; Row < 4; Row++) for (int Column = 0; Column < 4; Column++) Probe.Matrix[Row][Column] = (double)Spot[Row][Column];
        for (int I = 0; I < 3; I++) Probe.Light[I] = (double)Spot[4][I];
        Current = &Probe;
        double Want[4];
        ClipOf(Probe.Light, Want);
        for (int J = 0; J < Count && SpotGroup < 0; J++) if (SameClip(Want, Seen[J])) SpotGroup = J;
    }
    const int ByMap = SpotGroup >= 0;
    if (ByMap) Flashlight = SpotGroup;
    else for (int J = 0; J < Count; J++) {
        const Pose *const P = &Poses[Chosen[J]];
        if (Flashlight < 0 || P->Strength > Poses[Chosen[Flashlight]].Strength || (P->Strength == Poses[Chosen[Flashlight]].Strength && Uses[J] > Uses[Flashlight])) Flashlight = J;
    }

    if (Frames >= NextLogFrame && LogLines < MostLogLines) {
        LogLines++;
        NextLogFrame = Frames + 120;
        Log("[lightwire] frame %u: %d flashlight pose(s) seen, %d light group(s); the flashlight is taken %s; the shadow map's last spot pose is %s; rings at light level %.2f; others %s; depth test %s",
            Frames, PoseCount, Count, ByMap ? "from the shadow map's pose" : "as the strongest light", !HaveSpot ? "not there this frame" : SpotGroup >= 0 ? "group" : "in no group", (double)Threshold, Others ? "on" : "off", Depth ? "on" : "off");
        if (HaveSpot && SpotGroup >= 0) Log("[lightwire]   the shadow map's last spot pose is group %d%s", SpotGroup, SpotGroup == Flashlight ? " (the flashlight)" : " (NOT the flashlight)");
        for (int J = 0; J < Count; J++) {
            const Pose *const P = &Poses[Chosen[J]];
            Current = P;
            double Clip[4];
            ClipOf(P->Light, Clip);
            const double Length = sqrt(Dot(P->Direction, P->Direction));
            Log("[lightwire]   group %d%s: %u draw(s), light in clip space (%.1f %.1f %.1f, w %.1f), |direction| %.3f, reach %.1f, strength %.2f%s",
                J, J == Flashlight ? " (the flashlight)" : "", Uses[J], Clip[0], Clip[1], Clip[2], Clip[3], Length, P->Falloff > 0.0 ? 1.0 / sqrt(P->Falloff) : 0.0, P->Strength,
                Length > 1.05 || Length < 0.95 ? " (not a unit vector: the drawing is only approximate)" : "");
        }
    }
    int Order[MostDrawn], Drawn = 0;   /* the flashlight first; the others only when asked for, or when the shadow map's pose matched none of them */
    if (Flashlight >= 0) Order[Drawn++] = Flashlight;
    if (Flashlight < 0 || Others) for (int J = 0; J < Count; J++) if (J != Flashlight) Order[Drawn++] = J;
    if (!Drawn) return;

    IDirect3DStateBlock9 *Saved = NULL;
    if (FAILED(IDirect3DDevice9_CreateStateBlock(D, D3DSBT_ALL, &Saved))) return;   /* the game's states, to put back */
    IDirect3DDevice9_SetPixelShader(D, NULL);
    IDirect3DDevice9_SetVertexShader(D, NULL);
    IDirect3DDevice9_SetFVF(D, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    IDirect3DDevice9_SetTexture(D, 0, NULL);
    IDirect3DDevice9_SetRenderState(D, D3DRS_ZENABLE, Depth ? D3DZB_TRUE : D3DZB_FALSE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    IDirect3DDevice9_SetRenderState(D, D3DRS_ZWRITEENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_STENCILENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_ALPHATESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_ALPHABLENDENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_FOGENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_SCISSORTESTENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(D, D3DRS_COLORWRITEENABLE, 0xF);
    IDirect3DDevice9_SetRenderState(D, D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
    IDirect3DDevice9_SetTextureStageState(D, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    IDirect3DDevice9_SetTextureStageState(D, 0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    IDirect3DDevice9_SetTextureStageState(D, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    IDirect3DDevice9_SetTextureStageState(D, 0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
    IDirect3DDevice9_SetTextureStageState(D, 1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    IDirect3DDevice9_SetTextureStageState(D, 1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    for (int I = 0; I < Drawn; I++) DrawPose(Device, &Poses[Chosen[Order[I]]], I);
    IDirect3DStateBlock9_Apply(Saved);
    IDirect3DStateBlock9_Release(Saved);
}

void RiotLightWireNote(const float Matrix[4][4], const float Light[4], const float Direction[4]) {
    if (!On || PoseCount >= MostPoses || !(Direction[3] > 0.0f) || !(Light[3] > 0.0f)) return;
    for (int I = 0; I < PoseCount; I++) {   /* the same pose again (many draws share one object space): kept once */
        const Pose *const Q = &Poses[I];
        int Same = (double)Light[0] == Q->Light[0] && (double)Light[1] == Q->Light[1] && (double)Light[2] == Q->Light[2] && (double)Direction[0] == Q->Direction[0] && (double)Direction[1] == Q->Direction[1] && (double)Direction[2] == Q->Direction[2];
        for (int Row = 0; Same && Row < 4; Row++) for (int Column = 0; Column < 4; Column++) if ((double)Matrix[Row][Column] != Q->Matrix[Row][Column]) { Same = 0; break; }
        if (Same) { Poses[I].Uses++; return; }
    }
    Pose *const P = &Poses[PoseCount++];
    for (int Row = 0; Row < 4; Row++) for (int Column = 0; Column < 4; Column++) P->Matrix[Row][Column] = (double)Matrix[Row][Column];
    for (int I = 0; I < 3; I++) { P->Light[I] = (double)Light[I]; P->Direction[I] = (double)Direction[I]; }
    P->Strength = (double)Light[3];
    P->Falloff = (double)Direction[3];
    P->Uses = 1;
}

static void BeforePresent(void *Device) {
    Frames++;
    if (Key) {
        const int Down = (GetAsyncKeyState(Key) & 0x8000) != 0;
        if (Down && !WasDown) { On = !On; Log("[lightwire] the wireframe is %s (key %d)", On ? "on" : "off", Key); }
        WasDown = Down;
    }
    if (On && PoseCount > 0) {
        const unsigned Old = _controlfp(0, 0) & _MCW_PC;
        _controlfp(_PC_53, _MCW_PC);   /* Direct3D leaves the x87 unit at single precision; the object spaces hold numbers around a million */
        DrawFrame(Device);
        _controlfp(Old, _MCW_PC);
    }
    PoseCount = 0;
}

void RiotLightWireApply(void) {
    On = IniInt("Debug", "LightWireframe", 0) != 0;
    Key = IniInt("Debug", "LightWireKey", 0);
    Threshold = IniFloat("Debug", "LightWireThreshold", 0.5f);
    Others = IniInt("Debug", "LightWireOthers", 0) != 0;
    Depth = IniInt("Debug", "LightWireDepth", 0) != 0;
    if (!(Threshold >= 0.01f)) Threshold = 0.01f;
    if (Threshold > 16.0f) Threshold = 16.0f;
    RiotLiveRegisterSwitch("Lights", "Flashlight wireframe", "Debug", "iLightWireframe", &On, 0);
    RiotLiveRegisterSwitch("Lights", "Wireframe: the other spot lights too", "Debug", "iLightWireOthers", &Others, 0);
    RiotLiveRegisterSwitch("Lights", "Wireframe: hidden behind the scene", "Debug", "iLightWireDepth", &Depth, 0);
    RiotLiveRegister("Lights", "Wireframe: light level of the rings", "Debug", "fLightWireThreshold", &Threshold, 0.01f, 16.0f, 0.5f);
    static const RiotDeviceHooks Hooks = { .BeforePresent = BeforePresent };
    if (!RiotDeviceWatch(&Hooks)) Log("[lightwire] the device could not be watched");
    else if (On || Key) Log("[lightwire] [Debug] LightWireframe=%d LightWireKey=%d LightWireThreshold=%.2f: the flashlight's length and pool drawn over the frame (needs iPerPixelLightning=1)", On, Key, (double)Threshold);
}
