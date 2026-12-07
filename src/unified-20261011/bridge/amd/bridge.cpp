// SPDX-License-Identifier: MIT
#include "../../common/endfield-amd-bridge.h"
#include "../../common/endfield-amd-look.hpp"
#include "nr_renodx.hpp"
#include "screenshot.hpp"

#include <windows.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <locale>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace {
constexpr uint32_t kCinematic = 2;
constexpr VkImageUsageFlags kTransfer = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
constexpr VkImageSubresourceRange kRange{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
std::mutex settingsMutex;
constexpr EndfieldAmdSettings defaults = [] {
    EndfieldAmdSettings values{0,0,50,2.f,1.5f,2.f,1,kCinematic,0.f,1,0,0,0,1};
    for (const auto& control : endfield::lookControls)
        values.*control.field = control.initial;
    for (const auto& control : endfield::exposureChoices)
        values.*control.field = control.initial;
    for (const auto& control : endfield::exposureControls)
        values.*control.field = control.initial;
    for (const auto& control : endfield::pipelineChoices)
        values.*control.field = control.initial;
    values.toggleKey = VK_F6;
    values.screenshotKey = VK_F5;
    return values;
}();
EndfieldAmdSettings settings = defaults;
constexpr wchar_t kConfigSection[] = L"RenoDX.DLSS5";
bool settingsLoaded = false;
bool settingsSaveFailed = false;
std::string status = "Waiting for OptiScaler Vulkan FSR-FG";
HMODULE module;

void setStatus(const char* text) noexcept {
    try {
        std::lock_guard lock(settingsMutex);
        if (status != text) {
            status = text;
            OutputDebugStringA(("[Endfield AMD] " + status + "\n").c_str());
        }
    } catch (...) {}
}

void check(VkResult result) {
    if (result != VK_SUCCESS)
        throw std::runtime_error("Vulkan result " + std::to_string(result));
}

std::filesystem::path moduleDirectory(HMODULE handle) {
    wchar_t filename[32768];
    const auto size = GetModuleFileNameW(handle,filename,static_cast<DWORD>(std::size(filename)));
    if (!size || size == std::size(filename)) throw std::runtime_error("Cannot locate AMD Bridge");
    return std::filesystem::path(std::wstring_view(filename,size)).parent_path();
}

std::filesystem::path settingsPath() {
    return moduleDirectory(module) / "endfield-amd-nr.ini";
}

float readSetting(const std::filesystem::path& path, const wchar_t* key, float fallback) {
    wchar_t value[64]{};
    const auto size = GetPrivateProfileStringW(kConfigSection, key, L"", value,
                                               static_cast<DWORD>(std::size(value)), path.c_str());
    if (!size || size >= std::size(value) - 1) return fallback;
    char ascii[64];
    for (DWORD i = 0; i < size; ++i) {
        if (value[i] > 127) return fallback;
        ascii[i] = static_cast<char>(value[i]);
    }
    float number{};
    const auto result = std::from_chars(ascii, ascii + size, number);
    return result.ec == std::errc{} && result.ptr == ascii + size && std::isfinite(number)
        ? number : fallback;
}

uint32_t resolutionPreset(float percent) {
    constexpr std::array<uint32_t, 4> tiers{50, 58, 67, 100};
    return *std::min_element(tiers.begin(), tiers.end(), [percent](uint32_t a, uint32_t b) {
        return std::abs(percent - a) < std::abs(percent - b);
    });
}

float limitLook(float value, float fallback) {
    return std::isfinite(value) ? std::clamp(value, 0.f, 2.f) : fallback;
}

uint32_t readChoice(const std::filesystem::path& path, const wchar_t* key, uint32_t fallback,
                    uint32_t maxValue = 2) {
    const float value = readSetting(path, key, static_cast<float>(fallback));
    return value >= 0 && value <= maxValue && std::trunc(value) == value
        ? static_cast<uint32_t>(value) : fallback;
}

uint32_t validHotkey(uint32_t key, uint32_t fallback) {
    return key == 0 || (key >= 8 && key <= 254) ? key : fallback;
}

void setScreenshotDirectory(EndfieldAmdSettings& value, std::string_view directory) {
    if (directory.empty() || directory.size() >= sizeof(value.screenshotDirectory) ||
        directory.find_first_of("\r\n") != std::string_view::npos ||
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, directory.data(),
                            static_cast<int>(directory.size()), nullptr, 0) == 0)
        return;
    std::memcpy(value.screenshotDirectory, directory.data(), directory.size());
    value.screenshotDirectory[directory.size()] = 0;
}

void readScreenshotDirectory(const std::filesystem::path& path, EndfieldAmdSettings& value) {
    // INI numeric fields are ASCII. Read the directory as UTF-8 without the ANSI code page conversion.
    std::ifstream file(path, std::ios::binary);
    bool inSection = false;
    for (std::string line; std::getline(file, line);) {
        if (line.ends_with('\r'))
            line.pop_back();
        std::string_view field = line;
        if (field.starts_with("\xef\xbb\xbf"))
            field.remove_prefix(3);
        if (field.starts_with('['))
            inSection = field == "[RenoDX.DLSS5]";
        if (inSection && field.starts_with("NRScreenshotDir=")) {
            setScreenshotDirectory(value, field.substr(sizeof("NRScreenshotDir=")-1));
            return;
        }
    }
}

bool sameLook(const EndfieldAmdSettings& lhs, const EndfieldAmdSettings& rhs) {
    return lhs.intensity == rhs.intensity && lhs.localTone == rhs.localTone &&
        lhs.localStructure == rhs.localStructure && lhs.characterMask == rhs.characterMask &&
        lhs.style == rhs.style && lhs.skinStructure == rhs.skinStructure &&
        lhs.independentSkin == rhs.independentSkin && lhs.detailStability == rhs.detailStability &&
        endfield::pipelineChoicesEqual(lhs, rhs);
}

