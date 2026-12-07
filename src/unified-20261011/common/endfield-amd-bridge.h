// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>
#include <vulkan/vulkan.h>

#define ENDFIELD_AMD_BRIDGE_ABI 14u
#define ENDFIELD_AMD_BRIDGE_MODULE L"endfield-amd-bridge.asi"
#define ENDFIELD_AMD_BRIDGE_EXPORT "EndfieldAmdBridgeGetApi"
#define ENDFIELD_AMD_MAX_PASSES 4u
#define ENDFIELD_AMD_SCREENSHOT_DIR_CAPACITY 1024u

#ifdef __cplusplus
extern "C" {
#endif

typedef struct EndfieldAmdHost {
    VkInstance instance;
    VkPhysicalDevice physicalDevice;
    VkDevice device;
    VkQueue queue;
    uint32_t queueFamily;
    // Capabilities enabled on the logical device, not merely supported by the adapter.
    VkBool32 shaderFloat16;
    VkBool32 storageBuffer16BitAccess;
    VkBool32 storageBuffer8BitAccess;
    VkBool32 shaderFloat8;
    VkBool32 cooperativeMatrix;
    VkBool32 subgroupSizeControl;
    VkBool32 workgroupMemoryExplicitLayout;
    VkBool32 bufferDeviceAddress;
} EndfieldAmdHost;

typedef enum EndfieldAmdStage {
    ENDFIELD_AMD_PRESENT = 0,
    ENDFIELD_AMD_RENDER = 1,
    ENDFIELD_AMD_UPSCALED = 2,
} EndfieldAmdStage;

typedef struct EndfieldAmdFrame {
    uint64_t frameId;
    uint64_t swapchainGeneration;
    uint32_t imageIndex;
    VkCommandBuffer commandBuffer;
    VkImage realColor;
    VkImageLayout realLayout;
    VkImage hudlessColor;
    VkImageLayout hudlessLayout;
    VkFormat format;
    VkExtent2D extent;
    VkRect2D region;
    VkBool32 reset;
    VkImage motion;
    VkImageLayout motionLayout;
    VkFormat motionFormat;
    VkOffset2D motionOffset;
    VkExtent2D motionExtent;
    VkExtent2D motionTextureExtent;
    VkImageUsageFlags motionUsage;
    // Convert the stored backward vectors to normalized screen units.
    float motionScaleX;
    float motionScaleY;
    VkImage depth;
    VkImageLayout depthLayout;
    VkFormat depthFormat;
    VkOffset2D depthOffset;
    VkExtent2D depthExtent;
    VkImageUsageFlags depthUsage;
    VkBool32 depthInverted;
    EndfieldAmdStage stage;
    VkImage exposure;
    VkFormat exposureFormat;
    VkImageLayout exposureLayout;
    float preExposure;
    float exposureScale;
    VkBool32 autoExposure;
} EndfieldAmdFrame;

typedef struct EndfieldAmdOutput {
    VkImage hudlessColor;
    VkImageLayout layout;
    VkImage renderColor;
    int32_t exposureFeed; // -1 no normalization, 0 content meter, 1 game texture, 2 fixed
    VkBool32 historyReset;
    char reason[256];
} EndfieldAmdOutput;

typedef struct EndfieldAmdSettings {
    uint32_t enabled;
    uint32_t compareOriginal;
    uint32_t modelPercent;
    float intensity;
    float localTone;
    float localStructure;
    uint32_t characterMask;
    uint32_t style;
    float skinStructure;
    uint32_t independentSkin;
    uint32_t detailStability;
    uint32_t renderPasses;
    uint32_t upscaledPasses;
    uint32_t presentPasses;
    uint32_t adjustLook;
    float lookStrength;
    float lookBrighten;
    float lookDarken;
    float lookMaxBrighten;
    float lookMaxDarken;
    float lookColour;
    float lookHue;
    float lookMaxColour;
    float lookShadows;
    float lookMidtones;
    float lookHighlights;
    float lookTone;
    float lookDetail;
    float lookDetailRadius;
    float lookHalo;
    float lookHaloBright;
    uint32_t feedMode;
    uint32_t normGovernor;
    uint32_t normCutAware;
    uint32_t preprocess;
    uint32_t prepExposure;
    uint32_t prepCurve;
    uint32_t prepInverse;
    float normSlewStops;
    float normAttackStops;
    float normReleaseStops;
    float prepBias;
    float prepContrast;
    float prepSaturation;
    uint32_t toggleKey;
    uint32_t screenshotKey;
    char screenshotDirectory[ENDFIELD_AMD_SCREENSHOT_DIR_CAPACITY]; // UTF-8, relative to the game directory.
    uint32_t depthMode; // 0 game flag, 1 normal, 2 inverted.
    uint32_t lookUpsample; // RenoDX NRLookUpsample, 0..3.
} EndfieldAmdSettings;

typedef struct EndfieldAmdBridgeApi {
    uint32_t version;
    uint32_t size;
    // All context operations run on the serialized host render path.
    void* (VKAPI_PTR *create)(const EndfieldAmdHost*);
    // Zero preserves the caller's color. The plugin may have recorded private scratch work.
    // A successful record restores both borrowed images to their incoming layouts.
    // Until the host drains GPU work, the provider may not free its returned image.
    // Render returns a sampled replacement without writing to realColor.
    // Upscaled writes back to realColor in its incoming layout.
    // The reason belongs to this invocation and is available on a declined record.
    // A context owns one stage and may be reused only after the prior command buffer completes.
    uint32_t (VKAPI_PTR *record)(void*, const EndfieldAmdFrame*, EndfieldAmdOutput*);
    void (VKAPI_PTR *reset)(void*);
    void (VKAPI_PTR *destroy)(void*);
    // Settings and the status copy are safe to call from the overlay thread.
    void (VKAPI_PTR *getSettings)(EndfieldAmdSettings*);
    void (VKAPI_PTR *setSettings)(const EndfieldAmdSettings*);
    void (VKAPI_PTR *getStatus)(char*, uint32_t);
    void (VKAPI_PTR *pollHotkeys)(VkBool32 menuVisible);
    VkBool32 (VKAPI_PTR *takeScreenshotRequest)(void);
    // The pixel data is copied before returning. Encoding uses a background worker.
    VkBool32 (VKAPI_PTR *queueScreenshot)(const void* pixels, VkExtent2D extent, VkFormat format);
    void (VKAPI_PTR *setReShadeMenuVisible)(VkBool32);
} EndfieldAmdBridgeApi;

typedef const EndfieldAmdBridgeApi* (VKAPI_PTR *PFN_EndfieldAmdBridgeGetApi)(uint32_t, uint32_t);

#ifdef __cplusplus
}
#endif
