#pragma once
#include "config.h"

#include <algorithm>
#include <vulkan/vulkan.h>

// Only change conventional filtered, mipmapped color textures. Leave comparison,
// YCbCr, reduction and other special-purpose samplers to the game.
inline VkSamplerCreateInfo textureSampler(VkSamplerCreateInfo info, const Settings &config,
                                         bool supportsAnisotropy, float limit)
{
    if (!config.active || info.flags || info.pNext || info.compareEnable || info.unnormalizedCoordinates
        || info.mipmapMode != VK_SAMPLER_MIPMAP_MODE_LINEAR || info.maxLod <= 0
        || info.minFilter != VK_FILTER_LINEAR || info.magFilter != VK_FILTER_LINEAR)
        return info;

    if (config.clampNegativeLod)
        info.mipLodBias = std::max(0.0f, info.mipLodBias);
    if (config.trilinearOptimization)
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;

    if (supportsAnisotropy && config.anisotropy >= 2) {
        info.anisotropyEnable = VK_TRUE;
        info.maxAnisotropy = std::min(float(config.anisotropy), limit);
    } else if (info.anisotropyEnable) {
        if (config.anisotropyCap)
            info.maxAnisotropy = std::min(info.maxAnisotropy, float(config.anisotropyCap));
        if (config.sampleOptimization)
            info.maxAnisotropy = std::min(info.maxAnisotropy, 4.0f);
    }
    return info;
}