void loadSettings() {
    if (settingsLoaded) return;
    settingsLoaded = true;
    try {
        const auto path = settingsPath();
        settings.enabled = readSetting(path, L"NeuralUplift", defaults.enabled) == 1.f;
        settings.modelPercent = resolutionPreset(100.f * readSetting(path, L"NRResolutionScale", 0.5f));
        settings.intensity = limitLook(readSetting(path, L"NRIntensity", defaults.intensity), defaults.intensity);
        settings.localTone = limitLook(readSetting(path, L"NRLocalTone", defaults.localTone), defaults.localTone);
        settings.localStructure = limitLook(readSetting(path, L"NRLocalStructure", defaults.localStructure),
                                            defaults.localStructure);
        settings.characterMask = readSetting(path, L"NRAutoMask", defaults.characterMask) != 0.f;
        settings.style = readChoice(path, L"NRStyle", defaults.style);
        settings.skinStructure = std::clamp(readSetting(path, L"NRSkinStructure", defaults.skinStructure), -1.f, 1.f);
        settings.independentSkin = readSetting(path, L"NRSkinIndependent", defaults.independentSkin) != 0.f;
        settings.detailStability = readChoice(path, L"NRDetailStability", defaults.detailStability);
        settings.renderPasses = readChoice(path, L"NRRenderPasses", defaults.renderPasses, ENDFIELD_AMD_MAX_PASSES);
        settings.upscaledPasses = readChoice(path, L"NRUpscaledPasses", defaults.upscaledPasses, ENDFIELD_AMD_MAX_PASSES);
        settings.presentPasses = readChoice(path, L"NRPresentPasses", defaults.presentPasses, ENDFIELD_AMD_MAX_PASSES);
        settings.adjustLook = readChoice(path, L"NRLookMode", defaults.adjustLook, 1);
        settings.toggleKey = validHotkey(readChoice(path, L"NRToggleKey", defaults.toggleKey, 254), defaults.toggleKey);
        settings.screenshotKey = validHotkey(readChoice(path, L"NRScreenshotKey", defaults.screenshotKey, 254),
                                             defaults.screenshotKey);
        if (settings.screenshotKey == settings.toggleKey)
            settings.screenshotKey = 0;
        readScreenshotDirectory(path, settings);
        for (const auto& control : endfield::pipelineChoices)
            settings.*control.field = readChoice(path, control.key, control.initial, control.maximum);
        for (const auto& control : endfield::lookControls)
            settings.*control.field = std::clamp(readSetting(path, control.key, control.initial),
                                                control.minimum, control.maximum);
        for (const auto& control : endfield::exposureChoices)
            settings.*control.field = readChoice(path, control.key, control.initial, control.maximum);
        for (const auto& control : endfield::exposureControls)
            settings.*control.field = std::clamp(readSetting(path, control.key, control.initial),
                                                control.minimum, control.maximum);
    } catch (...) {
        settings = defaults;
    }
}

bool saveSettings() noexcept {
    try {
        const auto path = settingsPath();
        auto temp = path;
        temp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        file.imbue(std::locale::classic());
        file.precision(std::numeric_limits<float>::max_digits10);
        file << "[RenoDX.DLSS5]\r\n"
             << "NeuralUplift=" << settings.enabled << "\r\n"
             << "NRResolutionScale=" << settings.modelPercent / 100.0 << "\r\n"
             << "NRIntensity=" << settings.intensity << "\r\n"
             << "NRLocalTone=" << settings.localTone << "\r\n"
             << "NRLocalStructure=" << settings.localStructure << "\r\n"
             << "NRAutoMask=" << settings.characterMask << "\r\n"
             << "NRStyle=" << settings.style << "\r\n"
             << "NRSkinStructure=" << settings.skinStructure << "\r\n"
             << "NRSkinIndependent=" << settings.independentSkin << "\r\n"
             << "NRDetailStability=" << settings.detailStability << "\r\n"
             << "NRRenderPasses=" << settings.renderPasses << "\r\n"
             << "NRUpscaledPasses=" << settings.upscaledPasses << "\r\n"
             << "NRPresentPasses=" << settings.presentPasses << "\r\n"
             << "NRLookMode=" << settings.adjustLook << "\r\n"
             << "NRToggleKey=" << settings.toggleKey << "\r\n"
             << "NRScreenshotKey=" << settings.screenshotKey << "\r\n"
             << "NRScreenshotDir=" << settings.screenshotDirectory << "\r\n";
        const auto writeControls = [&](const auto& controls) {
            for (const auto& control : controls) {
                const std::wstring_view key(control.key);
                file << std::string(key.begin(), key.end()) << '=' << settings.*control.field << "\r\n";
            }
        };
        writeControls(endfield::lookControls);
        writeControls(endfield::pipelineChoices);
        writeControls(endfield::exposureChoices);
        writeControls(endfield::exposureControls);
        file.close();
        const bool saved = file && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
        if (!saved) DeleteFileW(temp.c_str());
        return saved;
    } catch (...) {
        return false;
    }
}

std::string utf8(const std::filesystem::path& path) {
    const auto bytes = path.u8string();
    return std::string(bytes.begin(),bytes.end());
}

struct Image {
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
};

