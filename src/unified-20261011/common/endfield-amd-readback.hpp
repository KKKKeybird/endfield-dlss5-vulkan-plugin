// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <vulkan/vulkan.h>

namespace endfield {
struct ScreenshotReadback {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* pixels = nullptr;
    VkExtent2D extent{};
    VkFormat format = VK_FORMAT_UNDEFINED;

    void release(VkDevice device) {
        if (pixels)
            vkUnmapMemory(device, memory);
        if (buffer)
            vkDestroyBuffer(device, buffer, nullptr);
        if (memory)
            vkFreeMemory(device, memory, nullptr);
        *this = {};
    }

    bool record(VkPhysicalDevice adapter, VkDevice device, VkCommandBuffer cmd, VkImage image,
                VkImageLayout layout, VkExtent2D size, VkFormat imageFormat) {
        const uint64_t pixelCount = uint64_t(size.width) * size.height;
        if (!image || pixelCount == 0 || pixelCount > UINT32_MAX / 4 ||
            (imageFormat != VK_FORMAT_R8G8B8A8_UNORM && imageFormat != VK_FORMAT_R8G8B8A8_SRGB &&
             imageFormat != VK_FORMAT_B8G8R8A8_UNORM && imageFormat != VK_FORMAT_B8G8R8A8_SRGB))
            return false;

        const VkDeviceSize bytes = pixelCount * 4;
        if (pixels == nullptr || size.width != extent.width || size.height != extent.height) {
            release(device);
            if (!allocate(adapter, device, bytes)) {
                release(device);
                return false;
            }
        }
        extent = size;
        format = imageFormat;

        VkImageMemoryBarrier transition{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        transition.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        transition.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        transition.oldLayout = layout;
        transition.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        transition.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        transition.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        transition.image = image;
        transition.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0, 0, nullptr, 0, nullptr, 1, &transition);

        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {extent.width, extent.height, 1};
        vkCmdCopyImageToBuffer(cmd, image, transition.newLayout, buffer, 1, &copy);

        transition.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        transition.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        transition.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        transition.newLayout = layout;
        VkBufferMemoryBarrier toHost{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER};
        toHost.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        toHost.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        toHost.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toHost.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        toHost.buffer = buffer;
        toHost.size = bytes;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_HOST_BIT,
                             0, 0, nullptr, 1, &toHost, 1, &transition);
        return true;
    }

private:
    bool allocate(VkPhysicalDevice adapter, VkDevice device, VkDeviceSize bytes) {
        VkBufferCreateInfo create{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        create.size = bytes;
        create.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (vkCreateBuffer(device, &create, nullptr, &buffer) != VK_SUCCESS)
            return false;

        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, buffer, &requirements);
        VkPhysicalDeviceMemoryProperties properties{};
        vkGetPhysicalDeviceMemoryProperties(adapter, &properties);
        constexpr auto host = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        for (uint32_t index = 0; index < properties.memoryTypeCount; ++index) {
            if (!(requirements.memoryTypeBits & (1u << index)) ||
                (properties.memoryTypes[index].propertyFlags & host) != host)
                continue;
            VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            allocation.allocationSize = requirements.size;
            allocation.memoryTypeIndex = index;
            return vkAllocateMemory(device, &allocation, nullptr, &memory) == VK_SUCCESS &&
                   vkBindBufferMemory(device, buffer, memory, 0) == VK_SUCCESS &&
                   vkMapMemory(device, memory, 0, bytes, 0, &pixels) == VK_SUCCESS;
        }
        return false;
    }
};
}
