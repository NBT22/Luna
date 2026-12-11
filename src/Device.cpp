//
// Created by NBT22 on 2/13/25.
//

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <luna/luna.h>
#include <luna/lunaDevice.h>
#include <luna/lunaTypes.h>
#include <stdexcept>
#include <vector>
#include <vk_mem_alloc.h>
#include <volk.h>
#include <vulkan/utility/vk_safe_struct.hpp>
#include <vulkan/utility/vk_safe_struct_utils.hpp>
#include <vulkan/utility/vk_struct_helper.hpp>
#include <vulkan/vulkan_core.h>
#include "Device.hpp"
#include "helpers/Features.hpp"
#include "helpers/Handle.hpp"
#include "Instance.hpp"
#include "Luna.hpp"

namespace luna
{
Device::Device(const LunaDeviceCreationInfo &creationInfo)
{
    assert(isDestroyed_);
    uint32_t deviceCount = 0;
    CHECK_RESULT_THROW(vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr));
    if (deviceCount == 0)
    {
        throw std::runtime_error("Failed to find any GPUs with Vulkan support!");
    }

    std::vector<const char *> extensions{};
    extensions.reserve(creationInfo.requiredExtensionCount + 1);
    for (uint32_t i = 0; i < creationInfo.requiredExtensionCount; i++)
    {
        extensions.emplace_back(creationInfo.requiredExtensionNames[i]);
    }
    extensions.emplace_back(VK_KHR_SYNCHRONIZATION_2_EXTENSION_NAME);
    std::vector<const char *> optionalExtensions{};
    optionalExtensions.reserve(creationInfo.optionalExtensionCount);
    for (uint32_t i = 0; i < creationInfo.optionalExtensionCount; i++)
    {
        optionalExtensions.emplace_back(creationInfo.optionalExtensionNames[i]);
    }

    std::vector<VkPhysicalDevice> physicalDevices(deviceCount);
    CHECK_RESULT_THROW(vkEnumeratePhysicalDevices(instance, &deviceCount, physicalDevices.data()));
    const vku::safe_VkPhysicalDeviceFeatures2 requiredFeatures{&creationInfo.requiredFeatures};
    for (const VkPhysicalDevice physicalDevice: physicalDevices)
    {
        uint32_t extensionPropertyCount{};
        CHECK_RESULT_THROW(vkEnumerateDeviceExtensionProperties(physicalDevice,
                                                                nullptr,
                                                                &extensionPropertyCount,
                                                                nullptr));
        std::vector<VkExtensionProperties> extensionProperties(extensionPropertyCount);
        CHECK_RESULT_THROW(vkEnumerateDeviceExtensionProperties(physicalDevice,
                                                                nullptr,
                                                                &extensionPropertyCount,
                                                                extensionProperties.data()));

        bool extensionsSupported = true;
        for (const std::string_view extension: extensions)
        {
            bool found = false;
            for (const VkExtensionProperties &extensionProperty: extensionProperties)
            {
                if (extension == extensionProperty.extensionName)
                {
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                extensionsSupported = false;
                break;
            }
        }
        if (!extensionsSupported)
        {
            continue;
        }

        vku::safe_VkPhysicalDeviceFeatures2 supportedFeatures{&creationInfo.requiredFeatures};
        vkGetPhysicalDeviceFeatures2(physicalDevice, supportedFeatures.ptr());
        // checkUsability can throw an error, but it will be caught by the function calling this constructor
        if (!helpers::checkFeatureSupport(requiredFeatures, supportedFeatures) ||
            !checkUsability_(physicalDevice, creationInfo.surface))
        {
            continue;
        }
        physicalDevice_ = physicalDevice;
        if (creationInfo.physicalDevicePreferenceDefinition != nullptr &&
            properties_.deviceType == creationInfo.physicalDevicePreferenceDefinition->preferredDeviceType)
        {
            break;
        }
    }
    if (physicalDevice_ == VK_NULL_HANDLE)
    {
        throw std::runtime_error("Failed to find a suitable GPU for Vulkan!");
    }

    std::vector<float> priorities;
    std::vector<VkDeviceQueueCreateInfo> queueCreateInfos;
    CHECK_RESULT_THROW(initQueueFamilies_(physicalDevice_, creationInfo.surface, priorities, queueCreateInfos));
    for (float &priority: priorities)
    {
        priority = 1.0f;
    }
    for (VkDeviceQueueCreateInfo &createInfo: queueCreateInfos)
    {
        createInfo.pQueuePriorities = priorities.data();
    }

    uint32_t extensionPropertyCount{};
    CHECK_RESULT_THROW(vkEnumerateDeviceExtensionProperties(physicalDevice_,
                                                            nullptr,
                                                            &extensionPropertyCount,
                                                            nullptr));
    std::vector<VkExtensionProperties> extensionProperties(extensionPropertyCount);
    CHECK_RESULT_THROW(vkEnumerateDeviceExtensionProperties(physicalDevice_,
                                                            nullptr,
                                                            &extensionPropertyCount,
                                                            extensionProperties.data()));

    for (const char *extension: optionalExtensions)
    {
        for (const VkExtensionProperties &extensionProperty: extensionProperties)
        {
            if (std::string{extension} == extensionProperty.extensionName)
            {
                extensions.emplace_back(extension);
                break;
            }
        }
    }

    if (creationInfo.optionalFeatures != nullptr)
    {
        const vku::safe_VkPhysicalDeviceFeatures2 optionalFeatures{creationInfo.optionalFeatures};
        vku::safe_VkPhysicalDeviceFeatures2 supportedFeatures{creationInfo.optionalFeatures};
        vkGetPhysicalDeviceFeatures2(physicalDevice_, supportedFeatures.ptr());
        vku::safe_VkPhysicalDeviceFeatures2 supportedOptionalFeatures =
                helpers::getSupportedOptionalFeatures(optionalFeatures, supportedFeatures);
        enabledFeatures_ = helpers::combineFeatures(requiredFeatures, supportedOptionalFeatures);
    } else
    {
        enabledFeatures_ = requiredFeatures;
    }

    vku::RemoveFromPnext(enabledFeatures_, VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES_KHR);
    static constexpr VkPhysicalDeviceSynchronization2FeaturesKHR SYNCHRONIZATION2_FEATURES = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES_KHR,
        .synchronization2 = VK_TRUE,
    };
    vku::AddToPnext(enabledFeatures_, SYNCHRONIZATION2_FEATURES);

