/*
 * RiotDevice - the game's Direct3D 9 device, watched
 *
 * DRAFT (not compiled, not tried in play).
 *
 * Facts, from the code RiotFix already has (Source/RiotDisplay.c, "Full-screen refresh rate"):
 * - The exe imports d3d9!Direct3DCreate9 through a slot (PIH 0x58B420, TTB 0x5E545C). Replacing the slot's content
 *   works whether the game or RiotFix creates Direct3D.
 * - Slot 16 of IDirect3D9 is CreateDevice, and slot 16 of IDirect3DDevice9 is Reset; the vtables are shared by every
 *   object of the class, so replacing a slot once covers them all. Slot 17 of the device is Present (the layout of
 *   IDirect3DDevice9 is fixed by the interface: ... 15 GetNumberOfSwapChains, 16 Reset, 17 Present).
 * Not facts: that nothing else in the game calls Present on another path, and that the game makes only one device.
 *
 * Coexistence with RiotDisplay's refresh-rate hook, which patches the same slots when [Display] RefreshRate is set:
 * each module reads the content of a slot when it puts its own in and calls that, so the two are chained, in the
 * order they were applied. That is correct, and fragile: the clean answer is to move the refresh-rate hook onto this
 * module's callbacks. It is not done here, because RiotDisplay is working and being tested.
 *
 * Licence: MIT
 */
#include "RiotCore.h"
#include "RiotDevice.h"
#include "RiotSettings.h"

typedef struct { DWORD Direct3DCreateSlot; } DeviceAddresses;
static const DeviceAddresses Addresses[GameCount] = {
    [GamePIH] = { 0x58B420 },
    [GameTTB] = { 0x5E545C },
};

enum { MostSets = 4, DeviceSlotReset = 16, DeviceSlotPresent = 17, DirectSlotCreateDevice = 16 };

typedef void *(WINAPI *Direct3DCreate9FunctionType)(UINT);
typedef HRESULT (STDMETHODCALLTYPE *CreateDeviceFunctionType)(void *, UINT, DWORD, HWND, DWORD, void *, void **);
typedef HRESULT (STDMETHODCALLTYPE *ResetFunctionType)(void *, void *);
typedef HRESULT (STDMETHODCALLTYPE *PresentFunctionType)(void *, const RECT *, const RECT *, HWND, const void *);

static RiotDeviceHooks Sets[MostSets];
static int SetCount, Installed;
static Direct3DCreate9FunctionType OriginalDirect3DCreate9;
static CreateDeviceFunctionType OriginalCreateDevice;
static ResetFunctionType OriginalReset;
static PresentFunctionType OriginalPresent;

/* What the game asks Direct3D for, in the log, so that the size and the window type of a device or a reset can be
 * compared with what the game's settings block held a moment before. D3DPRESENT_PARAMETERS is read as DWORDs at the
 * offsets the interface fixes (32-bit): 0 width, 1 height, 2 back buffer format, 3 buffer count, 7 window,
 * 8 windowed, 12 full-screen refresh rate. */
static void LogParameters(const char *What, const void *Parameters) {
    if (!Parameters || IsBadReadPtr(Parameters, 56)) { Log("[device] %s: no parameters", What); return; }
    const DWORD *const P = (const DWORD *)Parameters;
    Log("[device] %s: %lux%lu, format %lu, %lu buffer(s), %s, window %p, refresh %lu Hz", What, (unsigned long)P[0],
        (unsigned long)P[1], (unsigned long)P[2], (unsigned long)P[3], P[8] ? "windowed" : "full screen",
        (void *)(size_t)P[7], (unsigned long)P[12]);
}

static int ReplaceSlot(DWORD *Vtable, int Slot, DWORD Ours) { return WriteCode((DWORD)(size_t)&Vtable[Slot], &Ours, 4); }

static HRESULT STDMETHODCALLTYPE WatchedPresent(void *Self, const RECT *Source, const RECT *Target, HWND Window, const void *Dirty) {
    for (int Index = 0; Index < SetCount; Index++) if (Sets[Index].BeforePresent) Sets[Index].BeforePresent(Self);
    return OriginalPresent(Self, Source, Target, Window, Dirty);
}

