// SPDX-License-Identifier: MIT
#pragma once

#include "endfield-amd-bridge.h"
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <string>

namespace endfield {
// Key naming and mapping from Yukikaze's RenoDX panel.
inline std::string VirtualKeyName(uint32_t virtual_key) {
  // PrintScreen's scan code (E0 37) without its prefix names the keypad '*'.
  if (virtual_key == VK_SNAPSHOT) return "Print Screen";
  char name[64] = {};
  const UINT scan_code =
      MapVirtualKeyA(static_cast<UINT>(virtual_key), MAPVK_VK_TO_VSC);
  // The navigation block shares scan codes with the keypad; the extended bit
  // tells them apart (Insert, not "Num 0").
  bool extended = false;
  switch (virtual_key) {
    case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END:
    case VK_PRIOR: case VK_NEXT: case VK_LEFT: case VK_RIGHT:
    case VK_UP: case VK_DOWN: case VK_DIVIDE: case VK_RCONTROL:
    case VK_RMENU: case VK_LWIN: case VK_RWIN: case VK_APPS:
    case VK_NUMLOCK:
      extended = true;
      break;
    default:
      break;
  }
  const LONG lparam = static_cast<LONG>((scan_code << 16) | (extended ? (1u << 24) : 0u));
  if (scan_code != 0
      && GetKeyNameTextA(lparam, name, static_cast<int>(sizeof(name))) > 0
      && name[0] != '\0') {
    return name;
  }
  char hex[16] = {};
  snprintf(hex, sizeof(hex), "0x%02X", virtual_key);
  return hex;
}

// Maps an ImGui keyboard key to the Windows virtual-key code stored in the
// config and polled with GetAsyncKeyState on the present thread, or 0 for keys
// that are not rebindable (mouse and gamepad keys have no virtual key here).
// ImGuiKey_0..9, A..Z, F1..F24 and Keypad0..9 are sequential ranges.
inline uint32_t VkFromImGuiKey(ImGuiKey key) {
  if (key >= ImGuiKey_0 && key <= ImGuiKey_9) return uint32_t('0') + (key - ImGuiKey_0);
  if (key >= ImGuiKey_A && key <= ImGuiKey_Z) return uint32_t('A') + (key - ImGuiKey_A);
  if (key >= ImGuiKey_F1 && key <= ImGuiKey_F24) return VK_F1 + (key - ImGuiKey_F1);
  if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9)
    return VK_NUMPAD0 + (key - ImGuiKey_Keypad0);
  switch (key) {
    case ImGuiKey_Tab: return VK_TAB;
    case ImGuiKey_LeftArrow: return VK_LEFT;
    case ImGuiKey_RightArrow: return VK_RIGHT;
    case ImGuiKey_UpArrow: return VK_UP;
    case ImGuiKey_DownArrow: return VK_DOWN;
    case ImGuiKey_PageUp: return VK_PRIOR;
    case ImGuiKey_PageDown: return VK_NEXT;
    case ImGuiKey_Home: return VK_HOME;
    case ImGuiKey_End: return VK_END;
    case ImGuiKey_Insert: return VK_INSERT;
    case ImGuiKey_Delete: return VK_DELETE;
    case ImGuiKey_Backspace: return VK_BACK;
    case ImGuiKey_Space: return VK_SPACE;
    case ImGuiKey_Enter: return VK_RETURN;
    case ImGuiKey_KeypadEnter: return VK_RETURN;
    case ImGuiKey_LeftCtrl: return VK_LCONTROL;
    case ImGuiKey_RightCtrl: return VK_RCONTROL;
    case ImGuiKey_LeftShift: return VK_LSHIFT;
    case ImGuiKey_RightShift: return VK_RSHIFT;
    case ImGuiKey_LeftAlt: return VK_LMENU;
    case ImGuiKey_RightAlt: return VK_RMENU;
    case ImGuiKey_LeftSuper: return VK_LWIN;
    case ImGuiKey_RightSuper: return VK_RWIN;
    case ImGuiKey_Menu: return VK_APPS;
    case ImGuiKey_Apostrophe: return VK_OEM_7;
    case ImGuiKey_Comma: return VK_OEM_COMMA;
    case ImGuiKey_Minus: return VK_OEM_MINUS;
    case ImGuiKey_Period: return VK_OEM_PERIOD;
    case ImGuiKey_Slash: return VK_OEM_2;
    case ImGuiKey_Semicolon: return VK_OEM_1;
    case ImGuiKey_Equal: return VK_OEM_PLUS;
    case ImGuiKey_LeftBracket: return VK_OEM_4;
    case ImGuiKey_Backslash: return VK_OEM_5;
    case ImGuiKey_RightBracket: return VK_OEM_6;
    case ImGuiKey_GraveAccent: return VK_OEM_3;
    case ImGuiKey_CapsLock: return VK_CAPITAL;
    case ImGuiKey_ScrollLock: return VK_SCROLL;
    case ImGuiKey_NumLock: return VK_NUMLOCK;
    case ImGuiKey_PrintScreen: return VK_SNAPSHOT;
    case ImGuiKey_Pause: return VK_PAUSE;
    case ImGuiKey_KeypadDecimal: return VK_DECIMAL;
    case ImGuiKey_KeypadDivide: return VK_DIVIDE;
    case ImGuiKey_KeypadMultiply: return VK_MULTIPLY;
    case ImGuiKey_KeypadSubtract: return VK_SUBTRACT;
    case ImGuiKey_KeypadAdd: return VK_ADD;
    default: return 0;
  }
}