    const VkDeviceCreateInfo createInfo = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = enabledFeatures_.pNext,
        .queueCreateInfoCount = static_cast<uint32_t>(queueCreateInfos.size()),
        .pQueueCreateInfos = queueCreateInfos.data(),
        .enabledExtensionCount = static_cast<uint32_t>(extensions.size()),
        .ppEnabledExtensionNames = extensions.data(),
        .pEnabledFeatures = &enabledFeatures_.features,
    };
    CHECK_RESULT_THROW(vkCreateDevice(physicalDevice_, &createInfo, nullptr, &logicalDevice_));
    volkLoadDevice(logicalDevice_);

    const VmaVulkanFunctions vmaVulkanFunctions = {
        .vkGetInstanceProcAddr = vkGetInstanceProcAddr,
        .vkGetDeviceProcAddr = vkGetDeviceProcAddr,
        .vkGetPhysicalDeviceProperties = vkGetPhysicalDeviceProperties,
        .vkGetPhysicalDeviceMemoryProperties = vkGetPhysicalDeviceMemoryProperties,
        .vkAllocateMemory = vkAllocateMemory,
        .vkFreeMemory = vkFreeMemory,
        .vkMapMemory = vkMapMemory,
        .vkUnmapMemory = vkUnmapMemory,
        .vkFlushMappedMemoryRanges = vkFlushMappedMemoryRanges,
        .vkInvalidateMappedMemoryRanges = vkInvalidateMappedMemoryRanges,
        .vkBindBufferMemory = vkBindBufferMemory,
        .vkBindImageMemory = vkBindImageMemory,
        .vkGetBufferMemoryRequirements = vkGetBufferMemoryRequirements,
        .vkGetImageMemoryRequirements = vkGetImageMemoryRequirements,
        .vkCreateBuffer = vkCreateBuffer,
        .vkDestroyBuffer = vkDestroyBuffer,
        .vkCreateImage = vkCreateImage,
        .vkDestroyImage = vkDestroyImage,
        .vkCmdCopyBuffer = vkCmdCopyBuffer,
        .vkGetBufferMemoryRequirements2KHR = vkGetBufferMemoryRequirements2KHR,
        .vkGetImageMemoryRequirements2KHR = vkGetImageMemoryRequirements2KHR,
        .vkBindBufferMemory2KHR = vkBindBufferMemory2KHR,
        .vkBindImageMemory2KHR = vkBindImageMemory2KHR,
        .vkGetPhysicalDeviceMemoryProperties2KHR = vkGetPhysicalDeviceMemoryProperties2KHR,
        .vkGetDeviceBufferMemoryRequirements = vkGetDeviceBufferMemoryRequirements,
        .vkGetDeviceImageMemoryRequirements = vkGetDeviceImageMemoryRequirements,
        // .vkGetMemoryWin32HandleKHR = vkGetMemoryWin32HandleKHR,
    };
    const VmaAllocatorCreateInfo allocationCreateInfo = {
        .flags = VMA_ALLOCATOR_CREATE_EXTERNALLY_SYNCHRONIZED_BIT | VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT,
        .physicalDevice = physicalDevice_,
        .device = logicalDevice_,
        .pVulkanFunctions = &vmaVulkanFunctions,
        .instance = instance,
        .vulkanApiVersion = apiVersion,
    };
    CHECK_RESULT_THROW(vmaCreateAllocator(&allocationCreateInfo, &allocator_));

    stagingBuffer_ = &bufferPools_.emplace_back(LUNA_MEMORY_TYPE_HOST_VISIBLE, 0, &allocator_);

    for (const char *extension: extensions)
    {
        enabledExtensions_.insert(extension);
    }

    isDestroyed_ = false;
}

