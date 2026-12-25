/*
 * RiotGuiBridge - the only place that knows Dear ImGui
 *
 * Back in the build in 0.6.61a (the window drew in play in 0.6.28n; the pages Live settings and Measurements are new and not tried). Needs Vendor/imgui (the repository's own folder, any release from
 * 1.92 on: the font scale used here is style.FontScaleMain) and is built only when that folder is there; otherwise
 * RiotGuiStub.c stands in. Compile it with -IVendor/imgui -IVendor/imgui/backends -fno-exceptions -fno-rtti.
 *
 * What it does, in the order a frame goes: Dear ImGui is started with the game's device and window; every window
 * message is passed to its Win32 backend; and while the window is open, in front of each Present, one frame is
 * built and drawn into the back buffer between a BeginScene and an EndScene of its own. On a Reset the backend's
 * device objects are dropped before and made again after, as its own documentation says.
 *
 * Measured in play (0.6.28n): the window is drawn over the game, so the render target at Present is the back buffer.
 * The system cursor sits in the middle of the screen and the Win32 backend reads it, so the cursor here comes from
 * the game's DirectInput mouse instead (RiotGuiBridgeMouse).
 *
 * Licence: MIT
 */
#include <windows.h>
#include <d3d9.h>
#include "imgui.h"
#include "imgui_impl_dx9.h"
#include "imgui_impl_win32.h"
#include <stdio.h>
#include <string.h>
#include "RiotGuiBridge.h"
#include "RiotLive.h"
#include "RiotFlashlightShadow.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam);

static bool Ready;
static HWND GameWindow;
static float MouseX = -1.0f, MouseY;   /* the window's own cursor; negative until first used */
static bool ButtonDown[5];

/* The frame times of the last 240 frames. Recorded once a frame from RiotGuiBridgeFrame, whichever page or overlay is on screen, so that a hitch
 * is in the graph even when the window was shut at the time. */
static const int FrameCount = 240;
static float FrameTimes[FrameCount];
static int FrameAt;

static void RecordFrame(void) {
    FrameTimes[FrameAt] = ImGui::GetIO().DeltaTime * 1000.0f;
    FrameAt = (FrameAt + 1) % FrameCount;
}

/* Average, worst and the number of frames over 25 ms (a hitch the eye sees at 60 per second) in the record. */
static void SumFrames(float *Average, float *Worst, int *Slow) {
    float Sum = 0.0f;
    *Worst = 0.0f; *Slow = 0;
    for (int Index = 0; Index < FrameCount; Index++) {
        Sum += FrameTimes[Index];
        if (FrameTimes[Index] > *Worst) *Worst = FrameTimes[Index];
        if (FrameTimes[Index] > 25.0f) (*Slow)++;
    }
    *Average = Sum / (float)FrameCount;
}

/* The frame rate in a corner, and under it, when asked, the frame time graph: no title bar, a faint background, and it takes no input. */
static void DrawFps(bool Graph) {
    ImGui::SetNextWindowPos(ImVec2(8.0f, 8.0f));
    ImGui::SetNextWindowBgAlpha(0.35f);
    const ImGuiWindowFlags Flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
    if (ImGui::Begin("RiotFixFps", nullptr, Flags)) {
        ImGui::Text("%.0f FPS", (double)ImGui::GetIO().Framerate);
        if (Graph) {
            float Average, Worst;
            int Slow;
            SumFrames(&Average, &Worst, &Slow);
            ImGui::Text("avg %.1f ms  worst %.1f ms  over 25 ms: %d", (double)Average, (double)Worst, Slow);
            char Top[32];
            snprintf(Top, sizeof Top, "%.0f ms", (double)(Worst > 33.0f ? Worst : 33.0f));
            ImGui::PlotLines("##overlayframes", FrameTimes, FrameCount, FrameAt, Top, 0.0f, Worst > 33.0f ? Worst : 33.0f, ImVec2(400.0f, 70.0f));
        }
    }
    ImGui::End();
}

/* What was picked on the page and not saved yet; taken again from what is saved each time the window opens. */
static int PendingWindowed, PendingWidth, PendingHeight;

