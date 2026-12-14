/* RiotHitch - see RiotHitch.h. Licence: MIT */
#include "RiotHitch.h"
#include "RiotCore.h"
#include "RiotDevice.h"

enum { MostLines = 400 };

static int Threshold;                       /* milliseconds; 0 = off */
static volatile unsigned long VertexMade, PixelMade;
static LARGE_INTEGER Frequency, Start, Last;
static unsigned long long Frame;
static int Lines;
static unsigned long LastVertex, LastPixel;
static unsigned long long LastReads, LastBytes;

void RiotHitchNoteVertexShader(void) { VertexMade++; }
void RiotHitchNotePixelShader(void) { PixelMade++; }

static void BeforePresent(void *Device) {
    (void)Device;
    LARGE_INTEGER Now;
    QueryPerformanceCounter(&Now);
    IO_COUNTERS Io;
    unsigned long long Reads = 0, Bytes = 0;
    if (GetProcessIoCounters(GetCurrentProcess(), &Io)) { Reads = Io.ReadOperationCount; Bytes = Io.ReadTransferCount; }
    const unsigned long Vertex = VertexMade, Pixel = PixelMade;
    Frame++;
    if (Last.QuadPart) {
        const double Milliseconds = (double)(Now.QuadPart - Last.QuadPart) * 1000.0 / (double)Frequency.QuadPart;
        if (Milliseconds > (double)Threshold && Lines < MostLines) {
            Lines++;
            Log("[hitch] t=%.0f ms frame %llu: %.1f ms; this frame the game made %lu vertex shader(s), RiotFix %lu pixel shader(s), the process did %llu file read(s), %llu KB",
                (double)(Now.QuadPart - Start.QuadPart) * 1000.0 / (double)Frequency.QuadPart, Frame, Milliseconds,
                Vertex - LastVertex, Pixel - LastPixel, Reads - LastReads, (Bytes - LastBytes) / 1024);
            if (Lines == MostLines) Log("[hitch] %d lines written; no more", MostLines);
        }
    }
    Last = Now; LastVertex = Vertex; LastPixel = Pixel; LastReads = Reads; LastBytes = Bytes;
}

void RiotHitchApply(void) {
    Threshold = IniInt("Debug", "LogHitches", 0);
    if (Threshold <= 0) return;
    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Start);
    static const RiotDeviceHooks Hooks = { .BeforePresent = BeforePresent };
    if (RiotDeviceWatch(&Hooks)) Log("Hitches ([Debug] iLogHitches): every frame over %d ms is written as [hitch], with the shaders made and the files read in it", Threshold);
}