void Device::destroy()
{
    if (isDestroyed_)
    {
        return;
    }

    for (const VkSampler sampler: samplers_)
    {
        vkDestroySampler(logicalDevice_, sampler, nullptr);
    }
    samplers_.clear();
    for (Image &image: images_)
    {
        image.destroy(logicalDevice_, allocator_);
    }
    images_.clear();

    for (GraphicsPipeline &pipeline: graphicsPipelines_)
    {
        pipeline.destroy(logicalDevice_);
    }
    graphicsPipelines_.clear();
    for (RenderPass &renderPass: renderPasses_)
    {
        renderPass.destroy(logicalDevice_, allocator_);
    }
    renderPasses_.clear();

    for (ComputePipeline &pipeline: computePipelines_)
    {
        pipeline.destroy(logicalDevice_);
    }
    computePipelines_.clear();

    for (const VkDescriptorPool descriptorPool: descriptorPools_)
    {
        vkDestroyDescriptorPool(logicalDevice_, descriptorPool, nullptr);
    }
    descriptorPools_.clear();
    for (DescriptorSetLayout &descriptorSetLayout: descriptorSetLayouts_)
    {
        descriptorSetLayout.destroy(logicalDevice_);
    }
    descriptorSetLayouts_.clear();
    descriptorSetIndices_.clear();
    descriptorSets_.clear();

    bufferPools_.clear();

    for (Shader &shader: shaders_)
    {
        shader.destroy(logicalDevice_);
    }
    shaders_.clear();

    for (CommandPool &commandPool: commandPools_)
    {
        commandPool.destroy(logicalDevice_);
    }
    commandPools_.clear();
    for (Semaphore &semaphore: semaphores_)
    {
        semaphore.destroy(logicalDevice_);
    }
    semaphores_.clear();
    vmaDestroyAllocator(allocator_);
    vkDestroyDevice(logicalDevice_, nullptr);

    queueFamilies_.clear();
    queueFamilies_.shrink_to_fit();
    isDestroyed_ = true;
}

VkResult Device::createCommandPool(const LunaCommandPoolCreationInfo &creationInfo, LunaCommandPool *commandPool)
{
    TRY_CATCH_RESULT(commandPools_.emplace_back(logicalDevice_, creationInfo));
    if (commandPool != nullptr)
    {
        *commandPool = helpers::toHandle(&commandPools_.back());
    }
    return VK_SUCCESS;
}

