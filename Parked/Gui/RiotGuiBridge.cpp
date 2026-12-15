/*
 * RiotGuiBridge - the only place that knows Dear ImGui
 *
 * DRAFT (not compiled, not tried in play). Needs Vendor/imgui (the repository's own folder, any release from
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
#include "RiotGuiBridge.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam);

static bool Ready;
static HWND GameWindow;
static float MouseX = -1.0f, MouseY;   /* the window's own cursor; negative until first used */
static bool ButtonDown[5];

/* The frame rate in a corner: no title bar, no background to speak of, and it takes no input. */
static void DrawFps(void) {
    ImGui::SetNextWindowPos(ImVec2(8.0f, 8.0f));
    ImGui::SetNextWindowBgAlpha(0.35f);
    const ImGuiWindowFlags Flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                   ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;
    if (ImGui::Begin("RiotFixFps", nullptr, Flags)) ImGui::Text("%.0f FPS", (double)ImGui::GetIO().Framerate);
    ImGui::End();
}

/* What was picked on the page and not saved yet; taken again from what is saved each time the window opens. */
static int PendingWindowed, PendingWidth, PendingHeight;

static void DrawDisplayPage(const RiotGuiStatus *Status, const RiotGuiActions *Actions) {
    if (!ImGui::CollapsingHeader("Display", ImGuiTreeNodeFlags_DefaultOpen)) return;
    if (Status->JustOpened) { PendingWindowed = Status->Windowed; PendingWidth = Status->Width; PendingHeight = Status->Height; }
    bool ShowFps = Status->ShowFps != 0;
    if (ImGui::Checkbox("Show FPS", &ShowFps)) Actions->SetShowFps(ShowFps ? 1 : 0);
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
    if (Status->Message) ImGui::TextWrapped("%s", Status->Message);
}

static void DrawWindow(const RiotGuiStatus *Status, const RiotGuiActions *Actions) {
    ImGui::SetNextWindowSize(ImVec2(420.0f, 0.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("RiotFix")) {
        ImGui::Text("RiotFix %s - %s", Status->Version, Status->Game);
        ImGui::Text("%.1f frames per second", (double)ImGui::GetIO().Framerate);
        ImGui::Separator();
        DrawDisplayPage(Status, Actions);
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
    if (Status->ShowFps) DrawFps();
    if (Open) DrawWindow(Status, Actions);
    ImGui::Render();
    if (Direct->BeginScene() >= 0) {
        ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
        Direct->EndScene();
    }
}