static void DrawMeasurePage(void);

static void DrawDisplayPage(const RiotGuiStatus *Status, const RiotGuiActions *Actions) {
    if (Status->JustOpened) { PendingWindowed = Status->Windowed; PendingWidth = Status->Width; PendingHeight = Status->Height; }
    bool ShowFps = Status->ShowFps != 0;
    if (ImGui::Checkbox("Show FPS", &ShowFps)) Actions->SetShowFps(ShowFps ? 1 : 0);
    ImGui::SameLine();
    bool ShowGraph = Status->ShowGraph != 0;
    if (ImGui::Checkbox("Frame time graph (stays while you play)", &ShowGraph)) Actions->SetShowGraph(ShowGraph ? 1 : 0);
    DrawMeasurePage();   /* 0.6.62j: what was the Measurements page */
    ImGui::Separator();
    if (!Status->DisplayAvailable) {
        ImGui::TextWrapped("The display type and size can be changed here only where the game's saved settings are known "
                           "(The Suffering), and only after the game's own window has been closed with OK once.");
        return;
    }
    ImGui::Text("Saved: %s, %d x %d", Status->Windowed ? "windowed" : "full screen", Status->Width, Status->Height);
    ImGui::RadioButton("Full screen", &PendingWindowed, 0);
    ImGui::SameLine();
    ImGui::RadioButton("Windowed", &PendingWindowed, 1);
    char Preview[40];
    snprintf(Preview, sizeof Preview, "%d x %d", PendingWidth, PendingHeight);
    if (ImGui::BeginCombo("Size", Preview)) {
        for (int Index = 0; Index < Status->ModeCount; Index++) {
            const RiotGuiMode &Mode = Status->Modes[Index];
            char Label[40];
            snprintf(Label, sizeof Label, "%d x %d", Mode.Width, Mode.Height);
            const bool Picked = Mode.Width == PendingWidth && Mode.Height == PendingHeight;
            if (ImGui::Selectable(Label, Picked)) { PendingWidth = Mode.Width; PendingHeight = Mode.Height; }
            if (Picked) ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    const bool Changed = PendingWindowed != Status->Windowed || PendingWidth != Status->Width || PendingHeight != Status->Height;
    ImGui::BeginDisabled(!Changed);
    if (ImGui::Button("Save")) Actions->SaveDisplay(PendingWindowed, PendingWidth, PendingHeight);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("used the next time the game starts");
}

/* A slider that takes a typed number on a double click (Dear ImGui's own way is Ctrl + click). The first click of the double click has already moved the
 * value to where the mouse was, so the value from before it is put back, and the slider's text box is asked for. A typed value is held to the slider's range.
 * Tried with Dear ImGui 1.93.1 on a window with no graphics: the double click puts the box up, a typed number is taken and held to the range. */
static bool TypedSlider(const char *Label, float *Value, float Min, float Max, float *Saved) {
    const float Before = *Value;
    const bool Changed = ImGui::SliderFloat(Label, Value, Min, Max, "%.3f", ImGuiSliderFlags_AlwaysClamp);
    if (ImGui::IsItemActivated() && !ImGui::IsMouseDoubleClicked(0)) *Saved = Before;   /* the second click of a double click is not a new start */
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { *Value = *Saved; ImGui::SetKeyboardFocusHere(-1); }
    return Changed;
}

/* One live item: a switch as a check box, a number as a slider with its Default button and the line to write in RiotFix.ini to keep the value. */
static void DrawLiveItem(int Index, const RiotLiveItem *Item) {
    static float BeforeClick[64];   /* what each slider held before the click that is now on it (RiotLive keeps at most 64) */
    ImGui::PushID(Index);
    if (Item->Switch) {
        bool On = *Item->Switch != 0;
        if (ImGui::Checkbox(Item->Name, &On)) *Item->Switch = On ? 1 : 0;
        ImGui::TextDisabled("%s=%d", Item->Key, *Item->Switch);
    } else {
        ImGui::SetNextItemWidth(220.0f);
        TypedSlider(Item->Name, Item->Value, Item->Min, Item->Max, &BeforeClick[Index & 31]);
        ImGui::SameLine();
        if (ImGui::SmallButton("Default")) RiotLiveReset(Index);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Back to the value the game started with, the one RiotFix.ini gave (%.3f)", (double)Item->Started);
        ImGui::TextDisabled("%s=%.3f", Item->Key, (double)*Item->Value);
    }
    ImGui::PopID();
}

/* The numbers the modules registered in RiotLive, one section for each group (ambient occlusion, flashlight, shadows...). What a slider changes is used by the very next frame;
 * the line under it is what to write in RiotFix.ini to keep the value. */
static void DrawShadowPage(void);   /* 0.6.67v: shown inside the Flashlight section of the live page, as a tab of its own */
static void DrawLivePage(const RiotGuiActions *Actions) {
    const int Count = RiotLiveCount();
    if (Count == 0) {
        ImGui::TextWrapped("No setting is live in this session. A setting is live only when its effect is on in RiotFix.ini when the game starts "
                           "(for example fAmbientOcclusion above 0).");
    }
    const char *Groups[16];
    int GroupCount = 0;
    for (int Index = 0; Index < Count && Index < 64; Index++) {   /* the groups, in the order they first appear (a group may be registered by two modules) */
        const char *const Name = RiotLiveAt(Index)->Group;
        bool Known = false;
        for (int G = 0; G < GroupCount; G++) if (strcmp(Groups[G], Name) == 0) Known = true;
        if (!Known && GroupCount < 16) Groups[GroupCount++] = Name;
    }
    {   /* 0.6.67v: the Flashlight section always exists, as the flashlight shadow page lives in it */
        bool Known = false;
        for (int G = 0; G < GroupCount; G++) if (strcmp(Groups[G], "Flashlight") == 0) Known = true;
        if (!Known && GroupCount < 16) Groups[GroupCount++] = "Flashlight";
    }
    for (int First = 1; First < GroupCount; First++) {   /* 0.6.70r: the groups in alphabetical order (the items are, in RiotLive) */
        const char *const Moving = Groups[First];
        int At = First;
        while (At > 0 && _stricmp(Groups[At - 1], Moving) > 0) { Groups[At] = Groups[At - 1]; At--; }
        Groups[At] = Moving;
    }
    /* 0.6.61q: one collapsing section for each group, in a scrolling area, instead of a tab for each; the two buttons under it stay in view. */
    if (GroupCount > 0 && ImGui::BeginChild("LiveGroups", ImVec2(0, -(ImGui::GetFrameHeightWithSpacing() * 2.0f + 10.0f)))) {
        for (int G = 0; G < GroupCount; G++) {
            if (!ImGui::CollapsingHeader(Groups[G], G == 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0)) continue;
            const bool Flashlight = strcmp(Groups[G], "Flashlight") == 0;
            if (Flashlight && !ImGui::BeginTabBar("FlashlightTabs")) continue;
            if (!Flashlight || ImGui::BeginTabItem("Settings")) {   /* the Flashlight section has two tabs: its sliders, and the shadow page */
                for (int Index = 0; Index < Count && Index < 64; Index++) {
                    const RiotLiveItem *Item = RiotLiveAt(Index);
                    if (strcmp(Item->Group, Groups[G]) == 0) DrawLiveItem(Index, Item);
                }
                if (Flashlight) ImGui::EndTabItem();
            }
            if (Flashlight) {
                if (ImGui::BeginTabItem("Shadow")) { DrawShadowPage(); ImGui::EndTabItem(); }
                ImGui::EndTabBar();
            }
        }
    }
    if (GroupCount > 0) ImGui::EndChild();
    ImGui::Separator();
    if (ImGui::Button("Reload RiotFix.ini")) Actions->ReloadIni();
    ImGui::SameLine();
    ImGui::TextDisabled("reads the live settings from the file again");
    if (Count > 0) {
        if (ImGui::Button("Save to RiotFix.ini")) Actions->SaveIni();
        ImGui::SameLine();
        ImGui::TextDisabled("writes the values of every section into the file");
    }
}

/* The frame time of the last 240 frames, to see what a setting costs (0.6.62j: drawn in the Display page). */
static void DrawMeasurePage(void) {
    const ImGuiIO &Io = ImGui::GetIO();
    float Average, Worst;
    int Slow;
    SumFrames(&Average, &Worst, &Slow);
    ImGui::Text("%.0f frames per second, %.2f ms a frame (the last %d: %.2f ms on average, %.2f ms the worst, %d over 25 ms)", (double)Io.Framerate, (double)(1000.0f / (Io.Framerate > 0.0f ? Io.Framerate : 1.0f)), FrameCount, (double)Average, (double)Worst, Slow);
    ImGui::PlotLines("##frames", FrameTimes, FrameCount, FrameAt, nullptr, 0.0f, Worst > 33.0f ? Worst : 33.0f, ImVec2(380.0f, 80.0f));
    ImGui::Text("The picture is %.0f x %.0f", (double)Io.DisplaySize.x, (double)Io.DisplaySize.y);
}

/* 0.6.62a: the files of the Presets folder, each with an Apply button. Applying writes the preset's lines into RiotFix.ini; most graphics options are read when the game starts. */
static void DrawPresetsPage(const RiotGuiActions *Actions) {
    const int Count = Actions->PresetCount();
    if (Count == 0) ImGui::TextWrapped("No preset found. A preset is a .ini file in a Presets folder beside RiotFix.ini.");
    ImGui::TextWrapped("Apply writes the preset into RiotFix.ini (a copy of the old file is kept as RiotFix.ini.bak). The settings with a slider change now; the others are read when the game starts, so restart it.");
    ImGui::Separator();
    for (int Index = 0; Index < Count; Index++) {
        ImGui::PushID(Index);
        if (ImGui::Button("Apply")) Actions->ApplyPreset(Index);
        ImGui::SameLine();
        ImGui::Text("%s", Actions->PresetName(Index));
        const char *Note = Actions->PresetNote(Index);
        if (Note[0]) ImGui::TextDisabled("%s", Note);
        ImGui::PopID();
    }
}

/* 0.6.67l: what the flashlight's depth map is given, draw by draw, with a box to leave a shape out of the map at once. A shape is a kind (spot: a character or a prop lit by the flashlight; mask: the world),
 * its vertex count and its primitive count; every draw with that shape goes together. Fates: d drawn into the map, a admitted with its alpha, o another camera, b blended and left out, s left out by a
 * skip. Needs iFlashlightDynamicShadow=1 and the flashlight on. */
static void DrawShadowPage(void) {
    RiotFlashlightShadowShapesWatch();
    static bool Freeze;
    static float Near;
    ImGui::TextWrapped("The draws the flashlight's depth map is given, by shape (kind, vertices x primitives). Tick Left out to take a shape out of the map now: the light changes in the next frame. "
                       "Stand still with the flashlight on and the shadow wrong, tick the shapes that sit at the camera (those with their origin behind it come first), and see what the light does. "
                       "Needs iFlashlightDynamicShadow=1.");
    if (ImGui::Checkbox("Freeze the list", &Freeze)) RiotFlashlightShadowShapeFreeze(Freeze ? 1 : 0);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(220.0f);
    ImGui::SliderFloat("Show only nearer than (units; 0 = all)", &Near, 0.0f, 60000.0f, "%.0f");
    ImGui::Separator();
    ImGui::TextUnformatted("Where the light is, seen from the camera (game units; 4096 to the metre in The Suffering)");
    for (int Class = 0; Class < 2; Class++) {
        RiotShadowPose Pose;
        if (!RiotFlashlightShadowPoseInfo(Class, &Pose)) { ImGui::TextDisabled("%s light: no draw seen yet", Class ? "mask (the cone on the world)" : "spot (the flashlight on the objects)"); continue; }
        ImGui::Text("%s light: %.0f ahead, %.0f to the right, %.0f up = %.2f m away; aimed %.1f degrees off the view; depth w %.0f%s",
                    Class ? "mask" : "spot", Pose.Along, Pose.Side, Pose.Up, Pose.Distance / Pose.UnitsPerMetre, Pose.Angle, Pose.LightW, Pose.LightW < 0.0 ? " (BEHIND the camera)" : "");
        if (Pose.ApexMoved) ImGui::TextDisabled("    the lookup uses the apex moved back: %.0f ahead, %.0f right, %.0f up (frame %u)", Pose.MovedAlong, Pose.MovedSide, Pose.MovedUp, Pose.Frame);
    }
    int SoloClass = 0; unsigned SoloV = 0, SoloP = 0;
    const bool SoloOn = RiotFlashlightShadowSoloGet(&SoloClass, &SoloV, &SoloP) != 0;
    if (SoloOn) {
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "SOLO: only %s %u x %u is drawn into the map", SoloClass ? "mask" : "spot", SoloV, SoloP);
        ImGui::SameLine();
        if (ImGui::Button("Solo off")) RiotFlashlightShadowSolo(0, 0, 0, 0);
    }
    int MapPixels = RiotFlashlightShadowViewSizeGet();
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::SliderInt("Map size in the corner (pixels)", &MapPixels, 128, 1000)) RiotFlashlightShadowViewSize(MapPixels);
    float NearMetres = RiotFlashlightShadowNearGet();
    ImGui::SetNextItemWidth(220.0f);
    if (ImGui::SliderFloat("Nothing closer than this to the light casts a shadow (m)", &NearMetres, 0.0f, 2.0f, "%.2f")) RiotFlashlightShadowNear(NearMetres);
    int Available = 0;
    int View = RiotPixelLightMaskViewGet(&Available);
    ImGui::TextUnformatted("Cone on the world:");
    ImGui::SameLine(); if (ImGui::RadioButton("normal", View == 0)) RiotPixelLightMaskViewSet(0);
    ImGui::SameLine(); if (ImGui::RadioButton("shadow alone", View == 1)) RiotPixelLightMaskViewSet(1);
    ImGui::SameLine(); if (ImGui::RadioButton("shadow upside down", View == 2)) RiotPixelLightMaskViewSet(2);
    if (!Available) { ImGui::SameLine(); ImGui::TextDisabled("(needs iFlashlightWorldShadow=1)"); }
    if (ImGui::Button("Write this to the log")) RiotFlashlightShadowWriteLog("written by the button");
    ImGui::SameLine();
    ImGui::TextDisabled("the poses, the table, the solo and the skip line; every tick is logged too");
    /* 0.6.67n: the lights behind the draws. The map is made from ONE light; the draws "spot" are lit by several (the flashlight, the towers' searchlights, lamps). */
    if (ImGui::CollapsingHeader("Lights seen in the last frame (click Solo to draw only the draws of one light into the map)", ImGuiTreeNodeFlags_DefaultOpen)) {
        RiotShadowLight Lamps[64];
        const int Lamp = RiotFlashlightShadowLightList(Lamps, 64);
        const double PerMetre = RiotFlashlightShadowUnitsPerMetre();
        if (Lamp == 0) ImGui::TextDisabled("No draw yet.");
        else if (ImGui::BeginTable("ShadowLights", 11, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit, ImVec2(0.0f, ImGui::GetTextLineHeightWithSpacing() * 6.5f))) {
            ImGui::TableSetupScrollFreeze(0, 1);
            const char *const Heads[11] = { "Solo", "Kind", "Ahead", "Right", "Up", "Metres", "Aim off view", "Draws", "d (in the map)", "a", "o  b  s" };
            for (int Column = 0; Column < 11; Column++) ImGui::TableSetupColumn(Heads[Column]);
            ImGui::TableHeadersRow();
            for (int Index = 0; Index < Lamp; Index++) {
                const RiotShadowLight &L = Lamps[Index];
                ImGui::TableNextRow();
                ImGui::PushID(1000 + Index);
                ImGui::TableNextColumn();
                const bool Alone = L.Solo != 0;
                if (ImGui::RadioButton("##sololight", Alone)) RiotFlashlightShadowSoloLight(Alone ? 0 : 1, L.Class, L.Along, L.Side, L.Up);
                ImGui::TableNextColumn(); ImGui::TextUnformatted(L.Class ? "mask" : "spot");
                ImGui::TableNextColumn(); ImGui::Text("%.0f", L.Along);
                ImGui::TableNextColumn(); ImGui::Text("%.0f", L.Side);
                ImGui::TableNextColumn(); ImGui::Text("%.0f", L.Up);
                ImGui::TableNextColumn(); ImGui::Text("%.2f", L.Distance / PerMetre);
                ImGui::TableNextColumn(); ImGui::Text("%.1f", L.Angle);
                ImGui::TableNextColumn(); ImGui::Text("%u", L.Draws);
                ImGui::TableNextColumn(); ImGui::Text("%u", L.Fate[0]);
                ImGui::TableNextColumn(); ImGui::Text("%u", L.Fate[1]);
                ImGui::TableNextColumn(); ImGui::Text("%u  %u  %u", L.Fate[2], L.Fate[3], L.Fate[4]);
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("Ahead / right / up: where the light is, in the camera's own axes (game units). The flashlight is near the camera and aimed along the view; a light far away or aimed elsewhere is another lamp.");
    }
    RiotShadowShape Rows[192];
    unsigned Frame = 0;
    const int Count = RiotFlashlightShadowShapeList(Rows, 192, &Frame);
    if (Count == 0) {
        ImGui::TextDisabled("No draw yet: switch the flashlight on (and check iFlashlightDynamicShadow=1 in RiotFix.ini).");
    } else {
        ImGui::TextDisabled("frame %u: %d shapes. Distances are along the camera's view, in game units (4096 to the metre).", Frame, Count);
    }
    const float Room = ImGui::GetFrameHeightWithSpacing() * 5.0f + 12.0f;
    if (ImGui::BeginTable("ShadowShapes", 11, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit, ImVec2(0.0f, -Room))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Left out");
        ImGui::TableSetupColumn("Solo");
        ImGui::TableSetupColumn("Kind");
        ImGui::TableSetupColumn("Vertices x primitives");
        ImGui::TableSetupColumn("Draws");
        ImGui::TableSetupColumn("d");
        ImGui::TableSetupColumn("a");
        ImGui::TableSetupColumn("o");
        ImGui::TableSetupColumn("b");
        ImGui::TableSetupColumn("s");
        ImGui::TableSetupColumn("Nearest origin");
        ImGui::TableHeadersRow();
        for (int Index = 0; Index < Count; Index++) {
            const RiotShadowShape &Shape = Rows[Index];
            if (Near > 0.0f && Shape.Behind == 0 && !(Shape.Nearest > 0.0 && Shape.Nearest <= (double)Near)) continue;
            ImGui::TableNextRow();
            ImGui::PushID(Index);
            ImGui::TableNextColumn();
            bool Out = Shape.LeftOut != 0;
            if (ImGui::Checkbox("##out", &Out)) RiotFlashlightShadowShapeLeaveOut(Shape.Vertices, Shape.Primitives, Out ? 1 : 0);
            ImGui::TableNextColumn();
            const bool Alone = SoloOn && SoloClass == Shape.Class && SoloV == Shape.Vertices && SoloP == Shape.Primitives;
            if (ImGui::RadioButton("##solo", Alone)) RiotFlashlightShadowSolo(Alone ? 0 : 1, Shape.Class, Shape.Vertices, Shape.Primitives);
            ImGui::TableNextColumn(); ImGui::TextUnformatted(Shape.Class ? "mask" : "spot");
            ImGui::TableNextColumn(); ImGui::Text("%u x %u", Shape.Vertices, Shape.Primitives);
            ImGui::TableNextColumn(); ImGui::Text("%u", Shape.Draws);
            for (int Fate = 0; Fate < 5; Fate++) { ImGui::TableNextColumn(); ImGui::Text("%u", Shape.Fate[Fate]); }
            ImGui::TableNextColumn();
            if (Shape.Behind > 0 && Shape.Nearest <= 0.0) ImGui::Text("behind the camera (%u)", Shape.Behind);
            else if (Shape.Behind > 0) ImGui::Text("%.0f (%.1f m), %u behind the camera", Shape.Nearest, Shape.Nearest / 4096.0, Shape.Behind);
            else ImGui::Text("%.0f (%.1f m)", Shape.Nearest, Shape.Nearest / 4096.0);
            ImGui::PopID();
        }
        ImGui::EndTable();
    }
    ImGui::Separator();
    if (ImGui::Button("Leave out what is behind the camera and in the map")) {
        for (int Index = 0; Index < Count; Index++)
            if (Rows[Index].Behind > 0 && Rows[Index].Fate[0] + Rows[Index].Fate[1] > 0) RiotFlashlightShadowShapeLeaveOut(Rows[Index].Vertices, Rows[Index].Primitives, 1);
    }
    ImGui::SameLine();
    if (ImGui::Button("Back to RiotFix.ini's list")) RiotFlashlightShadowShapesFromIni();
    char Line[1024];
    RiotFlashlightShadowShapeLine(Line, sizeof Line);
    ImGui::SetNextItemWidth(-90.0f);
    ImGui::InputText("##shadowline", Line, sizeof Line, ImGuiInputTextFlags_ReadOnly);
    ImGui::SameLine();
    if (ImGui::Button("Copy")) ImGui::SetClipboardText(Line);
    ImGui::TextDisabled("The line above is what to write in [Debug] of RiotFix.ini to keep the choice for the next run.");
}

static void DrawWindow(const RiotGuiStatus *Status, const RiotGuiActions *Actions) {
    {   /* 0.6.61r: a window that starts big enough for the sliders and their labels: 780 wide, 70% of the picture's height (at most 820) */
        const ImGuiIO &Size = ImGui::GetIO();
        float Height = Size.DisplaySize.y * 0.70f;
        if (Height > 820.0f) Height = 820.0f;
        if (Height < 420.0f) Height = 420.0f;
        ImGui::SetNextWindowSize(ImVec2(780.0f, Height), ImGuiCond_FirstUseEver);
    }
    if (ImGui::Begin("RiotFix")) {
        ImGui::Text("RiotFix %s - %s", Status->Version, Status->Game);
        if (ImGui::BeginTabBar("RiotFixPages")) {
            if (ImGui::BeginTabItem("Live settings")) { DrawLivePage(Actions); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Presets")) { DrawPresetsPage(Actions); ImGui::EndTabItem(); }
            if (ImGui::BeginTabItem("Display")) { DrawDisplayPage(Status, Actions); ImGui::EndTabItem(); }
            ImGui::EndTabBar();
        }
        if (Status->Message) { ImGui::Separator(); ImGui::TextWrapped("%s", Status->Message); }
    }
    ImGui::End();
}

int RiotGuiBridgeAvailable(void) { return 1; }

int RiotGuiBridgeInit(void *Device, void *Window) {
    if (Ready) return 1;
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &Io = ImGui::GetIO();
    Io.IniFilename = nullptr;      /* no imgui.ini in the game's folder */
    Io.LogFilename = nullptr;
    if (!ImGui_ImplWin32_Init(Window)) { ImGui::DestroyContext(); return 0; }
    if (!ImGui_ImplDX9_Init(static_cast<IDirect3DDevice9 *>(Device))) {
        ImGui_ImplWin32_Shutdown(); ImGui::DestroyContext(); return 0;
    }
    GameWindow = static_cast<HWND>(Window);
    Ready = true;
    return 1;
}

void RiotGuiBridgeShutdown(void) {
    if (!Ready) return;
    ImGui_ImplDX9_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    Ready = false;
}

void RiotGuiBridgeBeforeReset(void) { if (Ready) ImGui_ImplDX9_InvalidateDeviceObjects(); }
void RiotGuiBridgeAfterReset(int Succeeded) { if (Ready && Succeeded) ImGui_ImplDX9_CreateDeviceObjects(); }

int RiotGuiBridgeMessage(void *Window, unsigned Message, unsigned long WParam, long LParam, int Open) {
    if (!Ready) return 0;
    /* Always, so that its idea of the keys and the mouse stays right while the window is shut. */
    const bool Mouse = Message >= WM_MOUSEFIRST && Message <= WM_MOUSELAST;
    /* Mouse messages are not passed on: the cursor and the buttons come from RiotGuiBridgeMouse. */
    if (!Mouse) ImGui_ImplWin32_WndProcHandler(static_cast<HWND>(Window), Message, static_cast<WPARAM>(WParam), static_cast<LPARAM>(LParam));
    if (!Open) return 0;
    const ImGuiIO &Io = ImGui::GetIO();
    const bool Key = Message == WM_KEYDOWN || Message == WM_KEYUP || Message == WM_SYSKEYDOWN || Message == WM_SYSKEYUP || Message == WM_CHAR;
    return (Mouse && Io.WantCaptureMouse) || (Key && Io.WantCaptureKeyboard);
}

void RiotGuiBridgeMouse(long Dx, long Dy, long Wheel, const unsigned char *Buttons, int ButtonCount) {
    if (!Ready) return;
    RECT Client;
    if (!GetClientRect(GameWindow, &Client)) return;
    const float Width = (float)Client.right, Height = (float)Client.bottom;
    if (MouseX < 0.0f) { MouseX = Width * 0.5f; MouseY = Height * 0.5f; }
    MouseX += (float)Dx;
    MouseY += (float)Dy;
    if (MouseX < 0.0f) MouseX = 0.0f;
    if (MouseY < 0.0f) MouseY = 0.0f;
    if (MouseX > Width - 1.0f) MouseX = Width - 1.0f;
    if (MouseY > Height - 1.0f) MouseY = Height - 1.0f;
    ImGuiIO &Io = ImGui::GetIO();
    Io.AddMousePosEvent(MouseX, MouseY);
    for (int Index = 0; Index < ButtonCount && Index < 5; Index++) {
        const bool Down = (Buttons[Index] & 0x80) != 0;
        if (Down != ButtonDown[Index]) { ButtonDown[Index] = Down; Io.AddMouseButtonEvent(Index, Down); }
    }
    if (Wheel) Io.AddMouseWheelEvent(0.0f, (float)Wheel / 120.0f);
}

void RiotGuiBridgeFrame(void *Device, const RiotGuiStatus *Status, const RiotGuiActions *Actions, int Open) {
    if (!Ready) return;
    IDirect3DDevice9 *const Direct = static_cast<IDirect3DDevice9 *>(Device);
    if (Direct->TestCooperativeLevel() != D3D_OK) return;   /* lost or not yet reset */
    RECT Client;
    if (GetClientRect(GameWindow, &Client)) {
        /* The text is a size meant for 1080 lines; below that it is left as it is rather than made unreadable. */
        const float Scale = (float)(Client.bottom - Client.top) / 1080.0f;
        ImGui::GetStyle().FontScaleMain = Scale > 1.0f ? Scale : 1.0f;
    }
    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    /* The backend has just put the system cursor's position in the queue; ours goes after it, so it is the one used. */
    if (MouseX >= 0.0f) ImGui::GetIO().AddMousePosEvent(MouseX, MouseY);
    ImGui::NewFrame();
    ImGui::GetIO().MouseDrawCursor = Open != 0;   /* the cursor is ours only while the window is open */
    RecordFrame();
    if (Status->ShowFps || Status->ShowGraph) DrawFps(Status->ShowGraph != 0);
    if (Open) DrawWindow(Status, Actions);
    ImGui::Render();
    /* 0.6.69c: the backend sets the states it needs and puts the game's back with a state block, which does not go through the watchers of the other modules (RiotSoftParticles read its
     * ZENABLE 0 as the game's own for every frame with the flashlight off): they leave the states alone while the window is drawn. */
    RiotFlashlightShadowHold(1);
    if (Direct->BeginScene() >= 0) {
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        Direct->EndScene();
    }
    RiotFlashlightShadowHold(0);
}