VkResult Device::createShader(const LunaShaderSpirvCreationInfo &creationInfo, LunaShader *shader)
{
    TRY_CATCH_RESULT(shaders_.emplace_back(logicalDevice_, creationInfo));
    if (shader != nullptr)
    {
        *shader = helpers::toHandle(&shaders_.back());
    }
    return VK_SUCCESS;
}
VkResult Device::createShader(const LunaShaderGlslSource &source, LunaShader *shader)
{
    TRY_CATCH_RESULT(shaders_.emplace_back(source));
    if (shader != nullptr)
    {
        *shader = helpers::toHandle(&shaders_.back());
    }
    return VK_SUCCESS;
}
VkResult Device::createShader(const LunaShaderGlslSource &source,
                              const LunaShaderGlslCompileInfo &compileInfo,
                              LunaShader *shader)
{
    TRY_CATCH_RESULT(shaders_.emplace_back(logicalDevice_, source, compileInfo));
    if (shader != nullptr)
    {
        *shader = helpers::toHandle(&shaders_.back());
    }
    return VK_SUCCESS;
}
VkResult Device::createRenderPass(const LunaRenderPassCreationInfo &creationInfo, LunaRenderPass *renderPass)
{
    TRY_CATCH_RESULT(renderPasses_.emplace_back(logicalDevice_, allocator_, creationInfo));
    if (renderPass != nullptr)
    {
        *renderPass = helpers::toHandle(&renderPasses_.back());
    }
    return VK_SUCCESS;
}
VkResult Device::createRenderPass(const LunaRenderPassCreationInfo2 &creationInfo, LunaRenderPass *renderPass)
{
    TRY_CATCH_RESULT(renderPasses_.emplace_back(logicalDevice_, allocator_, creationInfo));
    if (renderPass != nullptr)
    {
        *renderPass = helpers::toHandle(&renderPasses_.back());
    }
    return VK_SUCCESS;
}
VkResult Device::createDescriptorSetLayout(const LunaDescriptorSetLayoutCreationInfo &creationInfo,
                                           LunaDescriptorSetLayout *descriptorSetLayout)
{
    TRY_CATCH_RESULT(descriptorSetLayouts_.emplace_back(logicalDevice_, creationInfo));
    if (descriptorSetLayout != nullptr)
    {
        *descriptorSetLayout = helpers::toHandle(&descriptorSetLayouts_.back());
    }
    return VK_SUCCESS;
}
VkResult Device::createDescriptorPool(const LunaDescriptorPoolCreationInfo &creationInfo,
                                      LunaDescriptorPool *descriptorPool)
{
    VkDescriptorPool &vkDescriptorPool = descriptorPools_.emplace_back();
    const VkDescriptorPoolCreateInfo createInfo = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .flags = creationInfo.flags,
        .maxSets = creationInfo.maxSets,
        .poolSizeCount = creationInfo.poolSizeCount,
        .pPoolSizes = creationInfo.poolSizes,
    };
    CHECK_RESULT_RETURN(vkCreateDescriptorPool(logicalDevice_, &createInfo, nullptr, &vkDescriptorPool));
    if (descriptorPool != nullptr)
    {
        *descriptorPool = helpers::toHandle(vkDescriptorPool);
    }
    return VK_SUCCESS;
}
VkResult Device::allocateDescriptorSets(const LunaDescriptorSetAllocationInfo &allocationInfo,
                                        LunaDescriptorSet **descriptorSets)
{
    if (allocationInfo.setLayoutCount != 0)
    {
        assert(allocationInfo.setLayouts);
        const VkDescriptorPool *pool = helpers::fromHandle<VkDescriptorPool>(allocationInfo.descriptorPool);
        for (uint32_t i = 0; i < allocationInfo.setLayoutCount; i++)
        {
            const DescriptorSetLayout *layout = helpers::fromHandle<DescriptorSetLayout>(allocationInfo.setLayouts[i]);
            const VkDescriptorSetLayout vkLayout = *layout;

            VkDescriptorSet *descriptorSet = &descriptorSets_.emplace_back();
            const VkDescriptorSetAllocateInfo allocateInfo = {
                .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
                .descriptorPool = *pool,
                .descriptorSetCount = 1,
                .pSetLayouts = &vkLayout,
            };
            CHECK_RESULT_RETURN(vkAllocateDescriptorSets(logicalDevice_, &allocateInfo, descriptorSet));
            descriptorSetIndices_.emplace_back(pool, layout, descriptorSet);
            *descriptorSets[i] = helpers::toHandle(&descriptorSetIndices_.back());
        }
    }
    return VK_SUCCESS;
}
VkResult Device::createGraphicsPipeline(const LunaGraphicsPipelineCreationInfo &creationInfo,
                                        LunaGraphicsPipeline *pipeline,
                                        const VkRenderPass renderPass,
                                        const uint32_t subpassIndex)
{
    TRY_CATCH_RESULT(graphicsPipelines_.emplace_back(logicalDevice_, creationInfo, renderPass, subpassIndex));
    if (pipeline != nullptr)
    {
        *pipeline = helpers::toHandle(&graphicsPipelines_.back());
    }
    return VK_SUCCESS;
}
VkResult Device::createComputePipeline(const VkDevice device,
                                       const LunaComputePipelineCreationInfo &creationInfo,
                                       LunaComputePipeline *pipeline)
{
    TRY_CATCH_RESULT(computePipelines_.emplace_back(device, creationInfo));
    if (pipeline != nullptr)
    {
        *pipeline = helpers::toHandle(&computePipelines_.back());
    }
    return VK_SUCCESS;
}
VkResult Device::createBufferRegion(const LunaBufferCreationInfo &creationInfo, LunaBuffer *&outBuffer)
{
    for (BufferPool &pool: bufferPools_)
    {
        if (!pool.compatible(creationInfo))
        {
            continue;
        }
        const LunaBuffer lunaBuffer = pool.createRegion(creationInfo);
        if (outBuffer != nullptr)
        {
            *outBuffer = lunaBuffer;
        }
        return VK_SUCCESS;
    }

    TRY_CATCH_RESULT(bufferPools_.emplace_back(creationInfo.memoryType,
                                               creationInfo.additionalUsageFlags,
                                               &allocator_));
    const LunaBuffer lunaBuffer = bufferPools_.back().createRegion(creationInfo);
    if (outBuffer != nullptr)
    {
        *outBuffer = lunaBuffer;
    }
    return VK_SUCCESS;
}
VkResult Device::createSampler(const LunaSamplerCreationInfo &creationInfo, LunaSampler *sampler)
{
    VkSampler &vkSampler = samplers_.emplace_back();
    const VkSamplerCreateInfo createInfo = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .flags = creationInfo.flags,
        .magFilter = creationInfo.magFilter,
        .minFilter = creationInfo.minFilter,
        .mipmapMode = creationInfo.mipmapMode,
        .addressModeU = creationInfo.addressModeU,
        .addressModeV = creationInfo.addressModeV,
        .addressModeW = creationInfo.addressModeW,
        .mipLodBias = creationInfo.mipmapLodBias,
        .anisotropyEnable = static_cast<VkBool32>(creationInfo.anisotropyEnable),
        .maxAnisotropy = creationInfo.maxAnisotropy,
        .compareEnable = static_cast<VkBool32>(creationInfo.compareEnable),
        .compareOp = creationInfo.compareOp,
        .minLod = creationInfo.minLod,
        .maxLod = creationInfo.maxLod,
        .borderColor = creationInfo.borderColor,
        .unnormalizedCoordinates = static_cast<VkBool32>(creationInfo.unnormalizedCoordinates),
    };
    CHECK_RESULT_RETURN(vkCreateSampler(logicalDevice_, &createInfo, nullptr, &vkSampler));
    if (sampler != nullptr)
    {
        *sampler = helpers::toHandle(&vkSampler);
    }
    return VK_SUCCESS;
}
VkResult Device::createImage(CommandBuffer &commandBuffer,
                             const LunaImageCreationInfo &creationInfo,
                             const uint32_t depth,
                             const uint32_t arrayLayers,
                             const VkImageViewType viewType,
                             LunaImage *image)
{
    assert(creationInfo.queueFamilyIndexCount != 0);
    TRY_CATCH_RESULT(images_.emplace_back(*this, commandBuffer, creationInfo, depth, arrayLayers, viewType));
    if (creationInfo.writeInfo.descriptorSet != LUNA_NULL_HANDLE)
    {
        images_.back().updateDescriptorBinding(logicalDevice_,
                                               creationInfo.writeInfo.descriptorSet,
                                               creationInfo.writeInfo.descriptorLayoutBindingName,
                                               creationInfo.writeInfo.descriptorArrayElement);
    }

    if (image != nullptr)
    {
        *image = helpers::toHandle(&images_.back());
    }
    return VK_SUCCESS;
}
VkResult Device::createSemaphore(const LunaSemaphoreCreationInfo &creationInfo, LunaSemaphore *semaphore)
{
    const VkSemaphoreTypeCreateInfo typeCreateInfo = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType = creationInfo.type,
        .initialValue = creationInfo.initialValue,
    };
    const VkSemaphoreCreateInfo createInfo = {
        .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
        .pNext = &typeCreateInfo,
    };
    TRY_CATCH_RESULT(semaphores_.emplace_back(logicalDevice_, createInfo));
    if (semaphore != nullptr)
    {
        *semaphore = helpers::toHandle(&semaphores_.back());
    }
    return VK_SUCCESS;
}

