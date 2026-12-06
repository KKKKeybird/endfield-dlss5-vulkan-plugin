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
    ImGui::TextUnformatted(status);
    bool enabled = settings.enabled != 0;
    bool compare = settings.compareOriginal != 0;
    bool character = settings.characterMask != 0;
    bool changed = ImGui::Checkbox("Neural Rendering",&enabled);
    changed |= ImGui::Checkbox("Compare with original",&compare);
    int model = settings.modelPercent == 100 ? 1 : 0;
    changed |= ImGui::Combo("NR resolution",&model,"Performance (50%)\0Full (100%)\0");
    ImGui::TextUnformatted("Cinematic");
    changed |= ImGui::SliderFloat("Intensity",&settings.intensity,0.f,2.f,"%.2f");
    changed |= ImGui::SliderFloat("Local tone",&settings.localTone,0.f,2.f,"%.2f");
    changed |= ImGui::SliderFloat("Local structure",&settings.localStructure,0.f,2.f,"%.2f");
    changed |= ImGui::Checkbox("Character protection",&character);
    if (!changed) return;
    settings.enabled = enabled;
    settings.compareOriginal = compare;
    settings.characterMask = character;
    settings.modelPercent = model == 1 ? 100 : 50;
    api->setSettings(&settings);
}
}

extern "C" __declspec(dllexport) const char* NAME = "Endfield Vulkan Neural Rendering";
extern "C" __declspec(dllexport) const char* DESCRIPTION = "AMD Neural Rendering settings for the OptiScaler FSR-FG bridge";

BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        if (!reshade::register_addon(module)) return FALSE;
        reshade::register_overlay("Endfield Neural Rendering",draw);
    } else if (reason == DLL_PROCESS_DETACH) {
        reshade::unregister_overlay("Endfield Neural Rendering",draw);
        reshade::unregister_addon(module);
    }
    return TRUE;
}
