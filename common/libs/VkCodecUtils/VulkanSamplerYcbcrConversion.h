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

#ifndef _VULKANSAMPLERYCBCRCONVERSION_H_
#define _VULKANSAMPLERYCBCRCONVERSION_H_

#include <vulkan_interfaces.h>
#include "VkCodecUtils/VulkanDeviceContext.h"
#include "VkCodecUtils/VulkanSamplerYcbcrConversion.h"

class VulkanSamplerYcbcrConversion {

public:

    VulkanSamplerYcbcrConversion ()
        : m_vkDevCtx(),
          m_samplerInfo(),
          m_samplerYcbcrConversionCreateInfo(),
          m_samplerYcbcrConversion(),
          m_sampler(),
          m_formatFeatures(0),
          m_adjustedChromaFilter(VK_FILTER_LINEAR)
    {

    }

    ~VulkanSamplerYcbcrConversion () {
        DestroyVulkanSampler();
    }

    void DestroyVulkanSampler() {
        if (m_sampler) {
            m_vkDevCtx->DestroySampler(*m_vkDevCtx, m_sampler, nullptr);
        }
        m_sampler = VkSampler();

        if(m_samplerYcbcrConversion) {
            m_vkDevCtx->DestroySamplerYcbcrConversion(*m_vkDevCtx, m_samplerYcbcrConversion, NULL);
        }

        m_samplerYcbcrConversion = VkSamplerYcbcrConversion(0);
    }

    // With conversionOptional, a format that IsConversionSupported() rejects gets neither a
    // conversion nor a sampler (GetSampler() returns VK_NULL_HANDLE), but the create infos are
    // still recorded.
    VkResult CreateVulkanSampler(const VulkanDeviceContext* vkDevCtx,
                                 const VkSamplerCreateInfo* pSamplerCreateInfo,
                                 const VkSamplerYcbcrConversionCreateInfo* pSamplerYcbcrConversionCreateInfo,
                                 bool conversionOptional = false);

    // Creates only the VkSamplerYcbcrConversion, e.g. for VkImageViewCreateInfo::pNext.
    VkResult CreateConversion(const VulkanDeviceContext* vkDevCtx,
                              const VkSamplerYcbcrConversionCreateInfo& createInfo);

    // False when the format supports neither chroma location (VUID-VkSamplerYcbcrConversionCreateInfo-format-01650),
    // e.g. P010 on ANV, which exposes it for video only.
    static bool IsConversionSupported(const VulkanDeviceContext* vkDevCtx, VkFormat format);

    // Identity swizzle and the requested chroma location, filter and explicit reconstruction
    // (MIDPOINT, LINEAR and VK_FALSE when the caller has no preference), adjusted to what the
    // format supports.
    static VkSamplerYcbcrConversionCreateInfo MakeCreateInfo(const VulkanDeviceContext* vkDevCtx,
                                                             VkFormat format,
                                                             VkSamplerYcbcrModelConversion ycbcrModel,
                                                             VkSamplerYcbcrRange ycbcrRange,
                                                             VkChromaLocation xChromaOffset = VK_CHROMA_LOCATION_MIDPOINT,
                                                             VkChromaLocation yChromaOffset = VK_CHROMA_LOCATION_MIDPOINT,
                                                             VkFilter chromaFilter = VK_FILTER_LINEAR,
                                                             VkBool32 forceExplicitReconstruction = VK_FALSE);

    VkSampler GetSampler() const {
      return m_sampler;
    }

    VkSamplerYcbcrConversion GetSamplerYcbcrConversion() const {
        return m_samplerYcbcrConversion;
    }

    const VkSamplerYcbcrConversionCreateInfo& GetSamplerYcbcrConversionCreateInfo() const
    {
        return m_samplerYcbcrConversionCreateInfo;
    }

    uint32_t GetCombinedImageSamplerDescriptorCount() const
    {
        VkSamplerYcbcrConversionImageFormatProperties samplerYcbcrConversionImageFormatProperties =
                                                    { VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_IMAGE_FORMAT_PROPERTIES };

        VkImageFormatProperties2 imageFormatProperties = { VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2,
                                                           &samplerYcbcrConversionImageFormatProperties };

        const VkPhysicalDeviceImageFormatInfo2 imageFormatInfo =
                VkPhysicalDeviceImageFormatInfo2 { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, nullptr,
                                                   m_samplerYcbcrConversionCreateInfo.format,
                                                   VK_IMAGE_TYPE_2D,
                                                   VK_IMAGE_TILING_OPTIMAL,
                                                   VK_IMAGE_USAGE_SAMPLED_BIT,
                                                   0 };

        VkResult result = m_vkDevCtx->GetPhysicalDeviceImageFormatProperties2(m_vkDevCtx->getPhysicalDevice(),
                                                                              &imageFormatInfo,
                                                                              &imageFormatProperties);
        if (result != VK_SUCCESS) {
            assert(!"ERROR: vkGetPhysicalDeviceImageFormatProperties2!");
        }

        return samplerYcbcrConversionImageFormatProperties.combinedImageSamplerDescriptorCount;
    }

    // sampler requires update if the function were to return true.
    bool SamplerRequiresUpdate(const VkSamplerCreateInfo* pSamplerCreateInfo,
            const VkSamplerYcbcrConversionCreateInfo* pSamplerYcbcrConversionCreateInfo) const;

private:
    static VkFormatFeatureFlags GetConversionFormatFeatures(const VulkanDeviceContext* vkDevCtx,
                                                            VkFormat format);
    static void AdjustToFormatFeatures(VkSamplerYcbcrConversionCreateInfo& createInfo,
                                       VkFormatFeatureFlags formatFeatures);

    const VulkanDeviceContext*         m_vkDevCtx;
    VkSamplerCreateInfo                m_samplerInfo;
    VkSamplerYcbcrConversionCreateInfo m_samplerYcbcrConversionCreateInfo;
    VkSamplerYcbcrConversion           m_samplerYcbcrConversion;
    VkSampler                          m_sampler;
    VkFormatFeatureFlags               m_formatFeatures;
    VkFilter                           m_adjustedChromaFilter;
};

#endif /* _VULKANSAMPLERYCBCRCONVERSION_H_ */
