# Vendor

Third-party code that is not part of RiotFix and is not kept in the project's sources.

## imgui (optional)

Dear ImGui, MIT licence. Needed only for the RiotFix window (`[Debug] iGuiWindow`); without it the build links `Source/RiotGuiStub.c` and
everything else is unchanged.

1. Download a release from https://github.com/ocornut/imgui/releases ("Source code (zip)"). Version 1.92 or newer
   is required (`style.FontScaleMain`). The newest one is the right choice; v1.93.1 is the one this was built and
   linked with (`git clone --depth 1 --branch v1.93.1 https://github.com/ocornut/imgui Vendor/imgui`).
2. Unzip it so that this file exists: `Vendor/imgui/imgui.cpp` (the zip's top folder is called `imgui-<version>`:
   rename it to `imgui`). `Vendor/imgui/backends/` must be next to it.
3. Run `Build.sh` or `Build.bat`. The last line says "with Dear ImGui" or "without Dear ImGui".

The ImGui objects are kept in `Build/imgui` and made again only when their source changes (`Build.sh`) or when the
folder is deleted (`Build.bat`).
