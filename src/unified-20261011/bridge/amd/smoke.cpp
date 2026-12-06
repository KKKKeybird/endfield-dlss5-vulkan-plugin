// SPDX-License-Identifier: MIT
#include "../../common/endfield-amd-bridge.h"
#include "nrvk.hpp"
#include <windows.h>
#include <cstdio>
#include <vector>

int main() {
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
        if (settings.enabled) throw std::runtime_error("NR must default to off");
        settings.enabled = 1;
        api->setSettings(&settings);
        for (uint32_t size : {128u, 192u}) {
            const auto fmt = VK_FORMAT_R8G8B8A8_UNORM;
            auto real = vk.image(size,size,fmt,false);
            auto hudless = vk.image(size,size,fmt,false);
            std::vector<uint8_t> clean(size*size*4);
            for (uint32_t i=0; i<size*size; ++i) {
                clean[i*4] = static_cast<uint8_t>(32+i%size);
                clean[i*4+1] = static_cast<uint8_t>(24+i/size);
                clean[i*4+2] = 113; clean[i*4+3] = 255;
            }
            auto original = clean;
            for (uint32_t x=0; x<8; ++x) original[(size+1+x)*4] = 255;
            vk.upload(hudless,clean.data(),clean.size());
            vk.upload(real,original.data(),original.size());
            for (uint64_t frameId=1; frameId<4; ++frameId) {
                vk.upload(real,original.data(),original.size());
                EndfieldAmdOutput output{};
                uint32_t recorded = 0;
                vk.one_shot([&](VkCommandBuffer cmd) {
                    EndfieldAmdFrame frame{};
                    frame.frameId = frameId; frame.swapchainGeneration = size;
                    frame.commandBuffer = cmd; frame.realColor = real.handle; frame.realLayout = real.layout;
                    frame.hudlessColor = hudless.handle; frame.hudlessLayout = hudless.layout;
                    frame.format = fmt; frame.extent = {size,size}; frame.region = {{0,0},{size,size}};
                    recorded = api->record(bridge,&frame,&output);
                });
                char status[1024]{};
                api->getStatus(status,sizeof(status));
                std::printf("%u frame %llu recorded=%u: %s\n",size,(unsigned long long)frameId,recorded,status);
                if (!recorded || !output.hudlessColor) throw std::runtime_error(status);
                std::vector<uint8_t> result(original.size());
                vk.download(real,result.data(),result.size());
                if (result == original || result[(size+1)*4] != 255)
                    throw std::runtime_error("NR output or HUD mask mismatch");
            }
            api->destroy(bridge);
            vk.destroy(hudless);
            vk.destroy(real);
            if (size == 128) bridge = api->create(&host);
        }
        vk.destroy();
        FreeLibrary(dll);
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr,"AMD Vulkan smoke: %s\n",e.what());
        return 3;
    }
}