struct Bridge {
    explicit Bridge(const EndfieldAmdHost& host) : host(host) {}
    ~Bridge() { release(); }
    EndfieldAmdHost host;
    std::array<Image,8> images{};
    VkBuffer counter{};
    VkDeviceMemory counterMemory{};
    VkDescriptorPool pool{};
    VkDescriptorSetLayout descriptors{};
    VkDescriptorSet set{};
    VkPipelineLayout layout{};
    VkPipeline pipeline{};
    std::vector<std::unique_ptr<nr::Runtime>> runtimes;
    std::unique_ptr<nr::renodx::Stage> stage;
    VkExtent2D extent{};
    VkExtent2D sceneExtent{};
    VkFormat format{};
    EndfieldAmdStage point = ENDFIELD_AMD_PRESENT;
    uint32_t scale{};
    uint64_t generation{};
    uint64_t lastFrame{};
    VkRect2D lastRegion{};
    EndfieldAmdSettings lastLook{};
    bool resetHistory = true;
    bool usedTemporal = false;
    bool temporalAvailable = false;
    std::array<char,256> failure{};

    void release() {
        stage.reset();
        runtimes.clear();
        const auto device = host.device;
        if (pipeline) vkDestroyPipeline(device,pipeline,nullptr);
        if (layout) vkDestroyPipelineLayout(device,layout,nullptr);
        if (pool) vkDestroyDescriptorPool(device,pool,nullptr);
        if (descriptors) vkDestroyDescriptorSetLayout(device,descriptors,nullptr);
        if (counter) vkDestroyBuffer(device,counter,nullptr);
        if (counterMemory) vkFreeMemory(device,counterMemory,nullptr);
        for (auto& image : images) {
            if (image.view) vkDestroyImageView(device,image.view,nullptr);
            if (image.image) vkDestroyImage(device,image.image,nullptr);
            if (image.memory) vkFreeMemory(device,image.memory,nullptr);
            image = {};
        }
        pipeline = {}; layout = {}; pool = {}; descriptors = {}; counter = {}; counterMemory = {};
    }

    VkDeviceMemory allocate(VkMemoryRequirements req) const {
        VkPhysicalDeviceMemoryProperties memory;
        vkGetPhysicalDeviceMemoryProperties(host.physicalDevice,&memory);
        for (uint32_t i=0; i<memory.memoryTypeCount; ++i) {
            if ((req.memoryTypeBits & (1u<<i)) &&
                (memory.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) {
                VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
                info.allocationSize = req.size;
                info.memoryTypeIndex = i;
                VkDeviceMemory allocation{};
                check(vkAllocateMemory(host.device,&info,nullptr,&allocation));
                return allocation;
            }
        }
        throw std::runtime_error("No device-local memory");
    }

    void build(const EndfieldAmdFrame& frame, uint32_t percent, uint32_t passes) {
        const auto device = host.device;
        point = frame.stage;
        const bool present = point == ENDFIELD_AMD_PRESENT;
        const auto pluginFolder = moduleDirectory(module);
        const auto localData = pluginFolder/"dlssnr-amd"/"CC_SILVER_AARDWOLD.bin";
        const auto folder = std::filesystem::is_regular_file(localData) ? pluginFolder : moduleDirectory(nullptr);
        if (!std::filesystem::is_regular_file(folder/"dlssnr-amd"/"CC_SILVER_AARDWOLD.bin"))
            throw std::runtime_error("Missing CC_SILVER_AARDWOLD.bin");
        if (present) buildComposition(frame, pluginFolder);
        const bool render = point == ENDFIELD_AMD_RENDER;
        for (size_t i = 5; i < (render ? images.size() : 7); ++i) {
            auto& image = images[i];
            VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            info.imageType = VK_IMAGE_TYPE_2D;
            info.format = frame.format;
            const bool renderOutput = i == 7;
            const auto size = renderOutput ? frame.extent : frame.region.extent;
            info.extent = {size.width, size.height, 1};
            info.mipLevels = info.arrayLayers = 1;
            info.samples = VK_SAMPLE_COUNT_1_BIT;
            info.usage = kTransfer;
            if (renderOutput) info.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
            check(vkCreateImage(device, &info, nullptr, &image.image));
            VkMemoryRequirements requirements;
            vkGetImageMemoryRequirements(device, image.image, &requirements);
            image.memory = allocate(requirements);
            check(vkBindImageMemory(device, image.image, image.memory, 0));
        }
        buildRuntime(frame, percent, passes, folder);
    }

    void buildComposition(const EndfieldAmdFrame& frame, const std::filesystem::path& pluginFolder) {
        const auto device = host.device;
        const auto shaderPath = pluginFolder/"endfield-amd-composite.spv";
        std::ifstream shader(shaderPath,std::ios::binary|std::ios::ate);
        if (!shader || shader.tellg() <= 0 || shader.tellg()%4 != 0)
            throw std::runtime_error("Missing or invalid endfield-amd-composite.spv");
        std::vector<uint32_t> code(static_cast<size_t>(shader.tellg())/4);
        shader.seekg(0);
        if (!shader.read(reinterpret_cast<char*>(code.data()),static_cast<std::streamsize>(code.size()*4)))
            throw std::runtime_error("Cannot read composition shader");

        for (size_t i=0; i<5; ++i) {
            const bool output = i==4;
            const auto size = frame.extent;
            auto& img = images[i];
            VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            info.imageType = VK_IMAGE_TYPE_2D;
            info.format = output ? frame.format : VK_FORMAT_R8G8B8A8_UNORM;
            info.extent = {size.width,size.height,1};
            info.mipLevels = info.arrayLayers = 1;
            info.samples = VK_SAMPLE_COUNT_1_BIT;
            info.usage = kTransfer | (output ? VK_IMAGE_USAGE_SAMPLED_BIT : VK_IMAGE_USAGE_STORAGE_BIT);
            check(vkCreateImage(device,&info,nullptr,&img.image));
            VkMemoryRequirements req;
            vkGetImageMemoryRequirements(device,img.image,&req);
            img.memory = allocate(req);
            check(vkBindImageMemory(device,img.image,img.memory,0));
            if (!output) {
                VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
                view.image = img.image;
                view.viewType = VK_IMAGE_VIEW_TYPE_2D;
                view.format = info.format;
                view.subresourceRange = kRange;
                check(vkCreateImageView(device,&view,nullptr,&img.view));
            }
        }
        VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        buffer.size = sizeof(uint32_t);
        buffer.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        check(vkCreateBuffer(device,&buffer,nullptr,&counter));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device,counter,&req);
        counterMemory = allocate(req);
        check(vkBindBufferMemory(device,counter,counterMemory,0));

        std::array<VkDescriptorSetLayoutBinding,5> bindings{};
        for (uint32_t i=0; i<bindings.size(); ++i)
            bindings[i] = {i,i<4 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                           1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
        VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dl.bindingCount = static_cast<uint32_t>(bindings.size());
        dl.pBindings = bindings.data();
        check(vkCreateDescriptorSetLayout(device,&dl,nullptr,&descriptors));

        std::array<VkDescriptorPoolSize,2> sizes{{{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,4},
                                                  {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1}}};
        VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dp.maxSets = 1;
        dp.poolSizeCount = static_cast<uint32_t>(sizes.size());
        dp.pPoolSizes = sizes.data();
        check(vkCreateDescriptorPool(device,&dp,nullptr,&pool));
        VkDescriptorSetAllocateInfo ds{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ds.descriptorPool = pool; ds.descriptorSetCount = 1; ds.pSetLayouts = &descriptors;
        check(vkAllocateDescriptorSets(device,&ds,&set));

        std::array<VkDescriptorImageInfo,4> views{};
        std::array<VkWriteDescriptorSet,5> writes{};
        for (uint32_t i=0; i<views.size(); ++i) {
            views[i] = {VK_NULL_HANDLE,images[i].view,VK_IMAGE_LAYOUT_GENERAL};
            writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,i,0,1,
                         VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,&views[i],nullptr,nullptr};
        }
        VkDescriptorBufferInfo cb{counter,0,sizeof(uint32_t)};
        writes[4] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,4,0,1,
                     VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,nullptr,&cb,nullptr};
        vkUpdateDescriptorSets(device,static_cast<uint32_t>(writes.size()),writes.data(),0,nullptr);

        VkPushConstantRange push{VK_SHADER_STAGE_COMPUTE_BIT,0,5*sizeof(uint32_t)};
        VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pl.setLayoutCount = 1; pl.pSetLayouts = &descriptors;
        pl.pushConstantRangeCount = 1; pl.pPushConstantRanges = &push;
        check(vkCreatePipelineLayout(device,&pl,nullptr,&layout));
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sm.codeSize = code.size()*4; sm.pCode = code.data();
        VkShaderModule shaderModule{};
        check(vkCreateShaderModule(device,&sm,nullptr,&shaderModule));
        VkComputePipelineCreateInfo cp{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        cp.layout = layout;
        cp.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_COMPUTE_BIT,
                    shaderModule,"main",nullptr};
        const auto result = vkCreateComputePipelines(device,VK_NULL_HANDLE,1,&cp,nullptr,&pipeline);
        vkDestroyShaderModule(device,shaderModule,nullptr);
        check(result);

    }