static HRESULT STDMETHODCALLTYPE WatchedReset(void *Self, void *Parameters) {
    for (int Index = 0; Index < SetCount; Index++) if (Sets[Index].BeforeReset) Sets[Index].BeforeReset(Self);
    LogParameters("Reset asked", Parameters);
    const HRESULT Result = OriginalReset(Self, Parameters);
    Log("[device] Reset: 0x%lX", (unsigned long)Result);   /* so that a reset shows in the log, which nothing did before */
    for (int Index = 0; Index < SetCount; Index++) if (Sets[Index].AfterReset) Sets[Index].AfterReset(Self, (long)Result);
    return Result;
}

static HRESULT STDMETHODCALLTYPE WatchedCreateDevice(void *Self, UINT Adapter, DWORD Type, HWND Window, DWORD Behaviour,
                                                     void *Parameters, void **Device) {
    Log("[device] CreateDevice asked (adapter %u, behaviour 0x%lX)", (unsigned)Adapter, (unsigned long)Behaviour);
    LogParameters("CreateDevice asked", Parameters);
    RiotSettingsLogState("before CreateDevice");
    const HRESULT Result = OriginalCreateDevice(Self, Adapter, Type, Window, Behaviour, Parameters, Device);
    if (Result < 0 || !Device || !*Device) return Result;
    DWORD *const Vtable = *(DWORD **)*Device;
    if (!OriginalReset) {
        OriginalReset = (ResetFunctionType)(size_t)Vtable[DeviceSlotReset];
        OriginalPresent = (PresentFunctionType)(size_t)Vtable[DeviceSlotPresent];
        if (!ReplaceSlot(Vtable, DeviceSlotReset, (DWORD)(size_t)WatchedReset) ||
            !ReplaceSlot(Vtable, DeviceSlotPresent, (DWORD)(size_t)WatchedPresent)) {
            Log("[device] the device's Reset and Present could not be watched");
            OriginalReset = NULL; OriginalPresent = NULL;
            return Result;
        }
        Log("[device] device made (window %p): Reset and Present watched", (void *)Window);
    }
    for (int Index = 0; Index < SetCount; Index++) if (Sets[Index].Created) Sets[Index].Created(*Device, Window);
    return Result;
}

static void *WINAPI WatchedDirect3DCreate9(UINT Version) {
    static int Calls;
    if (Calls++ < 4) RiotSettingsLogState("Direct3DCreate9 called");   /* the game's settings block at that moment */
    void *const Object = OriginalDirect3DCreate9(Version);
    if (Object && !OriginalCreateDevice) {
        DWORD *const Vtable = *(DWORD **)Object;
        OriginalCreateDevice = (CreateDeviceFunctionType)(size_t)Vtable[DirectSlotCreateDevice];
        if (!ReplaceSlot(Vtable, DirectSlotCreateDevice, (DWORD)(size_t)WatchedCreateDevice)) {
            OriginalCreateDevice = NULL;
            Log("[device] CreateDevice could not be watched");
        }
    }
    return Object;
}

int RiotDeviceWatch(const RiotDeviceHooks *Hooks) {
    if (!Hooks || CurrentGame == GameUnknown) return 0;
    if (SetCount >= MostSets) { Log("[device] no room for another set of callbacks"); return 0; }
    Sets[SetCount++] = *Hooks;
    if (Installed) return 1;
    const DWORD Slot = Addresses[CurrentGame].Direct3DCreateSlot;
    OriginalDirect3DCreate9 = *(Direct3DCreate9FunctionType *)(size_t)Slot;
    if (!OriginalDirect3DCreate9) { Log("[device] the import slot of Direct3DCreate9 is empty; the device is not watched"); return 0; }
    const DWORD Ours = (DWORD)(size_t)WatchedDirect3DCreate9;
    if (!WriteCode(Slot, &Ours, 4)) { Log("[device] the import slot of Direct3DCreate9 could not be written"); return 0; }
    Installed = 1;
    Log("[device] Direct3DCreate9 watched (import slot 0x%lX)", (unsigned long)Slot);
    return 1;
}
