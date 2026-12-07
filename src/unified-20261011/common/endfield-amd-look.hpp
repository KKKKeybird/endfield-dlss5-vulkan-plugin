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

struct ExposureChoice {
    uint32_t EndfieldAmdSettings::*field;
    const wchar_t* key;
    const char* label;
    uint32_t initial;
    uint32_t maximum;
    const char* items;
};

struct PipelineChoice {
    uint32_t EndfieldAmdSettings::*field;
    const wchar_t* key;
    const char* label;
    uint32_t initial;
    uint32_t maximum;
    const char* items;
};

inline constexpr PipelineChoice pipelineChoices[] = {
    {&EndfieldAmdSettings::depthMode, L"NRDepthMode", "Depth convention",
     0, 2, "Game flag\0Normal\0Inverted\0"},
    {&EndfieldAmdSettings::lookUpsample, L"NRLookUpsample", "NR reconstruction",
     0, 3, "Auto\0Edge-aware\0Classic\0Edge-aware area\0"},
};

template<class T>
bool pipelineChoicesEqual(const T& lhs, const T& rhs) {
    for (const auto& control : pipelineChoices)
        if (lhs.*control.field != rhs.*control.field) return false;
    return true;
}

inline constexpr ExposureChoice exposureChoices[] = {
    {&EndfieldAmdSettings::feedMode, L"NRFeedMode", "Brightness source", 0, 2, "Auto\0Frame meter (v1)\0Game exposure (v2)\0"},
    {&EndfieldAmdSettings::normGovernor, L"NRNormGovernor", "Exposure stabilization", 2, 2, "Off\0Slew\0Stable\0"},
    {&EndfieldAmdSettings::normCutAware, L"NRNormCutAware", "Re-prime exposure on cuts", 1, 1, nullptr},
    {&EndfieldAmdSettings::preprocess, L"NRPreprocess", "Enable preprocessing", 0, 1, nullptr},
    {&EndfieldAmdSettings::prepExposure, L"NRPrepExposure", "Preprocess exposure", 0, 2, "Off\0Auto\0Fixed\0"},
    {&EndfieldAmdSettings::prepCurve, L"NRPrepCurve", "Preprocess curve", 3, 6, "None\0Neutral\0Reinhard\0Filmic\0GT\0ACES\0AgX\0"},
    {&EndfieldAmdSettings::prepInverse, L"NRPrepInverse", "Inverse preprocessing", 1, 1, nullptr},
};

inline constexpr LookControl exposureControls[] = {
    {&EndfieldAmdSettings::normSlewStops, L"NRNormSlewStops", "Slew limit (stops)", 0.02f, 0.0f, 0.5f},
    {&EndfieldAmdSettings::normAttackStops, L"NRNormAttackStops", "Brightening (stops/s)", 4.0f, 0.0f, 16.0f},
    {&EndfieldAmdSettings::normReleaseStops, L"NRNormReleaseStops", "Darkening (stops/s)", 0.5f, 0.0f, 16.0f},
    {&EndfieldAmdSettings::prepBias, L"NRPrepBias", "Exposure bias (EV)", 0.0f, -8.0f, 8.0f},
    {&EndfieldAmdSettings::prepContrast, L"NRPrepContrast", "Preprocess contrast", 1.0f, 0.5f, 2.0f},
    {&EndfieldAmdSettings::prepSaturation, L"NRPrepSaturation", "Preprocess saturation", 1.0f, 0.05f, 2.0f},
};

template<class T>
bool exposureControlsEqual(const T& lhs, const T& rhs) {
    for (const auto& control : exposureChoices)
        if (lhs.*control.field != rhs.*control.field) return false;
    for (const auto& control : exposureControls)
        if (lhs.*control.field != rhs.*control.field) return false;
    return true;
}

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
