/*
 * RiotDevice - the game's Direct3D 9 device, watched
 *
 * DRAFT (not compiled, not tried in play). One place that owns the hooks on the device, so that a module that needs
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
} RiotDeviceHooks;

/* Registers a set of callbacks and, the first time, puts the hooks in. Returns 1 when they are in place (or were),
 * 0 when they could not be, which is written to the log. Call it before the game creates its device. */
int RiotDeviceWatch(const RiotDeviceHooks *Hooks);

#endif
