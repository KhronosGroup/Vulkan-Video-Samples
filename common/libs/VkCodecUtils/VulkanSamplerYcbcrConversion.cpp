/*
* Copyright 2023 NVIDIA Corporation.
*
* Licensed under the Apache License, Version 2.0 (the "License");
* you may not use this file except in compliance with the License.
* You may obtain a copy of the License at
*
*    http://www.apache.org/licenses/LICENSE-2.0
*
* Unless required by applicable law or agreed to in writing, software
* distributed under the License is distributed on an "AS IS" BASIS,
* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
* See the License for the specific language governing permissions and
* limitations under the License.
*/

#include <stdio.h>
#include <string.h>
#include "VulkanSamplerYcbcrConversion.h"
#include "nvidia_utils/vulkan/ycbcrvkinfo.h"

static bool HasChromaLocation(VkFormatFeatureFlags formatFeatures)
{
    return (formatFeatures & (VK_FORMAT_FEATURE_MIDPOINT_CHROMA_SAMPLES_BIT |
                              VK_FORMAT_FEATURE_COSITED_CHROMA_SAMPLES_BIT)) != 0;
}

static bool SameConversionCreateInfo(const VkSamplerYcbcrConversionCreateInfo& a,
                                     const VkSamplerYcbcrConversionCreateInfo& b)
{
    return (a.format == b.format) && (a.ycbcrModel == b.ycbcrModel) && (a.ycbcrRange == b.ycbcrRange) &&
           (a.components.r == b.components.r) && (a.components.g == b.components.g) &&
           (a.components.b == b.components.b) && (a.components.a == b.components.a) &&
           (a.xChromaOffset == b.xChromaOffset) && (a.yChromaOffset == b.yChromaOffset) &&
           (a.chromaFilter == b.chromaFilter) &&
           (a.forceExplicitReconstruction == b.forceExplicitReconstruction);
}

bool VulkanSamplerYcbcrConversion::SamplerRequiresUpdate(const VkSamplerCreateInfo* pSamplerCreateInfo,
                                                         const VkSamplerYcbcrConversionCreateInfo* pSamplerYcbcrConversionCreateInfo) const
{
    if (pSamplerCreateInfo) {
        if (memcmp(&m_samplerInfo, pSamplerCreateInfo, sizeof(m_samplerInfo))) {
            return true;
        }
    }

    if (pSamplerYcbcrConversionCreateInfo) {
        if (!SameConversionCreateInfo(m_samplerYcbcrConversionCreateInfo, *pSamplerYcbcrConversionCreateInfo)) {
            return true;
        }
    }

    return false;
}


VkResult VulkanSamplerYcbcrConversion::CreateVulkanSampler(const VulkanDeviceContext* vkDevCtx,
                                                           const VkSamplerCreateInfo* pSamplerCreateInfo,
                                                           const VkSamplerYcbcrConversionCreateInfo* pSamplerYcbcrConversionCreateInfo,
                                                           bool conversionOptional)
{
    m_vkDevCtx = vkDevCtx;
    VkResult result = VK_SUCCESS;

    DestroyVulkanSampler();

    const VkSamplerCreateInfo defaultSamplerInfo = {
            VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, NULL, 0, VK_FILTER_LINEAR,  VK_FILTER_LINEAR,  VK_SAMPLER_MIPMAP_MODE_NEAREST,
            VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            // mipLodBias  anisotropyEnable  maxAnisotropy  compareEnable      compareOp         minLod  maxLod          borderColor                   unnormalizedCoordinates
                 0.0,          false,            0.00,         false,       VK_COMPARE_OP_NEVER,   0.0,   16.0,    VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE,        false };

    if (pSamplerCreateInfo) {
        memcpy(&m_samplerInfo, pSamplerCreateInfo, sizeof(m_samplerInfo));
    } else {
        memcpy(&m_samplerInfo, &defaultSamplerInfo, sizeof(defaultSamplerInfo));
    }
    m_samplerInfo.pNext = 0;

    VkSamplerYcbcrConversionInfo* pSamplerColorConversion = NULL;
    VkSamplerYcbcrConversionInfo samplerColorConversion = VkSamplerYcbcrConversionInfo();
    VkFormatFeatureFlags formatFeatures = 0;
    VkFilter chromaFilter = VK_FILTER_LINEAR;
    const VkMpFormatInfo* mpInfo = pSamplerYcbcrConversionCreateInfo ? YcbcrVkFormatInfo(pSamplerYcbcrConversionCreateInfo->format) : nullptr;
    if (mpInfo) {
        if (conversionOptional &&
                !IsConversionSupported(vkDevCtx, pSamplerYcbcrConversionCreateInfo->format)) {
            m_samplerYcbcrConversionCreateInfo = *pSamplerYcbcrConversionCreateInfo;
            return VK_SUCCESS;
        }

        result = CreateConversion(vkDevCtx, *pSamplerYcbcrConversionCreateInfo);
        if (result != VK_SUCCESS) {
            return result;
        }
        formatFeatures = m_formatFeatures;
        chromaFilter = m_adjustedChromaFilter;

        pSamplerColorConversion = &samplerColorConversion;
        pSamplerColorConversion->sType = VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO;
        pSamplerColorConversion->conversion = m_samplerYcbcrConversion;
    }

    VkSamplerCreateInfo samplerInfo = m_samplerInfo;
    samplerInfo.pNext = pSamplerColorConversion;
    // VUID-VkSamplerCreateInfo-minFilter-01645
    if (pSamplerColorConversion &&
            !(formatFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_YCBCR_CONVERSION_SEPARATE_RECONSTRUCTION_FILTER_BIT)) {
        samplerInfo.minFilter = chromaFilter;
        samplerInfo.magFilter = chromaFilter;
    }
    result = m_vkDevCtx->CreateSampler(*m_vkDevCtx, &samplerInfo, nullptr, &m_sampler);

    return result;
}

