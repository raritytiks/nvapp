// Transparency antialiasing: leaves, fences and hair are often a flat surface
// from which the shader cuts out holes. Multisampling only smooths the outline
// of the surface. Such shaders can run several times for each pixel instead.
#pragma once
#include "config.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vulkan/vulkan.h>

// Whether a shader in SPIR-V can throw away single pixels
inline bool discardsPixels(const uint32_t *code, size_t bytes)
{
    constexpr uint32_t kMagic = 0x07230203, kHeader = 5;
    constexpr uint32_t kKill = 252, kTerminateInvocation = 4416, kDemoteToHelper = 5380;
    const size_t words = bytes / 4;
    if (!code || words < kHeader || code[0] != kMagic)
        return false;
    for (size_t i = kHeader; i < words;) {
        const uint32_t operation = code[i] & 0xffff, length = code[i] >> 16;
        if (operation == kKill || operation == kTerminateInvocation || operation == kDemoteToHelper)
            return true;
        if (!length)
            return false; // broken
        i += length;
    }
    return false;
}

// The pipelines that can be changed: complete ones that draw with multisampling.
// Those put together from parts must have the same state in all of them.
inline bool usesMultisampling(const VkGraphicsPipelineCreateInfo &info)
{
    if (info.flags & VK_PIPELINE_CREATE_LIBRARY_BIT_KHR)
        return false;
    for (auto *s = static_cast<const VkBaseInStructure *>(info.pNext); s; s = s->pNext) {
        if (s->sType == VK_STRUCTURE_TYPE_PIPELINE_LIBRARY_CREATE_INFO_KHR
            || s->sType == VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_LIBRARY_CREATE_INFO_EXT
            || s->sType == VK_STRUCTURE_TYPE_PIPELINE_CREATE_FLAGS_2_CREATE_INFO)
            return false;
    }
    if (const auto *dynamic = info.pDynamicState) {
        const auto *end = dynamic->pDynamicStates + dynamic->dynamicStateCount;
        if (std::any_of(dynamic->pDynamicStates, end, [](VkDynamicState state) {
                return state == VK_DYNAMIC_STATE_RASTERIZER_DISCARD_ENABLE
                       || state == VK_DYNAMIC_STATE_RASTERIZATION_SAMPLES_EXT;
            }))
            return false;
    }
    // Without rasterization the pointer to the state may be anything
    return info.pRasterizationState && !info.pRasterizationState->rasterizerDiscardEnable
           && info.pMultisampleState
           && info.pMultisampleState->rasterizationSamples > VK_SAMPLE_COUNT_1_BIT;
}

// The same state with at least that many runs of the shader for each pixel
inline VkPipelineMultisampleStateCreateInfo supersampled(VkPipelineMultisampleStateCreateInfo state,
                                                         int runs)
{
    const float share = std::min(1.0f, float(runs) / float(state.rasterizationSamples));
    state.minSampleShading = state.sampleShadingEnable ? std::max(state.minSampleShading, share) : share;
    state.sampleShadingEnable = VK_TRUE;
    return state;
}
