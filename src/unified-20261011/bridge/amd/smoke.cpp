// SPDX-License-Identifier: MIT
#include <string_view>
#include "../../common/endfield-amd-bridge.h"
#include "nrvk.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <vector>

int main(int argc,char** argv) {
    auto dll = LoadLibraryW(ENDFIELD_AMD_BRIDGE_MODULE);
    if (!dll) { std::fprintf(stderr,"LoadLibrary: %lu\n",GetLastError()); return 1; }
    auto get = reinterpret_cast<PFN_EndfieldAmdBridgeGetApi>(GetProcAddress(dll,ENDFIELD_AMD_BRIDGE_EXPORT));
    if (!get || get(0,sizeof(EndfieldAmdBridgeApi))) return 2;
    const auto* api = get(ENDFIELD_AMD_BRIDGE_ABI,sizeof(EndfieldAmdBridgeApi));
    if (!api) return 2;
    nrvk::Context vk;
    try {
        vk.create();
        EndfieldAmdHost host{};
        host.instance = vk.instance; host.physicalDevice = vk.physical; host.device = vk.device;
        host.queue = vk.queue; host.queueFamily = vk.family;
        host.shaderFloat16 = host.storageBuffer16BitAccess = host.storageBuffer8BitAccess = VK_TRUE;
        host.shaderFloat8 = host.cooperativeMatrix = host.subgroupSizeControl = host.workgroupMemoryExplicitLayout = VK_TRUE;
        host.bufferDeviceAddress = vk.buffer_device_address;
        auto* bridge = api->create(&host);
        if (!bridge) throw std::runtime_error("create returned null");
        EndfieldAmdSettings settings{};
        api->getSettings(&settings);
        if (!std::filesystem::exists("endfield-amd-nr.ini") && settings.enabled)
            throw std::runtime_error("NR must default to off");
        settings.enabled = 1;
        settings.compareOriginal = 0;
        api->setSettings(&settings);
        const uint32_t displayWidth = argc >= 3 ? static_cast<uint32_t>(std::stoul(argv[1])) : 128;
        const uint32_t displayHeight = argc >= 3 ? static_cast<uint32_t>(std::stoul(argv[2])) : 128;
        const std::string_view stageName = argc >= 4 ? argv[3] : "present";
        const auto stage = stageName == "render" ? ENDFIELD_AMD_RENDER
            : stageName == "upscaled" ? ENDFIELD_AMD_UPSCALED : ENDFIELD_AMD_PRESENT;
        const bool present = stage == ENDFIELD_AMD_PRESENT;
        const auto passes = argc >= 5 ? std::stoul(argv[4]) : 1ul;
        const auto modeName = argc >= 6 ? std::string_view(argv[5]) : std::string_view{};
        const bool testPreprocess = modeName == "preprocess";
        const bool testExposure = modeName == "exposure" || testPreprocess;
        if (testExposure && present)
            throw std::runtime_error("Exposure is an early-stage smoke test");
        if (passes == 0 || passes > ENDFIELD_AMD_MAX_PASSES)
            throw std::runtime_error("Invalid NR pass count");
        settings.renderPasses = stage == ENDFIELD_AMD_RENDER ? passes : 0;
        settings.upscaledPasses = stage == ENDFIELD_AMD_UPSCALED ? passes : 0;
        settings.presentPasses = present ? passes : 0;
        settings.feedMode = 0;
        settings.preprocess = 0;
        const std::array<VkExtent2D,2> extents{{{displayWidth,displayHeight},{192,192}}};
        for (const auto& extent : extents) {
            const uint32_t width = extent.width;
            const uint32_t height = extent.height;
            if (!bridge || width < 32 || height < 32 || width > 4096 || height > 4096)
                throw std::runtime_error("Invalid bridge or test extent");
            const auto fmt = testExposure ? VK_FORMAT_R32G32B32A32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
            const size_t pixelBytes = testExposure ? 4 * sizeof(float) : 4;
            nrvk::Context::Image exposure{};
            if (testExposure)
                exposure = vk.image(1,1,VK_FORMAT_R32_SFLOAT,true);
            auto real = vk.image(width,height,fmt,false);
            auto hudless = vk.image(width,height,fmt,false);
            auto motion = vk.image(width,height,VK_FORMAT_R32G32_SFLOAT,true);
            const std::vector<float> zeroMotion(size_t(width)*height*2);
            vk.upload(motion,zeroMotion.data(),zeroMotion.size()*sizeof(float));
            auto depth = vk.image(width,height,VK_FORMAT_R32_SFLOAT,true);
            const std::vector<float> constantDepth(size_t(width)*height,0.5f);
            vk.upload(depth,constantDepth.data(),constantDepth.size()*sizeof(float));
            std::vector<uint8_t> clean(size_t(width)*height*4);
            for (uint32_t i=0; i<width*height; ++i) {
                clean[i*4] = static_cast<uint8_t>(32+i%width*128/width);
                clean[i*4+1] = static_cast<uint8_t>(24+i/width*160/height);
                clean[i*4+2] = 113; clean[i*4+3] = 255;
            }
            auto original = clean;
            for (uint32_t x=0; x<8; ++x) original[(2*width+2+x)*4] = 255;
            const auto encode = [&](const std::vector<uint8_t>& image) {
                if (!testExposure)
                    return image;
                std::vector<uint8_t> linear(image.size() * sizeof(float));
                for (size_t i = 0; i < image.size(); ++i) {
                    const float value = image[i] / 255.0f;
                    std::memcpy(linear.data() + i * sizeof(float), &value, sizeof(value));
                }
                return linear;
            };
            const auto cleanBytes = encode(clean);
            vk.upload(hudless,cleanBytes.data(),cleanBytes.size());
            for (uint64_t frameId=1; frameId<=8; ++frameId) {
                settings.compareOriginal = frameId == 5;
                settings.preprocess = testPreprocess && frameId >= 7;
                if (testPreprocess) {
                    settings.prepExposure = 2;
                    settings.prepBias = 0.5f;
                }
                const bool differentScene = frameId == 4;
                const bool missingGuides = frameId == 6;
                settings.intensity = frameId == 8 ? 0.75f : 1.0f;
                settings.style = frameId == 8 ? 1u : 2u;
                settings.skinStructure = frameId == 8 ? 0.25f : 0.f;
                settings.independentSkin = frameId != 8;
                settings.detailStability = frameId == 8 ? 1u : 0u;
                settings.adjustLook = frameId == 8;
                settings.lookStrength = frameId == 8 ? 0.5f : 1.f;
                api->setSettings(&settings);
                auto input = original;
                if (differentScene)
                    for (size_t pixel=0; pixel<input.size(); pixel+=4) input[pixel+2] = 255;
                input = encode(input);
                vk.upload(real,input.data(),input.size());
                if (testExposure) {
                    const float exposureValue = frameId % 2 ? 1.1f : 1.2f;
                    vk.upload(exposure,&exposureValue,sizeof(exposureValue));
                }
                EndfieldAmdOutput output{};
                uint32_t recorded = 0;
                vk.one_shot([&](VkCommandBuffer cmd) {
                    EndfieldAmdFrame frame{};
                    frame.stage = stage;
                    frame.frameId = frameId; frame.swapchainGeneration = width;
                    frame.commandBuffer = cmd; frame.realColor = real.handle; frame.realLayout = real.layout;
                    frame.hudlessColor = hudless.handle; frame.hudlessLayout = hudless.layout;
                    frame.format = fmt; frame.extent = extent;
                    if (testExposure) {
                        frame.exposure = exposure.handle;
                        frame.exposureFormat = exposure.format;
                        frame.exposureLayout = exposure.layout;
                        frame.preExposure = 1.1f;
                        frame.exposureScale = 1.0f;
                    }
                    frame.region = {{1,1},{width-2,height-4}};
                    frame.motion = motion.handle; frame.motionLayout = motion.layout;
                    frame.motionFormat = motion.format;
                    frame.motionOffset = {2,3};
                    frame.motionExtent = {width-4,height-6};
                    frame.motionTextureExtent = extent;
                    frame.motionUsage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
                    frame.motionScaleX = frame.motionScaleY = 1.0f;
                    frame.depth = depth.handle;
                    frame.depthLayout = depth.layout;
                    frame.depthFormat = depth.format;
                    frame.depthOffset = {2,3};
                    frame.depthExtent = frame.motionExtent;
                    frame.depthUsage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
                    if (missingGuides) {
                        frame.motion = VK_NULL_HANDLE;
                        frame.depth = VK_NULL_HANDLE;
                    }
                    recorded = api->record(bridge,&frame,&output);
                });
                char status[1024]{};
                api->getStatus(status,sizeof(status));
                std::printf("%ux%u frame %llu recorded=%u: %s\n",width,height,
                            (unsigned long long)frameId,recorded,status);
                const bool render = stage == ENDFIELD_AMD_RENDER;
                if (settings.compareOriginal ? recorded != 0 :
                    (!recorded || (present && !output.hudlessColor) || (render && !output.renderColor)))
                    throw std::runtime_error(status);
                const std::string_view mode(status);
                if (present && missingGuides && mode.find("no compatible motion guide") == std::string_view::npos)
                    throw std::runtime_error("MochiNR did not report the guide fallback");
                if (present && frameId == 7 && mode.find("motion history") == std::string_view::npos)
                    throw std::runtime_error("MochiNR did not recover temporal guidance");
                if (testExposure && recorded && output.exposureFeed != (settings.preprocess ? -1 : 1))
                    throw std::runtime_error("The brightness source did not switch as expected");
                if (testPreprocess && frameId == 7 && !output.historyReset)
                    throw std::runtime_error("Enabling preprocessing did not reset history");
                std::vector<uint8_t> result(input.size());
                vk.download(real,result.data(),result.size());
                if (render && recorded) {
                    if (result != input)
                        throw std::runtime_error("Render changed the original FSR input");
                    auto enhanced = real;
                    enhanced.handle = output.renderColor;
                    enhanced.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    vk.download(enhanced,result.data(),result.size());
                }
                const bool expectedEdit = (!present || !differentScene) && !settings.compareOriginal;
                if ((result != input) != expectedEdit || (present && result[(2*width+2)*4] != 255))
                    throw std::runtime_error("NR output or HUD mask mismatch");
                for (uint32_t y=0; y<height; ++y) {
                    for (uint32_t x=0; x<width; ++x) {
                        if (x != 0 && x != width-1 && y != 0 && y < height-3)
                            continue;
                        const size_t pixel = (size_t(y)*width+x)*pixelBytes;
                        if (!std::equal(result.data()+pixel,result.data()+pixel+pixelBytes,input.data()+pixel))
                            throw std::runtime_error("NR edited outside the scene rectangle");
                    }
                }
            }
            api->destroy(bridge);
            if (testExposure)
                vk.destroy(exposure);
            vk.destroy(motion);
            vk.destroy(depth);
            vk.destroy(hudless);
            vk.destroy(real);
            bridge = &extent != &extents.back() ? api->create(&host) : nullptr;
        }
        vk.destroy();
        FreeLibrary(dll);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr,"AMD Vulkan smoke: %s\n",e.what());
        return 3;
    }
}