VkResult VulkanSamplerYcbcrConversion::CreateConversion(const VulkanDeviceContext* vkDevCtx,
                                                        const VkSamplerYcbcrConversionCreateInfo& createInfo)
{
    m_vkDevCtx = vkDevCtx;

    DestroyVulkanSampler();

    // Keep the caller's values in m_samplerYcbcrConversionCreateInfo for SamplerRequiresUpdate();
    // only the copy passed to Vulkan is adjusted to what the format supports.
    m_samplerYcbcrConversionCreateInfo = createInfo;
    VkSamplerYcbcrConversionCreateInfo conversionCreateInfo = createInfo;
    m_formatFeatures = GetConversionFormatFeatures(m_vkDevCtx, conversionCreateInfo.format);
    if (!HasChromaLocation(m_formatFeatures)) {
        return VK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    AdjustToFormatFeatures(conversionCreateInfo, m_formatFeatures);
    m_adjustedChromaFilter = conversionCreateInfo.chromaFilter;

    return m_vkDevCtx->CreateSamplerYcbcrConversion(*m_vkDevCtx, &conversionCreateInfo, NULL, &m_samplerYcbcrConversion);
}

VkSamplerYcbcrConversionCreateInfo VulkanSamplerYcbcrConversion::MakeCreateInfo(const VulkanDeviceContext* vkDevCtx,
                                                                              VkFormat format,
                                                                              VkSamplerYcbcrModelConversion ycbcrModel,
                                                                              VkSamplerYcbcrRange ycbcrRange,
                                                                              VkChromaLocation xChromaOffset,
                                                                              VkChromaLocation yChromaOffset,
                                                                              VkFilter chromaFilter,
                                                                              VkBool32 forceExplicitReconstruction)
{
    VkSamplerYcbcrConversionCreateInfo createInfo = {
        VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_CREATE_INFO,
        nullptr,
        format,
        ycbcrModel,
        ycbcrRange,
        { VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY, VK_COMPONENT_SWIZZLE_IDENTITY,
          VK_COMPONENT_SWIZZLE_IDENTITY },
        xChromaOffset,
        yChromaOffset,
        chromaFilter,
        forceExplicitReconstruction
    };
    AdjustToFormatFeatures(createInfo, GetConversionFormatFeatures(vkDevCtx, format));
    return createInfo;
}

bool VulkanSamplerYcbcrConversion::IsConversionSupported(const VulkanDeviceContext* vkDevCtx, VkFormat format)
{
    return HasChromaLocation(GetConversionFormatFeatures(vkDevCtx, format));
}

VkFormatFeatureFlags VulkanSamplerYcbcrConversion::GetConversionFormatFeatures(const VulkanDeviceContext* vkDevCtx,
                                                                               VkFormat format)
{
    VkFormatProperties formatProperties = {};
    vkDevCtx->GetPhysicalDeviceFormatProperties(vkDevCtx->getPhysicalDevice(), format, &formatProperties);
    // Images sampled through this conversion are VK_IMAGE_TILING_OPTIMAL.
    return formatProperties.optimalTilingFeatures;
}

// VUID-VkSamplerYcbcrConversionCreateInfo-xChromaOffset-01651/01652, -chromaFilter-01657 and
// -forceExplicitReconstruction-01656
void VulkanSamplerYcbcrConversion::AdjustToFormatFeatures(VkSamplerYcbcrConversionCreateInfo& createInfo,
                                                          VkFormatFeatureFlags formatFeatures)
{
    const VkChromaLocation supportedLocation = (formatFeatures & VK_FORMAT_FEATURE_MIDPOINT_CHROMA_SAMPLES_BIT) ?
            VK_CHROMA_LOCATION_MIDPOINT : VK_CHROMA_LOCATION_COSITED_EVEN;
    auto isSupported = [formatFeatures](VkChromaLocation location) {
        return (location == VK_CHROMA_LOCATION_MIDPOINT) ?
                ((formatFeatures & VK_FORMAT_FEATURE_MIDPOINT_CHROMA_SAMPLES_BIT) != 0) :
                ((formatFeatures & VK_FORMAT_FEATURE_COSITED_CHROMA_SAMPLES_BIT) != 0);
    };
    if (!isSupported(createInfo.xChromaOffset)) {
        createInfo.xChromaOffset = supportedLocation;
    }
    if (!isSupported(createInfo.yChromaOffset)) {
        createInfo.yChromaOffset = supportedLocation;
    }

    if ((createInfo.chromaFilter == VK_FILTER_LINEAR) &&
            !(formatFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_YCBCR_CONVERSION_LINEAR_FILTER_BIT)) {
        createInfo.chromaFilter = VK_FILTER_NEAREST;
    }

    if (createInfo.forceExplicitReconstruction &&
            !(formatFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_YCBCR_CONVERSION_CHROMA_RECONSTRUCTION_EXPLICIT_FORCEABLE_BIT)) {
        createInfo.forceExplicitReconstruction = VK_FALSE;
    }
}