    void buildRuntime(const EndfieldAmdFrame& frame, uint32_t percent, uint32_t passes,
                      const std::filesystem::path& folder) {
        nr::HostDevice adopted{};
        adopted.instance = host.instance; adopted.physical = host.physicalDevice;
        adopted.device = host.device; adopted.queue = host.queue; adopted.queue_family = host.queueFamily;
        adopted.arch = nr::arch::GpuArch::rdna4;
        adopted.buffer_device_address = host.bufferDeviceAddress != 0;
        nr::renodx::StageConfig sc{};
        sc.shaders = utf8(folder/"dlssnr-amd"/"shaders"/"renodx");
        sc.width = frame.region.extent.width; sc.height = frame.region.extent.height;
        sc.nr_width = std::max(32u,sc.width*percent/100);
        sc.nr_height = std::max(32u,sc.height*percent/100);
        sc.frame_format = frame.format;
        sc.present = frame.stage == ENDFIELD_AMD_PRESENT ? 1 : 0;
        sc.settings.passes = passes;
        nr::RuntimeConfig rc{};
        rc.root = utf8(folder); rc.network = 0;
        rc.width = sc.nr_width; rc.height = sc.nr_height;
        rc.colour_format = VK_FORMAT_R16G16B16A16_SFLOAT;
        rc.motion_point = true; // DLSS samples the engine vector at the colour pixel.
        nr::TemporalConfig temporal{};
        temporal.enable = std::filesystem::is_regular_file(folder/"dlssnr-amd"/"shaders"/"temporal"/"temporal_pre_fp32.spv");
        for (uint32_t pass = 0; pass < passes; ++pass)
            runtimes.push_back(std::make_unique<nr::Runtime>(adopted, rc, nr::ControlMaskConfig{}, temporal));
        temporalAvailable = temporal.enable;
        stage = std::make_unique<nr::renodx::Stage>(adopted,sc);
        extent = frame.extent; sceneExtent = frame.region.extent; scale = percent; format = frame.format; generation = frame.swapchainGeneration;
        resetHistory = true;
    }
};

void barrier(VkCommandBuffer cmd,VkImage img,VkImageLayout before,VkImageLayout after) {
    VkImageMemoryBarrier info{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    info.srcAccessMask = before == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_MEMORY_READ_BIT;
    info.dstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_MEMORY_READ_BIT;
    info.oldLayout = before; info.newLayout = after;
    info.srcQueueFamilyIndex = info.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    info.image = img;
    info.subresourceRange = kRange;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,
                         0,nullptr,0,nullptr,1,&info);
}

void sync(VkCommandBuffer cmd) {
    VkMemoryBarrier mem{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    mem.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    mem.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,0,
                         1,&mem,0,nullptr,0,nullptr);
}

