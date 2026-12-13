# Dear ImGui over the game (back in the build in 0.6.61b; the window drew in play in 0.6.28n, the pages Live settings and Measurements are not tried)

Built and linked with Dear ImGui **v1.93.1** (the tag; any release from 1.92 on has `style.FontScaleMain`). Put it in `Vendor/imgui` (see `Vendor/README.md`).

Goal: a RiotFix window (settings, later a mod loader list) drawn over the game, opened with a key. This file separates
what is read in code, what is deduced, and what is still to decide or measure.

## Files

| File | Responsibility |
|---|---|
| `Source/RiotDevice.c/.h` | Watches the game's D3D9 device: created, before/after Reset, before Present. Any module can register callbacks. |
| `Source/RiotGui.c/.h` | The window's logic in C: `[Debug]` settings (`iGuiWindow`, `iGuiKey`, `iGuiReloadKey`, `iGuiShowFps`), hotkey, window procedure, wiring to the device callbacks. |
| `Source/RiotGuiBridge.h` | The whole C-facing API of the C++ side. |
| `Source/RiotGuiBridge.cpp` | The only file that includes Dear ImGui. Needs `Vendor/imgui`. The pages are drawn here. |
| `Source/RiotLive.c/.h` | The numbers an effect shows to the window (a pointer, a range, the key in RiotFix.ini), and the reload of the file. |
| `Source/RiotSettings.c/.h` | The saved display settings (registry) and the sizes the adapter lists. See `Docs/SavedSettings.md`. |
| `Source/RiotGuiStub.c` | Same API, does nothing. The build links this one when `Vendor/imgui` is not there, so the project builds without ImGui. |

`[Gui] Enable=0` by default. With the stub, `Enable=1` only writes a line to the log.

## Known (read in code that already exists in the project)
- The exe imports `Direct3DCreate9` through a slot (PIH `0x58B420`, TTB `0x5E545C`, from `RiotDisplay.c`).
- IDirect3D9 slot 16 is CreateDevice; IDirect3DDevice9 slot 16 is Reset and 17 is Present (fixed by the interface).
- The game reads input through DirectInput (`RiotInput.c` hooks GetDeviceState/GetDeviceData), not window messages.
- Dear ImGui (checked in a clone, "1.93.2 WIP"): the DX9 backend has Init/Shutdown/NewFrame/RenderDrawData and
  InvalidateDeviceObjects/CreateDeviceObjects for Reset; the Win32 backend has Init(hwnd)/NewFrame and
  `ImGui_ImplWin32_WndProcHandler`; the DX9 backend saves and restores state with a state block;
  `io.IniFilename = NULL` stops it writing `imgui.ini`; `style.FontScaleMain` is the global font scale.

## Deduced (not measured)
- Hooking the vtable slots once covers every device of that class.
- Drawing in front of Present, in its own BeginScene/EndScene, should work; the backend restores the state.
- Passing every window message to the Win32 backend is enough for it to track the mouse, because the system cursor
  still moves even if the game reads the mouse through DirectInput.

## Measured in play (0.6.28n, user)
- The window is drawn over the game at the menu: the render target at Present is the back buffer.
- The white (ImGui) cursor stayed in the middle of the screen. Read in the Win32 backend: its `NewFrame` takes the
  mouse position from `GetCursorPos` when no mouse message says otherwise; so the system cursor is in the middle of the
  screen (who puts it there is not known; RiotFix never calls `SetCursorPos`).
- 0.6.28o answer (not tried): the cursor of the window is kept from the game's DirectInput mouse reads (`lX`, `lY`,
  wheel, buttons, in `RiotInput.c`'s GetDeviceState hook), mouse messages are not passed to the backend, and the game is
  given zeroed mouse and keyboard states while the window is open.

## Not known - needs measuring (user: Ghidra / Cheat Engine / test)
1. **Render target at Present.** If the engine leaves a texture as the target, the GUI would draw into it. Test: open
   the window and see whether it appears.
2. **DirectInput cooperative level of the mouse.** If it is exclusive, the system cursor may not move at all and the
   mouse cannot drive the window. Ghidra: address of the `SetCooperativeLevel` call for the mouse device (and its
   flags) in `SUFFERING.EXE`.
3. **Cutting the game's input while open.** Done in 0.6.28o for the mouse and the keyboard (not the pad), not tried. Candidate: in `RiotInput.c`, return zeroed state while
   `RiotGuiIsOpen()`. Same question for the pad (`RiotPad.c`), which also decides whether pad navigation of the
   window is wanted.
4. **Cursor.** `MouseDrawCursor` is on because the game hides the system cursor (`RiotWindow.c`); it also clips it
   to the window - needs a test.
5. **Reset.** The existing refresh-rate hook patches the same slots; the two chain by reading the slot's content. Works
   in theory, not tried; the clean fix is to move that hook onto `RiotDevice`.
6. **Which Dear ImGui release to pin.** The clone is master, not a tag. Proposal: the latest tag at the time of
   building (1.92 or later is required for `FontScaleMain`).
7. **Hotkey** (Insert by default, `[Gui] Key`, decimal virtual-key code) and font scale (text sized for 1080 lines,
   never below 1.0).

## Build
`Build.sh` / `Build.bat` look for `Vendor/imgui/imgui.cpp`. With it, they compile Dear ImGui (imgui, draw, tables,
widgets, the DX9 and Win32 backends) and `Source/RiotGuiBridge.cpp` with the C++ driver of the same compiler
(`-fno-exceptions -fno-rtti -DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD`), compile the C sources as C, and link everything with
the C++ driver (`-static -static-libgcc -ldwmapi -lgdi32 -limm32`). Without it, `RiotGuiStub.c` is linked.
`Vendor/README.md` says what to download. Not tried: the link libraries are the likeliest thing to need a change on
the first real build; `CXX` overrides the C++ compiler name (default: the C compiler's name with `gcc` -> `g++`).

## Next steps once the build is tried
Measure items 1-3, then: cut game input while open, move the refresh-rate hook onto `RiotDevice`, build the real
settings pages (they would write `RiotFix.ini`).

## Pages (0.6.28p, not compiled, not tried)
- **Display:** Show FPS (live, kept in `[Gui] ShowFps`), full screen / windowed and the size (saved in the game's own
  registry value, used the next time the game starts). The size list is what the adapter lists (X8R8G8B8, then R5G6B5
  if that lists nothing), 640x480 and up. The page says it is unavailable where the saved settings are not known
  (The Ties That Bind) or nothing valid is saved yet.
- Audio and Controller pages: not written. Asked of the user: whether the game's own window has volume or sound
  output settings.
