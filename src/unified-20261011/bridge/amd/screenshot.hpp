// SPDX-License-Identifier: MIT
#pragma once

#include <windows.h>
#include <wincodec.h>
#include <atomic>
#include <cstdint>
#include <cwchar>
#include <filesystem>
#include <limits>
#include <memory>
#include <vector>

namespace endfield {
namespace screenshot {
template<typename T>
class ComObject {
public:
    ~ComObject() { if (value) value->Release(); }
    T* operator->() const { return value; }

    ComObject() = default;
    ComObject(const ComObject&) = delete;
    ComObject& operator=(const ComObject&) = delete;
    T* value = nullptr;
};

struct Job {
    HMODULE module;
    std::filesystem::path directory;
    VkExtent2D extent;
    VkFormat format;
    std::vector<uint8_t> pixels;
};

inline std::atomic_flag encoding;

inline bool writePng(const Job& job, const std::filesystem::path& path) {
    ComObject<IWICImagingFactory> factory;
    ComObject<IWICStream> stream;
    ComObject<IWICBitmapEncoder> encoder;
    ComObject<IWICBitmapFrameEncode> frame;
    ComObject<IPropertyBag2> options;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IWICImagingFactory, reinterpret_cast<void**>(&factory.value))) ||
        FAILED(factory->CreateStream(&stream.value)) ||
        FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) ||
        FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder.value)) ||
        FAILED(encoder->Initialize(stream.value, WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame.value, &options.value)) ||
        FAILED(frame->Initialize(options.value)) ||
        FAILED(frame->SetSize(job.extent.width, job.extent.height)))
        return false;

    WICPixelFormatGUID pixelFormat = GUID_WICPixelFormat24bppBGR;
    if (FAILED(frame->SetPixelFormat(&pixelFormat)) ||
        !IsEqualGUID(pixelFormat, GUID_WICPixelFormat24bppBGR))
        return false;

    // SDR swapchain bytes already carry the display values. Drop the compositor alpha.
    const bool bgra = job.format == VK_FORMAT_B8G8R8A8_UNORM || job.format == VK_FORMAT_B8G8R8A8_SRGB;
    std::vector<uint8_t> bgr(job.pixels.size() / 4 * 3);
    for (size_t src = 0, dest = 0; src < job.pixels.size(); src += 4, dest += 3) {
        bgr[dest] = job.pixels[src + (bgra ? 0 : 2)];
        bgr[dest + 1] = job.pixels[src + 1];
        bgr[dest + 2] = job.pixels[src + (bgra ? 2 : 0)];
    }
    return SUCCEEDED(frame->WritePixels(job.extent.height, job.extent.width * 3,
                                        static_cast<UINT>(bgr.size()), bgr.data())) &&
           SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

inline DWORD WINAPI encode(void* argument) {
    std::unique_ptr<Job> job(static_cast<Job*>(argument));
    const auto module = job->module;
    const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (SUCCEEDED(initialized)) {
        try {
            std::filesystem::create_directories(job->directory);
            SYSTEMTIME now{};
            GetLocalTime(&now);
            wchar_t name[96];
            std::swprintf(name, std::size(name), L"Endfield-%04u%02u%02u-%02u%02u%02u-%03u-%lu-%llu.png",
                          unsigned(now.wYear), unsigned(now.wMonth), unsigned(now.wDay),
                          unsigned(now.wHour), unsigned(now.wMinute), unsigned(now.wSecond),
                          unsigned(now.wMilliseconds), GetCurrentProcessId(),
                          static_cast<unsigned long long>(GetTickCount64()));
            const auto path = job->directory / name;
            auto temporary = path;
            temporary += L".tmp";
            if (writePng(*job, temporary) && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH))
                OutputDebugStringW((L"[Endfield AMD] Screenshot saved to " + path.wstring() + L"\n").c_str());
            else {
                DeleteFileW(temporary.c_str());
                OutputDebugStringA("[Endfield AMD] Screenshot PNG could not be saved\n");
            }
        } catch (...) {
            OutputDebugStringA("[Endfield AMD] Screenshot PNG could not be saved\n");
        }
        CoUninitialize();
    } else {
        OutputDebugStringA("[Endfield AMD] Screenshot encoder could not initialize COM\n");
    }
    job.reset();
    encoding.clear(std::memory_order_release);
    FreeLibraryAndExitThread(module, 0);
}
}

inline VkBool32 QueueScreenshot(HMODULE module, std::filesystem::path directory, const void* pixels,
                                VkExtent2D extent, VkFormat format) {
    const uint64_t pixelCount = uint64_t(extent.width) * extent.height;
    if (!pixels || pixelCount == 0 || pixelCount > UINT32_MAX / 4 ||
        (format != VK_FORMAT_R8G8B8A8_UNORM && format != VK_FORMAT_R8G8B8A8_SRGB &&
         format != VK_FORMAT_B8G8R8A8_UNORM && format != VK_FORMAT_B8G8R8A8_SRGB) ||
        screenshot::encoding.test_and_set(std::memory_order_acquire))
        return VK_FALSE;

    HMODULE retained = nullptr;
    try {
        const auto* begin = static_cast<const uint8_t*>(pixels);
        auto job = std::make_unique<screenshot::Job>(screenshot::Job{
            module, std::move(directory), extent, format, {begin, begin + pixelCount * 4}});
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(module), &retained)) {
            // Transfer ownership before the new thread can finish and destroy the job.
            auto* argument = job.release();
            if (const auto worker = CreateThread(nullptr, 0, screenshot::encode, argument, 0, nullptr)) {
                CloseHandle(worker);
                return VK_TRUE;
            }
            job.reset(argument);
        }
    } catch (...) {}
    if (retained)
        FreeLibrary(retained);
    screenshot::encoding.clear(std::memory_order_release);
    return VK_FALSE;
}
}
