// SPDX-License-Identifier: MIT
#pragma once
#include "endfield-amd-bridge.h"

namespace endfield {
struct LookControl {
    float EndfieldAmdSettings::*field;
    const wchar_t* key;
    const char* label;
    float initial;
    float minimum;
    float maximum;
};

inline constexpr LookControl lookControls[] = {
    {&EndfieldAmdSettings::lookStrength, L"NRLookStrength", "Strength", 1.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookBrighten, L"NRLookBrighten", "Brighten", 1.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookDarken, L"NRLookDarken", "Darken", 1.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookMaxBrighten, L"NRLookMaxBrighten", "Max brighten (stops)", 0.f, 0.f, 4.f},
    {&EndfieldAmdSettings::lookMaxDarken, L"NRLookMaxDarken", "Max darken (stops)", 0.f, 0.f, 4.f},
    {&EndfieldAmdSettings::lookColour, L"NRLookColour", "Colour", 1.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookHue, L"NRLookHue", "Hue", 1.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookMaxColour, L"NRLookMaxColour", "Max colour (stops)", 0.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookShadows, L"NRLookShadows", "Shadows", 1.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookMidtones, L"NRLookMidtones", "Midtones", 1.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookHighlights, L"NRLookHighlights", "Highlights", 1.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookTone, L"NRLookTone", "Tone", 1.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookDetail, L"NRLookDetail", "Detail", 1.f, 0.f, 2.f},
    {&EndfieldAmdSettings::lookDetailRadius, L"NRLookDetailRadius", "Detail radius (%)", 1.f, 0.25f, 4.f},
    {&EndfieldAmdSettings::lookHalo, L"NRLookHalo", "Dark halo suppression", 0.f, 0.f, 1.f},
    {&EndfieldAmdSettings::lookHaloBright, L"NRLookHaloBrightSide", "Bright halo suppression", 0.f, 0.f, 1.f},
};
}
