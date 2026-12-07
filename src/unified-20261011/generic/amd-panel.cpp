// SPDX-License-Identifier: MIT
#include "../common/endfield-amd-bridge.h"
#include "../common/endfield-amd-look.hpp"
#include <windows.h>
#include <imgui.h>
#include "../common/endfield-amd-hotkey.hpp"
#include <reshade.hpp>

namespace {
const EndfieldAmdBridgeApi* bridge() {
    const auto module = GetModuleHandleW(ENDFIELD_AMD_BRIDGE_MODULE);
    const auto query = module ? reinterpret_cast<PFN_EndfieldAmdBridgeGetApi>(
                                    GetProcAddress(module,ENDFIELD_AMD_BRIDGE_EXPORT)) : nullptr;
    return query ? query(ENDFIELD_AMD_BRIDGE_ABI,sizeof(EndfieldAmdBridgeApi)) : nullptr;
}

void draw(reshade::api::effect_runtime*) {
    const auto* api = bridge();
    if (!api) {
        ImGui::TextUnformatted("Waiting for the OptiScaler AMD Bridge.");
        return;
    }
    EndfieldAmdSettings settings{};
    api->getSettings(&settings);
    char status[512]{};
    api->getStatus(status,sizeof(status));
    bool enabled = settings.enabled != 0;
    bool compare = settings.compareOriginal != 0;
    bool character = settings.characterMask != 0;
    bool changed = ImGui::Checkbox("Neural Rendering",&enabled);
    ImGui::TextWrapped("%s", status);
    changed |= ImGui::Checkbox("Compare with original",&compare);
    if (ImGui::CollapsingHeader("NR layers", ImGuiTreeNodeFlags_DefaultOpen)) {
        const auto passes = [&changed](const char* label, uint32_t& value) {
            int count = static_cast<int>(value);
            changed |= ImGui::SliderInt(label, &count, 0, ENDFIELD_AMD_MAX_PASSES);
            value = static_cast<uint32_t>(count);
        };
        passes("Render", settings.renderPasses);
        passes("Upscaled", settings.upscaledPasses);
        passes("Present", settings.presentPasses);
    }
    if (ImGui::CollapsingHeader("NR resolution", ImGuiTreeNodeFlags_DefaultOpen)) {
        constexpr const char* names[]{"Full (100%)", "Quality (67%)", "Balanced (58%)", "Performance (50%)"};
        constexpr uint32_t percents[]{100, 67, 58, 50};
        int selected = 3;
        for (int i = 0; i < 4; ++i)
            if (settings.modelPercent == percents[i]) selected = i;
        changed |= ImGui::Combo("Working resolution", &selected, names, 4);
        settings.modelPercent = percents[selected];
    }
    if (ImGui::CollapsingHeader("NR reconstruction and depth")) {
        for (const auto& control : endfield::pipelineChoices) {
            int value = static_cast<int>(settings.*control.field);
            changed |= ImGui::Combo(control.label, &value, control.items);
            settings.*control.field = static_cast<uint32_t>(value);
        }
    }
    if (ImGui::CollapsingHeader("Adjust NR's look", ImGuiTreeNodeFlags_DefaultOpen)) {
        int style = static_cast<int>(settings.style);
        int stability = static_cast<int>(settings.detailStability);
        bool independent = settings.independentSkin != 0;
        changed |= ImGui::Combo("Style", &style, "Default\0Natural\0Cinematic\0");
        changed |= ImGui::SliderFloat("Intensity",&settings.intensity,0.f,2.f,"%.2f");
        changed |= ImGui::SliderFloat("Local tone",&settings.localTone,0.f,2.f,"%.2f");
        changed |= ImGui::SliderFloat("Local structure",&settings.localStructure,0.f,2.f,"%.2f");
        changed |= ImGui::Checkbox("Character mask",&character);
        ImGui::BeginDisabled(!character);
        changed |= ImGui::Checkbox("Independent skin", &independent);
        changed |= ImGui::SliderFloat("Character / skin", &settings.skinStructure, -1.f, 1.f, "%.2f");
        ImGui::EndDisabled();
        changed |= ImGui::Combo("Detail stability", &stability, "Auto (recommended)\0Off\0Always\0");
        settings.style = style;
        settings.independentSkin = independent;
        settings.detailStability = stability;
        if (ImGui::Button("Reset look and resolution")) {
            settings.modelPercent = 50;
            settings.intensity = 2.f;
            settings.localTone = 1.5f;
            settings.localStructure = 2.f;
            settings.style = 2;
            settings.skinStructure = 0.f;
            settings.independentSkin = 1;
            settings.detailStability = 0;
            character = true;
            changed = true;
        }
    }
    if (ImGui::CollapsingHeader("Look adjustments")) {
        bool adjust = settings.adjustLook != 0;
        changed |= ImGui::Checkbox("Adjust NR's look", &adjust);
        settings.adjustLook = adjust;
        ImGui::BeginDisabled(!adjust);
        for (const auto& control : endfield::lookControls)
            changed |= ImGui::SliderFloat(control.label, &(settings.*control.field),
                                          control.minimum, control.maximum, "%.2f");
        if (ImGui::Button("Reset look adjustments")) {
            for (const auto& control : endfield::lookControls)
                settings.*control.field = control.initial;
            changed = true;
        }
        ImGui::EndDisabled();
    }
    if (ImGui::CollapsingHeader("Exposure and preprocessing")) {
        for (const auto& control : endfield::exposureChoices) {
            if (control.items) {
                int value = static_cast<int>(settings.*control.field);
                changed |= ImGui::Combo(control.label, &value, control.items);
                settings.*control.field = static_cast<uint32_t>(value);
            } else {
                bool enabled = settings.*control.field != 0;
                changed |= ImGui::Checkbox(control.label, &enabled);
                settings.*control.field = enabled;
            }
        }
        for (const auto& control : endfield::exposureControls)
            changed |= ImGui::SliderFloat(control.label, &(settings.*control.field),
                                          control.minimum, control.maximum, "%.2f");
    }
    changed |= endfield::EditCaptureSettings(settings);
    if (!changed) return;
    settings.enabled = enabled;
    settings.compareOriginal = compare;
    settings.characterMask = character;
    api->setSettings(&settings);
}
void clearOverlay(reshade::api::effect_runtime*) {
    if (const auto* api = bridge())
        api->setReShadeMenuVisible(VK_FALSE);
}

bool onOverlay(reshade::api::effect_runtime* runtime, bool open, reshade::api::input_source) {
    if (open) {
        if (const auto* api = bridge())
            api->setReShadeMenuVisible(VK_TRUE);
    } else {
        clearOverlay(runtime);
    }
    return false;
}
}

extern "C" __declspec(dllexport) const char* NAME = "Endfield Vulkan Neural Rendering";
extern "C" __declspec(dllexport) const char* DESCRIPTION = "AMD Neural Rendering settings for the OptiScaler FSR-FG bridge";

BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        if (!reshade::register_addon(module)) return FALSE;
        reshade::register_overlay("DLSS5 (NR) - AMD Vulkan",draw);
        reshade::register_event<reshade::addon_event::reshade_open_overlay>(onOverlay);
        reshade::register_event<reshade::addon_event::destroy_effect_runtime>(clearOverlay);
    } else if (reason == DLL_PROCESS_DETACH) {
        reshade::unregister_event<reshade::addon_event::destroy_effect_runtime>(clearOverlay);
        reshade::unregister_event<reshade::addon_event::reshade_open_overlay>(onOverlay);
        reshade::unregister_overlay("DLSS5 (NR) - AMD Vulkan",draw);
        reshade::unregister_addon(module);
    }
    return TRUE;
}