void copy(VkCommandBuffer cmd,VkImage from,VkImageLayout fromLayout,VkImage to,VkImageLayout toLayout,
          VkExtent2D extent,VkOffset2D fromOffset = {},VkOffset2D toOffset = {}) {
    VkImageCopy region{{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{fromOffset.x,fromOffset.y,0},
                       {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},{toOffset.x,toOffset.y,0},
                       {extent.width,extent.height,1}};
    vkCmdCopyImage(cmd,from,fromLayout,to,toLayout,1,&region);
}

void VKAPI_CALL getSettings(EndfieldAmdSettings* value) {
    if (!value) return;
    std::lock_guard lock(settingsMutex);
    loadSettings();
    *value = settings;
}

void VKAPI_CALL setSettings(const EndfieldAmdSettings* value) {
    if (!value) return;
    std::lock_guard lock(settingsMutex);
    loadSettings();
    EndfieldAmdSettings next{
        value->enabled != 0,
        value->compareOriginal != 0,
        resolutionPreset(static_cast<float>(value->modelPercent)),
        limitLook(value->intensity, defaults.intensity),
        limitLook(value->localTone, defaults.localTone),
        limitLook(value->localStructure, defaults.localStructure),
        value->characterMask != 0,
        value->style <= 2 ? value->style : defaults.style,
        std::isfinite(value->skinStructure) ? std::clamp(value->skinStructure, -1.f, 1.f) : defaults.skinStructure,
        value->independentSkin != 0,
        value->detailStability <= 2 ? value->detailStability : defaults.detailStability,
        std::min(value->renderPasses, ENDFIELD_AMD_MAX_PASSES),
        std::min(value->upscaledPasses, ENDFIELD_AMD_MAX_PASSES),
        std::min(value->presentPasses, ENDFIELD_AMD_MAX_PASSES),
        value->adjustLook != 0,
    };
    bool adjusted = next.adjustLook != settings.adjustLook;
    for (const auto& control : endfield::lookControls) {
        const float input = value->*control.field;
        next.*control.field = std::isfinite(input) ? std::clamp(input, control.minimum, control.maximum)
                                                   : control.initial;
        adjusted |= next.*control.field != settings.*control.field;
    }
    for (const auto& control : endfield::exposureChoices) {
        const auto input = value->*control.field;
        next.*control.field = input <= control.maximum ? input : control.initial;
    }
    for (const auto& control : endfield::exposureControls) {
        const float input = value->*control.field;
        next.*control.field = std::isfinite(input) ? std::clamp(input, control.minimum, control.maximum)
                                                   : control.initial;
    }
    next.toggleKey = validHotkey(value->toggleKey, defaults.toggleKey);
    next.screenshotKey = validHotkey(value->screenshotKey, defaults.screenshotKey);
    if (next.screenshotKey == next.toggleKey)
        next.screenshotKey = 0;
    const auto* terminator = static_cast<const char*>(std::memchr(value->screenshotDirectory, 0,
                                                                  sizeof(value->screenshotDirectory)));
    if (terminator)
        setScreenshotDirectory(next, {value->screenshotDirectory, terminator});
    for (const auto& control : endfield::pipelineChoices) {
        const auto input = value->*control.field;
        next.*control.field = input <= control.maximum ? input : control.initial;
    }
    const bool changed = next.toggleKey != settings.toggleKey || next.screenshotKey != settings.screenshotKey ||
        std::strcmp(next.screenshotDirectory, settings.screenshotDirectory) != 0 ||
        !endfield::pipelineChoicesEqual(next, settings) ||
        next.enabled != settings.enabled || next.modelPercent != settings.modelPercent ||
        next.renderPasses != settings.renderPasses || next.upscaledPasses != settings.upscaledPasses ||
        next.presentPasses != settings.presentPasses ||
        adjusted || !sameLook(next, settings) || !endfield::exposureControlsEqual(next, settings);
    settings = next;
    if (changed || settingsSaveFailed) settingsSaveFailed = !saveSettings();
}

void VKAPI_CALL getStatus(char* message,uint32_t size) {
    if (!message || !size) return;
    std::lock_guard lock(settingsMutex);
    if (settingsSaveFailed) {
        constexpr char warning[] = "Cannot save endfield-amd-nr.ini";
        const size_t length = std::min(sizeof(warning) - 1, size_t(size - 1));
        std::memcpy(message, warning, length);
        message[length] = 0;
        return;
    }
    const size_t length = std::min(status.size(),size_t(size-1));
    std::memcpy(message,status.data(),length);
    message[length] = 0;
}

void* VKAPI_CALL create(const EndfieldAmdHost* host) {
    if (!host || !host->instance || !host->physicalDevice || !host->device || !host->queue) return nullptr;
    try { return new Bridge(*host); } catch (...) { return nullptr; }
}

uint32_t VKAPI_CALL record(void* instance,const EndfieldAmdFrame* frame,EndfieldAmdOutput* output) {
    if (!instance || !frame || !output) return 0;
    *output = {};
    auto& b = *static_cast<Bridge*>(instance);
    const auto decline = [&](const char* reason) {
        std::snprintf(output->reason,sizeof(output->reason),"%s",reason);
        setStatus(reason);
        return 0u;
    };
    EndfieldAmdSettings s{};
    getSettings(&s);
    uint32_t passes = 0;
    switch (frame->stage) {
        case ENDFIELD_AMD_RENDER: passes = s.renderPasses; break;
        case ENDFIELD_AMD_UPSCALED: passes = s.upscaledPasses; break;
        case ENDFIELD_AMD_PRESENT: passes = s.presentPasses; break;
    }
    if (!passes || !s.enabled || s.compareOriginal || s.intensity == 0) {
        b.resetHistory = true;
        return decline("Showing original FSR frame");
    }
    if (!b.host.shaderFloat16 || !b.host.storageBuffer16BitAccess || !b.host.storageBuffer8BitAccess ||
        !b.host.shaderFloat8 || !b.host.cooperativeMatrix || !b.host.subgroupSizeControl ||
        !b.host.workgroupMemoryExplicitLayout) {
        return decline("Logical device lacks required MochiNR features");
    }
    const bool present = frame->stage == ENDFIELD_AMD_PRESENT;
    const bool render = frame->stage == ENDFIELD_AMD_RENDER;
    if (!present && !render && frame->stage != ENDFIELD_AMD_UPSCALED)
        return decline("Invalid NR stage");
    if (!frame->commandBuffer || !frame->realColor ||
        (present && (!frame->hudlessColor || frame->realColor == frame->hudlessColor)) ||
        !frame->extent.width || !frame->extent.height)
        return decline("Missing command buffer, color image or extent");
    if (frame->frameId == b.lastFrame)
        return decline("Frame already recorded");
    const auto region = frame->region;
    if (region.offset.x < 0 || region.offset.y < 0 || !region.extent.width || !region.extent.height ||
        uint64_t(region.offset.x)+region.extent.width>frame->extent.width ||
        uint64_t(region.offset.y)+region.extent.height>frame->extent.height)
        return decline("Image region is outside the color extent");
    if (b.failure[0]) return decline(b.failure.data());
    try {
        if (!b.stage) {
            VkPhysicalDeviceProperties gpu{};
            vkGetPhysicalDeviceProperties(b.host.physicalDevice,&gpu);
            if (gpu.vendorID != 0x1002 || gpu.deviceID != 0x7590)
                throw std::runtime_error("This build targets Radeon RX 9060 XT (gfx1200)");
            setStatus("Building MochiNR Vulkan pipelines");
            b.build(*frame,s.modelPercent,passes);
        }
        if (b.point != frame->stage || b.runtimes.size() != passes ||
            b.generation != frame->swapchainGeneration || b.scale != s.modelPercent ||
            b.extent.width != frame->extent.width || b.extent.height != frame->extent.height ||
            b.sceneExtent.width != region.extent.width || b.sceneExtent.height != region.extent.height ||
            b.format != frame->format) {
            return decline("Waiting for host to retire old Vulkan resources");
        }

        const auto cmd = frame->commandBuffer;
        const auto real = frame->realColor;
        const auto clean = present ? frame->hudlessColor : real;
        const auto cleanLayout = present ? frame->hudlessLayout : frame->realLayout;
        const auto enhanced = b.images[4].image;
        for (const auto& image : b.images)
            if (image.image) barrier(cmd,image.image,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_GENERAL);

        if (present) {
            barrier(cmd,real,frame->realLayout,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            copy(cmd,real,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,b.images[0].image,VK_IMAGE_LAYOUT_GENERAL,b.extent);
            barrier(cmd,real,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,frame->realLayout);
        }
        if (cleanLayout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
            barrier(cmd,clean,cleanLayout,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        if (present) {
            copy(cmd,clean,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,b.images[1].image,VK_IMAGE_LAYOUT_GENERAL,b.extent);
            copy(cmd,clean,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,b.images[2].image,VK_IMAGE_LAYOUT_GENERAL,b.extent);
        }
        if (render && (region.offset.x || region.offset.y ||
            region.extent.width != b.extent.width || region.extent.height != b.extent.height))
            copy(cmd,clean,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,b.images[7].image,VK_IMAGE_LAYOUT_GENERAL,b.extent);
        copy(cmd,clean,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,b.images[5].image,VK_IMAGE_LAYOUT_GENERAL,
             region.extent,region.offset);
        sync(cmd);
        if (cleanLayout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
            barrier(cmd,clean,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,cleanLayout);

        nr::renodx::Settings look{};
        look.style = s.style;
        look.intensity = s.intensity;
        look.local_tone = s.localTone;
        look.local_structure = s.localStructure;
        look.skin_structure = s.skinStructure;
        look.skin_independent = s.independentSkin != 0;
        look.auto_mask = s.characterMask != 0;
        look.detail_stability = s.detailStability;
        look.passes = passes;
        look.look_mode = s.adjustLook != 0;
        look.look_strength = s.lookStrength;
        look.look_brighten = s.lookBrighten;
        look.look_darken = s.lookDarken;
        look.look_max_brighten = s.lookMaxBrighten;
        look.look_max_darken = s.lookMaxDarken;
        look.look_colour = s.lookColour;
        look.look_hue = s.lookHue;
        look.look_max_colour = s.lookMaxColour;
        look.look_shadows = s.lookShadows;
        look.look_midtones = s.lookMidtones;
        look.look_highlights = s.lookHighlights;
        look.look_tone = s.lookTone;
        look.look_detail = s.lookDetail;
        look.look_detail_radius = s.lookDetailRadius;
        look.look_halo = s.lookHalo;
        look.look_halo_bright = s.lookHaloBright;
        look.feed_mode = s.feedMode;
        look.look_upsample = s.lookUpsample;
        look.norm_governor = s.normGovernor;
        look.norm_cut_aware = s.normCutAware != 0;
        look.norm_slew_stops = s.normSlewStops;
        look.norm_attack_stops = s.normAttackStops;
        look.norm_release_stops = s.normReleaseStops;
        b.stage->set(look);
        nr::renodx::StageFrame stageFrame{};
        stageFrame.after_upscale = frame->stage != ENDFIELD_AMD_RENDER;
        stageFrame.colour = {b.images[5].image,frame->format,region.extent.width,region.extent.height};
        stageFrame.output = {b.images[6].image,frame->format,region.extent.width,region.extent.height};
        stageFrame.fast_motion_available = false;
        stageFrame.preprocess = {s.preprocess != 0, static_cast<int>(s.prepExposure), s.prepBias,
                                 static_cast<int>(s.prepCurve), s.prepContrast, s.prepSaturation,
                                 s.prepInverse != 0};
        if (!present) {
            stageFrame.pre_exposure = frame->preExposure;
            stageFrame.exposure_scale = frame->exposureScale;
            stageFrame.auto_exposure = frame->autoExposure != 0;
            if (frame->exposure)
                stageFrame.exposure = {frame->exposure,frame->exposureFormat,1,1,
                                       frame->exposureLayout,frame->exposureLayout};
        }
        if (frame->motion) {
            stageFrame.motion = {frame->motion,frame->motionFormat,frame->motionExtent.width,frame->motionExtent.height,
                                 frame->motionLayout,frame->motionLayout};
            stageFrame.motion.usage = frame->motionUsage;
            stageFrame.motion_x = static_cast<uint32_t>(frame->motionOffset.x);
            stageFrame.motion_y = static_cast<uint32_t>(frame->motionOffset.y);
            stageFrame.motion_scale_x = frame->motionScaleX;
            stageFrame.motion_scale_y = frame->motionScaleY;
        }
        const bool temporal = b.temporalAvailable && frame->motion && frame->depth;
        const bool regionChanged = region.offset.x != b.lastRegion.offset.x || region.offset.y != b.lastRegion.offset.y ||
                                   region.extent.width != b.lastRegion.extent.width ||
                                   region.extent.height != b.lastRegion.extent.height;
        stageFrame.reset = b.resetHistory || frame->reset || frame->frameId != b.lastFrame+1 || regionChanged ||
                           !sameLook(s, b.lastLook) || !endfield::exposureControlsEqual(s, b.lastLook) ||
                           temporal != b.usedTemporal;
        stageFrame.style_grade = b.runtimes.front()->style_grade_active();
        stageFrame.style_grade_accel = b.runtimes.front()->style_grade_accelerated();
        uint32_t applied = 0;
        const auto count = b.stage->record(cmd,stageFrame,[&](uint32_t pass,const nr::ColourFrame& proxy,
                                                            const nr::ColourFrame& target,bool reset) {
            if (pass >= b.runtimes.size())
                return;
            auto& runtime = *b.runtimes[pass];
            nr::Controls controls{};
            controls.style = static_cast<int>(look.style);
            controls.intensity = look.intensity;
            controls.local_tone = look.local_tone;
            // Yukikaze SentSkinSteering caps the model's structure input with character protection enabled.
            controls.local_structure = look.auto_mask && look.skin_independent
                ? std::min(look.local_structure,1.f) : look.local_structure;
            controls.skin_structure = look.auto_mask && look.skin_independent && look.skin_structure < 0.f
                ? 1.f : look.skin_structure;
            controls.automatic_mask = look.auto_mask;
            if (temporal) {
                nr::EngineFrame engine{};
                engine.colour = proxy;
                engine.target = target;
                engine.motion = stageFrame.motion;
                engine.motion_x = stageFrame.motion_x;
                engine.motion_y = stageFrame.motion_y;
                engine.motion_texture_width = frame->motionTextureExtent.width;
                engine.motion_texture_height = frame->motionTextureExtent.height;
                engine.motion_scale_x = stageFrame.motion_scale_x;
                engine.motion_scale_y = stageFrame.motion_scale_y;
                engine.depth = {frame->depth,frame->depthFormat,frame->depthExtent.width,frame->depthExtent.height,
                                frame->depthLayout,frame->depthLayout};
                engine.depth.usage = frame->depthUsage;
                engine.depth_x = static_cast<uint32_t>(frame->depthOffset.x);
                engine.depth_y = static_cast<uint32_t>(frame->depthOffset.y);
                engine.depth_inverted = s.depthMode == 0 ? frame->depthInverted != 0 : s.depthMode == 2;
                engine.reset = reset;
                applied += runtime.record_engine(cmd,engine,controls).frame.applied;
                return;
            }
            // The runtime's non-temporal path works in place. Preserve the stage's original proxy.
            barrier(cmd,proxy.image,proxy.before,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
            barrier(cmd,target.image,target.before,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            copy(cmd,proxy.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,target.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 {proxy.width,proxy.height});
            barrier(cmd,proxy.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,proxy.after);
            barrier(cmd,target.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,target.before);
            applied += runtime.record(cmd,target,controls,reset).applied;
        });
        output->exposureFeed = b.stage->facts().feed;
        output->historyReset = stageFrame.reset;
        if (count != passes || applied != passes) {
            b.resetHistory = true;
            std::snprintf(output->reason,sizeof(output->reason),
                          "MochiNR applied %u/%u passes (stage recorded %u)",applied,passes,count);
            setStatus(output->reason);
            return 0;
        }

        sync(cmd);
        if (render) {
            const auto result = b.images[7].image;
            copy(cmd,b.images[6].image,VK_IMAGE_LAYOUT_GENERAL,result,VK_IMAGE_LAYOUT_GENERAL,
                 region.extent,{},region.offset);
            barrier(cmd,result,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            output->renderColor = result;
        } else if (!present) {
            barrier(cmd,real,frame->realLayout,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            copy(cmd,b.images[6].image,VK_IMAGE_LAYOUT_GENERAL,real,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 region.extent,{},region.offset);
            barrier(cmd,real,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,frame->realLayout);
        } else {
            copy(cmd,b.images[6].image,VK_IMAGE_LAYOUT_GENERAL,b.images[2].image,VK_IMAGE_LAYOUT_GENERAL,
                 region.extent,{},region.offset);
            vkCmdFillBuffer(cmd,b.counter,0,sizeof(uint32_t),0);
            sync(cmd);
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,b.pipeline);
            vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_COMPUTE,b.layout,0,1,&b.set,0,nullptr);
            std::array<uint32_t,5> args{static_cast<uint32_t>(region.offset.x),static_cast<uint32_t>(region.offset.y),
                                        region.extent.width,region.extent.height,0};
            const auto dispatch = [&] {
                vkCmdPushConstants(cmd,b.layout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(args),args.data());
                vkCmdDispatch(cmd,(b.extent.width+7)/8,(b.extent.height+7)/8,1);
            };
            dispatch();
            sync(cmd);
            args[4] = 1;
            dispatch();
            sync(cmd);
            copy(cmd,b.images[2].image,VK_IMAGE_LAYOUT_GENERAL,enhanced,VK_IMAGE_LAYOUT_GENERAL,b.extent);
            barrier(cmd,enhanced,VK_IMAGE_LAYOUT_GENERAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            barrier(cmd,real,frame->realLayout,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            copy(cmd,b.images[3].image,VK_IMAGE_LAYOUT_GENERAL,real,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,b.extent);
            barrier(cmd,real,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,frame->realLayout);
            output->hudlessColor = enhanced;
            output->layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        }
        b.resetHistory = false;
        b.usedTemporal = temporal;
        b.lastFrame = frame->frameId;
        b.lastRegion = region;
        b.lastLook = s;
        if (!present) {
            setStatus(frame->stage == ENDFIELD_AMD_RENDER
                ? "MochiNR recorded before Vulkan FSR upscaling"
                : "MochiNR recorded after Vulkan FSR upscaling");
            return 1;
        }
        const char* temporalStatus = b.runtimes.front()->motion_without_depth()
            ? "MochiNR recorded before Vulkan FSR-FG (motion history; depth sampling disabled by MochiNR)"
            : "MochiNR recorded before Vulkan FSR-FG (same-frame depth + motion history)";
        setStatus(temporal ? temporalStatus
                         : frame->motion ? "MochiNR recorded before Vulkan FSR-FG (Detail Stability active)"
                                : "MochiNR recorded before Vulkan FSR-FG (no compatible motion guide)");
        return 1;
    } catch (const std::exception& e) {
        std::snprintf(b.failure.data(),b.failure.size(),"%s",e.what());
        return decline(b.failure.data());
    } catch (...) {
        std::snprintf(b.failure.data(),b.failure.size(),"Unknown MochiNR failure");
        return decline(b.failure.data());
    }
}

void VKAPI_CALL reset(void* instance) {
    if (instance) static_cast<Bridge*>(instance)->resetHistory = true;
}

void VKAPI_CALL destroy(void* instance) { delete static_cast<Bridge*>(instance); }

bool reShadeMenuVisible = false;

void VKAPI_CALL setReShadeMenuVisible(VkBool32 visible) {
    std::lock_guard lock(settingsMutex);
    reShadeMenuVisible = visible != VK_FALSE;
}

struct HotkeyEdge {
    uint32_t lastKey = 0;
    bool wasDown = false;
    bool wasEligible = false;

    bool poll(uint32_t key, bool eligible) {
        const bool down = key != 0 && (GetAsyncKeyState(static_cast<int>(key)) & 0x8000) != 0;
        const bool pressed = eligible && wasEligible && lastKey == key && down && !wasDown;
        lastKey = key;
        wasDown = down;
        wasEligible = eligible;
        return pressed;
    }
};

bool screenshotRequested = false;

void VKAPI_CALL pollHotkeys(VkBool32 menuVisible) {
    std::lock_guard lock(settingsMutex);
    loadSettings();
    static HotkeyEdge toggle;
    static HotkeyEdge screenshot;
    DWORD foregroundProcess = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundProcess);
    const bool eligible = !menuVisible && !reShadeMenuVisible && foregroundProcess == GetCurrentProcessId();
    if (toggle.poll(settings.toggleKey, eligible)) {
        settings.enabled = !settings.enabled;
        settingsSaveFailed = !saveSettings();
    }
    const bool capture = screenshot.poll(settings.screenshotKey, eligible);
    screenshotRequested = eligible && (screenshotRequested || capture);
}

VkBool32 VKAPI_CALL takeScreenshotRequest() {
    std::lock_guard lock(settingsMutex);
    const bool pending = screenshotRequested;
    screenshotRequested = false;
    return pending;
}

VkBool32 VKAPI_CALL queueScreenshot(const void* pixels, VkExtent2D extent, VkFormat format) {
    try {
        std::filesystem::path directory;
        {
            std::lock_guard lock(settingsMutex);
            loadSettings();
            const auto configured = std::u8string_view(reinterpret_cast<const char8_t*>(settings.screenshotDirectory));
            directory = configured.empty() ? std::filesystem::path(L"DLSS5 Screenshots") : std::filesystem::path(configured);
        }
        if (directory.is_relative())
            directory = moduleDirectory(nullptr) / directory;
        return endfield::QueueScreenshot(module, std::move(directory), pixels, extent, format);
    } catch (...) {
        OutputDebugStringA("[Endfield AMD] Screenshot could not be queued\n");
        return VK_FALSE;
    }
}

const EndfieldAmdBridgeApi api{ENDFIELD_AMD_BRIDGE_ABI,sizeof(EndfieldAmdBridgeApi),
    create,record,reset,destroy,getSettings,setSettings,getStatus,pollHotkeys,
    takeScreenshotRequest,queueScreenshot,setReShadeMenuVisible};
}

extern "C" __declspec(dllexport) const EndfieldAmdBridgeApi* VKAPI_CALL
EndfieldAmdBridgeGetApi(uint32_t version,uint32_t size) {
    return version==api.version && size==api.size ? &api : nullptr;
}

BOOL WINAPI DllMain(HINSTANCE instance,DWORD reason,LPVOID) {
    if (reason==DLL_PROCESS_ATTACH) module = instance;
    return TRUE;
}