void Device::destroyShader(const LunaShader &shader)
{
    if (shader == LUNA_NULL_HANDLE)
    {
        return;
    }
    Shader &shaderObject = *helpers::fromHandle<Shader>(shader);
    shaderObject.destroy(logicalDevice_);
    std::erase_if(shaders_, [&shaderObject](const Shader &shader) -> bool { return &shader == &shaderObject; });
}
void Device::destroySampler(const LunaSampler &sampler)
{
    if (sampler == LUNA_NULL_HANDLE)
    {
        return;
    }
    const VkSampler vkSampler = *helpers::fromHandle<VkSampler>(sampler);
    std::erase(samplers_, vkSampler);
    vkDestroySampler(logicalDevice_, vkSampler, nullptr);
}
void Device::destroyImage(const LunaImage &image)
{
    if (image == LUNA_NULL_HANDLE)
    {
        return;
    }
    Image &imageObject = *helpers::fromHandle<Image>(image);
    imageObject.destroy(logicalDevice_, allocator_);
    std::erase(images_, imageObject);
}
void Device::destroySemaphore(const LunaSemaphore &semaphore)
{
    if (semaphore == LUNA_NULL_HANDLE)
    {
        return;
    }
    Semaphore &semaphoreObject = *helpers::fromHandle<Semaphore>(semaphore);
    semaphoreObject.destroy(logicalDevice_);
    std::erase(semaphores_, semaphoreObject);
}
void Device::destroyGraphicsPipeline(const LunaGraphicsPipeline &graphicsPipeline)
{
    if (graphicsPipeline == LUNA_NULL_HANDLE)
    {
        return;
    }
    GraphicsPipeline &pipeline = *helpers::fromHandle<GraphicsPipeline>(graphicsPipeline);
    pipeline.destroy(logicalDevice_);
    std::erase_if(graphicsPipelines_, [&pipeline](const GraphicsPipeline &graphicsPipeline) -> bool {
        return &pipeline == &graphicsPipeline;
    });
}
void Device::destroyComputePipeline(const LunaComputePipeline &computePipeline)
{
    if (computePipeline == LUNA_NULL_HANDLE)
    {
        return;
    }
    ComputePipeline &pipeline = *helpers::fromHandle<ComputePipeline>(computePipeline);
    pipeline.destroy(logicalDevice_);
    std::erase_if(computePipelines_, [&pipeline](const ComputePipeline &computePiepline) -> bool {
        return &pipeline == &computePiepline;
    });
}

