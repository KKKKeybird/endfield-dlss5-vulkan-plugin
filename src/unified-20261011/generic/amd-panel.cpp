// SPDX-License-Identifier: MIT
#include "../common/endfield-amd-bridge.h"
#include <windows.h>
#include <imgui.h>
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
    if (ImGui::CollapsingHeader("NR resolution", ImGuiTreeNodeFlags_DefaultOpen)) {
        constexpr const char* names[]{"Full (100%)", "Quality (67%)", "Balanced (58%)", "Performance (50%)"};
        constexpr uint32_t percents[]{100, 67, 58, 50};
        int selected = 3;
        for (int i = 0; i < 4; ++i)
            if (settings.modelPercent == percents[i]) selected = i;
        changed |= ImGui::Combo("Working resolution", &selected, names, 4);
        settings.modelPercent = percents[selected];
    }
    if (ImGui::CollapsingHeader("Adjust NR's look", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextUnformatted("Cinematic");
        changed |= ImGui::SliderFloat("Intensity",&settings.intensity,0.f,2.f,"%.2f");
        changed |= ImGui::SliderFloat("Local tone",&settings.localTone,0.f,2.f,"%.2f");
        changed |= ImGui::SliderFloat("Local structure",&settings.localStructure,0.f,2.f,"%.2f");
        changed |= ImGui::Checkbox("Character mask",&character);
        if (ImGui::Button("Reset look and resolution")) {
            settings.modelPercent = 50;
            settings.intensity = 2.f;
            settings.localTone = 1.5f;
            settings.localStructure = 2.f;
            character = true;
            changed = true;
        }
    }
    if (!changed) return;
    settings.enabled = enabled;
    settings.compareOriginal = compare;
    settings.characterMask = character;
    api->setSettings(&settings);
}
}

extern "C" __declspec(dllexport) const char* NAME = "Endfield Vulkan Neural Rendering";
extern "C" __declspec(dllexport) const char* DESCRIPTION = "AMD Neural Rendering settings for the OptiScaler FSR-FG bridge";

BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        if (!reshade::register_addon(module)) return FALSE;
        reshade::register_overlay("DLSS5 (NR) - AMD Vulkan",draw);
    } else if (reason == DLL_PROCESS_DETACH) {
        reshade::unregister_overlay("DLSS5 (NR) - AMD Vulkan",draw);
        reshade::unregister_addon(module);
    }
    return TRUE;
}
