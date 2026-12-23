#pragma once
#include "config.h"

#include <algorithm>
#include <vulkan/vulkan.h>

// Only change conventional filtered, mipmapped color textures. Leave comparison,
// YCbCr, reduction and other special-purpose samplers to the game.
inline VkSamplerCreateInfo textureSampler(VkSamplerCreateInfo info, const Settings &config,
                                         bool supportsAnisotropy, float limit, float lodLimit = 2)
{
    if (!config.active || info.flags || info.pNext || info.compareEnable || info.unnormalizedCoordinates)
        return info;

    // Disabling filtering needs no device feature and also works with nearest mip selection.
    if (config.anisotropy == 1) {
        info.anisotropyEnable = VK_FALSE;
        info.maxAnisotropy = 1;
    }
    if ((!config.highQuality && info.mipmapMode != VK_SAMPLER_MIPMAP_MODE_LINEAR) || info.maxLod <= 0
        || info.minFilter != VK_FILTER_LINEAR || info.magFilter != VK_FILTER_LINEAR)
        return info;

    if (config.lodBias)
        info.mipLodBias = std::clamp(*config.lodBias, -lodLimit, lodLimit);
    if (config.clampNegativeLod)
        info.mipLodBias = std::max(0.0f, info.mipLodBias);
    if (config.trilinearOptimization)
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    else if (config.highQuality)
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;

    if (supportsAnisotropy && config.anisotropy >= 2) {
        info.anisotropyEnable = VK_TRUE;
        info.maxAnisotropy = std::min(float(config.anisotropy), limit);
    } else if (info.anisotropyEnable) {
        if (config.anisotropyCap)
            info.maxAnisotropy = std::min(info.maxAnisotropy, float(config.anisotropyCap));
        if (config.sampleCap)
            info.maxAnisotropy = std::min(info.maxAnisotropy, float(config.sampleCap));
    }
    return info;
}