uint32_t Device::findQueueFamilyIndex(const LunaQueueFamilyProperties &requiredProperties) const
{
    for (uint32_t i = 0; i < queueFamilies_.size(); i++)
    {
        const LunaQueueFamilyProperties &properties = queueFamilies_.at(i);
        if (requiredProperties.presentationSupport && !properties.presentationSupport)
        {
            continue;
        }
        if ((properties.queueFamilyProperties.queueFlags & requiredProperties.queueFamilyProperties.queueFlags) !=
            requiredProperties.queueFamilyProperties.queueFlags)
        {
            continue;
        }
        if (properties.queueFamilyProperties.queueCount < requiredProperties.queueFamilyProperties.queueCount)
        {
            continue;
        }
        if (properties.queueFamilyProperties.timestampValidBits <
            requiredProperties.queueFamilyProperties.timestampValidBits)
        {
            continue;
        }
        const VkExtent3D minImageTransferGranularity = {
            .width = std::max(requiredProperties.queueFamilyProperties.minImageTransferGranularity.width, 1u),
            .height = std::max(requiredProperties.queueFamilyProperties.minImageTransferGranularity.height, 1u),
            .depth = std::max(requiredProperties.queueFamilyProperties.minImageTransferGranularity.depth, 1u),
        };
        if (minImageTransferGranularity.width < properties.queueFamilyProperties.minImageTransferGranularity.width)
        {
            continue;
        }
        if (minImageTransferGranularity.height < properties.queueFamilyProperties.minImageTransferGranularity.height)
        {
            continue;
        }
        if (minImageTransferGranularity.depth < properties.queueFamilyProperties.minImageTransferGranularity.depth)
        {
            continue;
        }
        return i;
    }
    return static_cast<uint32_t>(-1);
}
} // namespace luna