inline bool EditHotkey(const char* name, uint32_t& virtualKey, uint32_t otherKey,
                       bool& capturing, int& lastFrame) {
    ImGui::PushID(name);
    const int frame = ImGui::GetFrameCount();
    if (frame != lastFrame + 1)
        capturing = false;
    lastFrame = frame;

    ImGui::TextUnformatted(name);
    ImGui::SameLine();
    const std::string label = (capturing ? "Press a key (Esc cancels)" :
                              virtualKey == 0 ? "Off" : VirtualKeyName(virtualKey)) +
                              std::string("###EndfieldNRToggleKey");
    if (ImGui::Button(label.c_str())) {
        capturing = !capturing;
        ImGui::PopID();
        return false;
    }
    ImGui::SameLine();
    const bool disable = ImGui::SmallButton("Disable");
    ImGui::PopID();
    if (disable) {
        capturing = false;
        const bool changed = virtualKey != 0;
        virtualKey = 0;
        return changed;
    }
    if (!capturing)
        return false;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        capturing = false;
        return false;
    }
    for (int index = ImGuiKey_NamedKey_BEGIN; index < ImGuiKey_NamedKey_END; ++index) {
        const auto key = static_cast<ImGuiKey>(index);
        const auto code = VkFromImGuiKey(key);
        if (code != 0 && code != otherKey && ImGui::IsKeyPressed(key, false)) {
            capturing = false;
            const bool changed = virtualKey != code;
            virtualKey = code;
            return changed;
        }
    }
    return false;
}

inline bool EditCaptureSettings(EndfieldAmdSettings& settings) {
    static bool toggleCapture = false;
    static bool screenshotCapture = false;
    static int lastToggleFrame = -1;
    static int lastScreenshotFrame = -1;
    bool changed = EditHotkey("NR toggle key", settings.toggleKey, settings.screenshotKey,
                              toggleCapture, lastToggleFrame);
    if (toggleCapture)
        screenshotCapture = false;
    changed |= EditHotkey("Screenshot key", settings.screenshotKey, settings.toggleKey,
                          screenshotCapture, lastScreenshotFrame);
    if (screenshotCapture)
        toggleCapture = false;
    changed |= ImGui::InputText("Screenshot folder", settings.screenshotDirectory,
                                sizeof(settings.screenshotDirectory),
                                ImGuiInputTextFlags_EnterReturnsTrue);
    ImGui::TextDisabled("Default: DLSS5 Screenshots in the game folder");
    return changed;
}
}
