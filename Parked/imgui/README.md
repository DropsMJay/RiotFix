# Parked: the RiotFix window (Dear ImGui)

Taken out of the build in 0.6.34a; roadmap item 5. Nothing here is compiled. What it holds:

- `RiotGui.c/.h`, `RiotGuiBridge.cpp/.h`, `RiotGuiStub.c`: the draft (see `ImGui.md` for the design).
- `Vendor-README.md`: where to download Dear ImGui (MIT) and where to put it.
- `Build.sh.with-imgui`, `Build.bat.with-imgui`: the build scripts as they were, with the ImGui branch.

To bring it back: move the sources into `Source/`, add `Source/RiotGui.c` to the source lists of the build scripts (or use
the `.with-imgui` scripts), put `#include "RiotGui.h"` and the `RiotGuiApply()` call back in `RiotFix.c`, and the
`RiotGuiIsOpen/Mouse/Keyboard/KeyboardEvents` calls back in `RiotInput.c`, and restore the `[Gui]` section of the ini files.