VkResult lunaCreateDevice(const LunaDeviceCreationInfo *creationInfo, LunaDevice *device)
{
    assert(creationInfo);
    assert(device);

    TRY_CATCH_RESULT(luna::devices.emplace_back(*creationInfo));
    luna::Device &deviceObject = luna::devices.back();
    *device = luna::helpers::toHandle(deviceObject);
    return VK_SUCCESS;
}

VkDevice lunaGetVkDevice(const LunaDevice device)
{
    assert(device != LUNA_NULL_HANDLE);
    return static_cast<VkDevice>(*luna::helpers::fromHandle<luna::Device>(device));
}

VkPhysicalDevice lunaGetPhysicalDevice(const LunaDevice device)
{
    assert(device != LUNA_NULL_HANDLE);
    return static_cast<VkPhysicalDevice>(*luna::helpers::fromHandle<luna::Device>(device));
}

VkResult lunaDeviceWaitIdle(const LunaDevice device)
{
    CHECK_RESULT_RETURN(vkDeviceWaitIdle(lunaGetVkDevice(device)));
    return VK_SUCCESS;
}

void lunaGetPhysicalDeviceProperties(const LunaDevice device, VkPhysicalDeviceProperties *properties)
{
    vkGetPhysicalDeviceProperties(lunaGetPhysicalDevice(device), properties);
}

void lunaGetPhysicalDeviceProperties2(const LunaDevice device, VkPhysicalDeviceProperties2 *properties)
{
    vkGetPhysicalDeviceProperties2(lunaGetPhysicalDevice(device), properties);
}

const LunaQueueFamilyProperties *lunaGetDeviceQueueFamilies(const LunaDevice device)
{
    assert(device != LUNA_NULL_HANDLE);
    return luna::helpers::fromHandle<luna::Device>(device)->queueFamilies();
}

uint32_t lunaGetDeviceQueueFamilyIndex(const LunaDevice device, const LunaQueueFamilyProperties *requiredProperties)
{
    assert(device != LUNA_NULL_HANDLE);
    assert(requiredProperties);
    return luna::helpers::fromHandle<luna::Device>(device)->findQueueFamilyIndex(*requiredProperties);
}

VkQueue lunaGetDeviceQueue(const LunaDevice device, const uint32_t queueFamilyIndex, const uint32_t queueIndex)
{
    assert(device != LUNA_NULL_HANDLE);
    VkQueue queue = VK_NULL_HANDLE;
    vkGetDeviceQueue(lunaGetVkDevice(device), queueFamilyIndex, queueIndex, &queue);
    return queue;
}

bool lunaDeviceIsExtensionEnabled(const LunaDevice device, const char *extension)
{
    assert(device != LUNA_NULL_HANDLE);
    return luna::helpers::fromHandle<luna::Device>(device)->isExtensionEnabled(extension);
}

bool lunaGetEnabledDeviceFeatures(const LunaDevice device, VkPhysicalDeviceFeatures2 *features)
{
    assert(device != LUNA_NULL_HANDLE);
    assert(features != nullptr);

    return luna::helpers::fromHandle<luna::Device>(device)->getEnabledFeatures(*features);
}
