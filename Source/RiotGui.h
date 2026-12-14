/*
 * RiotGui - RiotFix's own window, drawn with Dear ImGui over the game
 *
 * Back in the build in 0.6.61a (see RiotGui.c).
 *
 * Licence: MIT
 */
#ifndef RiotGuiHeader
#define RiotGuiHeader

/* Reads [Debug] iGuiWindow, iGuiKey, iGuiReloadKey and iGuiShowFps from RiotFix.ini; when it is on and the build has Dear ImGui, watches the device and shows the window
 * on a key. Call it before the game creates its device. */
void RiotGuiApply(void);

/* 1 while the window is open. The game's own input is meant to wait while it is, which is not done yet. */
int RiotGuiIsOpen(void);

/* Called with each state the game's DirectInput mouse (counts, wheel, buttons at byte 12) and keyboard (256 bytes) give.
 * While the window is open they feed the window and are zeroed, so the game does not hear them. Both do nothing while
 * it is shut. */
void RiotGuiMouse(long *Axes, unsigned char *Buttons, int ButtonCount);
void RiotGuiKeyboard(unsigned char *Keys);

/* The same, for the game's list of keyboard events: the count is made 0 while the window is open. */
void RiotGuiKeyboardEvents(unsigned long *Count);

#endif
