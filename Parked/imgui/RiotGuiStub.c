/*
 * RiotGuiStub - what the GUI bridge is when the build has no Dear ImGui
 *
 * DRAFT. Lets the project build and link without Vendor/imgui, so the GUI is something one adds, not something the
 * ordinary build depends on. [Gui] Enable=1 then logs that this build has none and does nothing.
 *
 * Licence: MIT
 */
#include "RiotGuiBridge.h"

int  RiotGuiBridgeAvailable(void) { return 0; }
int  RiotGuiBridgeInit(void *Device, void *Window) { (void)Device; (void)Window; return 0; }
void RiotGuiBridgeShutdown(void) {}
void RiotGuiBridgeBeforeReset(void) {}
void RiotGuiBridgeAfterReset(int Succeeded) { (void)Succeeded; }
int  RiotGuiBridgeMessage(void *Window, unsigned Message, unsigned long WParam, long LParam, int Open) {
    (void)Window; (void)Message; (void)WParam; (void)LParam; (void)Open; return 0;
}
void RiotGuiBridgeMouse(long Dx, long Dy, long Wheel, const unsigned char *Buttons, int ButtonCount) {
    (void)Dx; (void)Dy; (void)Wheel; (void)Buttons; (void)ButtonCount;
}
void RiotGuiBridgeFrame(void *Device, const RiotGuiStatus *Status, const RiotGuiActions *Actions, int Open) {
    (void)Device; (void)Status; (void)Actions; (void)Open;
}
