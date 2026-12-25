/*
 * RiotDevice - the game's Direct3D 9 device, watched
 *
 * In use in every build. One place that owns the hooks on the device, so that a module that needs
 * to know when the device is made, reset or presented asks here instead of patching vtables of its own.
 *
 * Licence: MIT
 */
#ifndef RiotDeviceHeader
#define RiotDeviceHeader

#include "RiotCore.h"

/* Any of the four may be NULL. They run on the thread that makes the call (the game's). */
typedef struct {
    void (*Created)(void *Device, HWND Window);          /* after IDirect3D9::CreateDevice succeeded; once per device */
    void (*BeforeReset)(void *Device);                   /* before IDirect3DDevice9::Reset */
    void (*AfterReset)(void *Device, long Result);       /* after it, with its HRESULT */
    void (*BeforePresent)(void *Device);                 /* before IDirect3DDevice9::Present */
    /* Before IDirect3D9::CreateDevice and before IDirect3DDevice9::Reset, with the D3DPRESENT_PARAMETERS the game
     * built, which it may change. Direct3D is the IDirect3D9, Adapter and Type are the ones of the device. If the call
     * then fails, the parameters are put back as the game made them and it is tried once more. */
    void (*ChangeParameters)(void *Direct3D, unsigned Adapter, unsigned long Type, void *Parameters);
} RiotDeviceHooks;

/* Registers a set of callbacks and, the first time, puts the hooks in. Returns 1 when they are in place (or were),
 * 0 when they could not be, which is written to the log. Call it before the game creates its device. */
int RiotDeviceWatch(const RiotDeviceHooks *Hooks);

/* 0.6.70i: a line of text about the device's table and the Present calls seen (for the log). */
void RiotDeviceDescribe(void *Device, char *Out, unsigned Size);

/* 0.6.70j: puts the table the hooks were written into back as the device's table, if something (a state block) changed it. Returns 1 when it had to. */
int RiotDeviceRepairTable(void *Device, const char *Where);

#endif
