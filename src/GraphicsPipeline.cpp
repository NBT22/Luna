//
// Created by NBT22 on 2/25/25.
//

#include <cassert>
#include <cstdint>
#include <luna/luna.h>
#include <luna/lunaTypes.h>
#include <stdexcept>
#include <vector>
#include <volk.h>
#include <vulkan/vulkan_core.h>
#include "helpers/Handle.hpp"
#include "helpers/Pipeline.hpp"
#include "Luna.hpp"

namespace luna
{
VkResult GraphicsPipeline::bind(const LunaDevice device,
                                const LunaCommandBuffer commandBuffer,
                                const LunaGraphicsPipeline pipeline,
                                const LunaGraphicsPipelineBindInfo *bindInfo)
{
    assert(device != LUNA_NULL_HANDLE);
    assert(commandBuffer != LUNA_NULL_HANDLE);
    CHECK_RESULT_RETURN(luna::helpers::fromHandle<luna::GraphicsPipeline>(pipeline)->bind(
            lunaGetVkDevice(device),
            *luna::helpers::fromHandle<luna::CommandBuffer>(commandBuffer),
            bindInfo == nullptr ? LunaGraphicsPipelineBindInfo{} : *bindInfo));
    assert(luna::helpers::fromHandle<luna::CommandBuffer>(commandBuffer)->isRecording()); // Internal state check
    return VK_SUCCESS;
}

GraphicsPipeline::GraphicsPipeline(const VkDevice device,
                                   const LunaGraphicsPipelineCreationInfo &creationInfo,
                                   const VkRenderPass renderPass,
                                   const uint32_t subpassIndex)
{
    assert(isDestroyed_);
    assert(!(creationInfo.shaderStageCount > 0 && // NOLINT(*-simplify-boolean-expr) In order to preserve clarity
             creationInfo.shaderStages == nullptr));

    CHECK_RESULT_THROW(helpers::createPipelineLayout(device,
                                                     creationInfo.layoutCreationInfo,
                                                     pushConstantsRanges_,
                                                     &layout_));

    std::vector<VkPipelineShaderStageCreateInfo> shaderStages;
    shaderStages.reserve(creationInfo.shaderStageCount);
    for (uint32_t i = 0; i < creationInfo.shaderStageCount; i++)
    {
        // I literally have an assert to ensure it isn't
        // ReSharper disable once CppDFANullDereference
        const LunaPipelineShaderStageCreationInfo &shaderStage = creationInfo.shaderStages[i];
        shaderStages.emplace_back(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                                  nullptr,
                                  shaderStage.flags,
                                  shaderStage.stage,
                                  helpers::fromHandle<ShaderModule>(shaderStage.module)->module(),
                                  shaderStage.entryPoint == nullptr ? "main" : shaderStage.entryPoint,
                                  shaderStage.specializationInfo);
    }

    const VkGraphicsPipelineCreateInfo pipelineCreateInfo = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .flags = creationInfo.flags,
        .stageCount = creationInfo.shaderStageCount,
        .pStages = shaderStages.data(),
        .pVertexInputState = creationInfo.vertexInputState,
        .pInputAssemblyState = creationInfo.inputAssemblyState,
        .pTessellationState = creationInfo.tessellationState,
        .pViewportState = creationInfo.viewportState,
        .pRasterizationState = creationInfo.rasterizationState,
        .pMultisampleState = creationInfo.multisampleState,
        .pDepthStencilState = creationInfo.depthStencilState,
        .pColorBlendState = creationInfo.colorBlendState,
        .pDynamicState = creationInfo.dynamicState,
        .layout = layout_,
        .renderPass = renderPass,
        .subpass = subpassIndex,
    };
    CHECK_RESULT_THROW(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineCreateInfo, nullptr, &pipeline_));

    isDestroyed_ = false;
}
void GraphicsPipeline::destroy(const VkDevice device)
{
    if (isDestroyed_)
    {
        return;
    }
    vkDestroyPipeline(device, pipeline_, nullptr);
    vkDestroyPipelineLayout(device, layout_, nullptr);

    pushConstantsRanges_.clear();
    pushConstantsRanges_.shrink_to_fit();
    isDestroyed_ = true;
}
VkResult GraphicsPipeline::pushConstants(const VkDevice device, CommandBuffer &commandBuffer) const
{
    if (pushConstantsRanges_.empty())
    {
        return VK_SUCCESS;
    }
    CHECK_RESULT_RETURN(commandBuffer.ensureIsRecording(device));
    uint32_t offset = 0;
    for (const LunaPushConstantsRange &pushConstantsRange: pushConstantsRanges_)
    {
        const void *pushConstantsData = static_cast<const uint8_t *>(pushConstantsRange.dataPointer) +
                                        pushConstantsRange.dataPointerOffset;
        vkCmdPushConstants(commandBuffer,
                           layout_,
                           pushConstantsRange.stageFlags,
                           offset,
                           pushConstantsRange.size,
                           pushConstantsData);
        offset += pushConstantsRange.size;
    }
    return VK_SUCCESS;
}
VkResult GraphicsPipeline::bind(const VkDevice device,
                                CommandBuffer &commandBuffer,
                                const LunaGraphicsPipelineBindInfo &bindInfo) const
{
    CHECK_RESULT_RETURN(commandBuffer.ensureIsRecording(device));
    for (uint32_t i = 0; i < bindInfo.dynamicStateCount; i++)
    {
        const LunaDynamicStateBindInfo &dynamicState = bindInfo.dynamicStates[i];
        switch (dynamicState.dynamicStateType)
        {
            case VK_DYNAMIC_STATE_VIEWPORT:
                vkCmdSetViewport(commandBuffer,
                                 dynamicState.bindInfo.viewportBindInfo->firstViewport,
                                 dynamicState.bindInfo.viewportBindInfo->viewportCount,
                                 dynamicState.bindInfo.viewportBindInfo->viewports);
                break;
            case VK_DYNAMIC_STATE_SCISSOR:
                vkCmdSetScissor(commandBuffer,
                                dynamicState.bindInfo.scissorBindInfo->firstScissor,
                                dynamicState.bindInfo.scissorBindInfo->scissorCount,
                                dynamicState.bindInfo.scissorBindInfo->scissors);
                break;
            default:
                throw std::runtime_error("Unhandled dynamic state type!");
        }
    }
    vkCmdBindPipeline(commandBuffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    if (bindInfo.descriptorSetBindInfo.descriptorSetCount > 0)
    {
        std::vector<VkDescriptorSet> descriptorSetsVector;
        descriptorSetsVector.reserve(bindInfo.descriptorSetBindInfo.descriptorSetCount);
        for (uint32_t i = 0; i < bindInfo.descriptorSetBindInfo.descriptorSetCount; i++)
        {
            descriptorSetsVector.emplace_back(
                    *helpers::fromHandle<DescriptorSetIndex>(bindInfo.descriptorSetBindInfo.descriptorSets[i])->set);
        }
        vkCmdBindDescriptorSets(commandBuffer,
                                VK_PIPELINE_BIND_POINT_GRAPHICS,
                                layout_,
                                bindInfo.descriptorSetBindInfo.firstSet,
                                bindInfo.descriptorSetBindInfo.descriptorSetCount,
                                descriptorSetsVector.data(),
                                bindInfo.descriptorSetBindInfo.dynamicOffsetCount,
                                bindInfo.descriptorSetBindInfo.dynamicOffsets);
    }
    return VK_SUCCESS;
}
} // namespace luna

VkResult lunaCreateGraphicsPipeline(const LunaDevice device,
                                    const LunaGraphicsPipelineCreationInfo *creationInfo,
                                    const LunaRenderPassSubpass subpass,
                                    LunaGraphicsPipeline *pipeline)
{
    assert(device != LUNA_NULL_HANDLE);
    assert(subpass != LUNA_NULL_HANDLE);
    assert(creationInfo);

    const luna::RenderPassSubpassIndex *subpassIndex = luna::helpers::fromHandle<luna::RenderPassSubpassIndex>(subpass);
    CHECK_RESULT_RETURN(
            luna::helpers::fromHandle<luna::Device>(device)->createGraphicsPipeline(*creationInfo,
                                                                                    pipeline,
                                                                                    *subpassIndex->renderPass,
                                                                                    subpassIndex->index));
    return VK_SUCCESS;
}
VkResult lunaCreateGraphicsPipelineWithVkRenderPass(const LunaDevice device,
                                                    const LunaGraphicsPipelineCreationInfo *creationInfo,
                                                    const VkRenderPass renderPass,
                                                    const uint32_t subpassIndex,
                                                    LunaGraphicsPipeline *pipeline)
{
    assert(device != LUNA_NULL_HANDLE);
    assert(creationInfo);

    CHECK_RESULT_RETURN(luna::helpers::fromHandle<luna::Device>(device)->createGraphicsPipeline(*creationInfo,
                                                                                                pipeline,
                                                                                                renderPass,
                                                                                                subpassIndex));
    return VK_SUCCESS;
}

void lunaDestroyGraphicsPipeline(const LunaDevice device, const LunaGraphicsPipeline pipeline)
{
    if (pipeline == LUNA_NULL_HANDLE)
    {
        return;
    }
    assert(device != LUNA_NULL_HANDLE);
    luna::helpers::fromHandle<luna::Device>(device)->destroyGraphicsPipeline(pipeline);
}

VkResult lunaBindDescriptorSets(const LunaDevice device,
                                const LunaCommandBuffer commandBuffer,
                                const LunaGraphicsPipeline pipeline,
                                const LunaDescriptorSetBindInfo *bindInfo)
{
    assert(device != LUNA_NULL_HANDLE);
    assert(commandBuffer != LUNA_NULL_HANDLE);

    luna::CommandBuffer &commandBufferObject = *luna::helpers::fromHandle<luna::CommandBuffer>(commandBuffer);
    CHECK_RESULT_RETURN(commandBufferObject.ensureIsRecording(lunaGetVkDevice(device)));

    std::vector<VkDescriptorSet> descriptorSets;
    descriptorSets.reserve(bindInfo->descriptorSetCount);
    for (uint32_t i = 0; i < bindInfo->descriptorSetCount; i++)
    {
        descriptorSets.emplace_back(
                *luna::helpers::fromHandle<luna::DescriptorSetIndex>(bindInfo->descriptorSets[i])->set);
    }
    vkCmdBindDescriptorSets(commandBufferObject,
                            VK_PIPELINE_BIND_POINT_GRAPHICS,
                            luna::helpers::fromHandle<luna::GraphicsPipeline>(pipeline)->layout(),
                            bindInfo->firstSet,
                            bindInfo->descriptorSetCount,
                            descriptorSets.data(),
                            bindInfo->dynamicOffsetCount,
                            bindInfo->dynamicOffsets);
    return VK_SUCCESS;
}

VkResult lunaPushConstants(const LunaDevice device,
                           const LunaCommandBuffer commandBuffer,
                           const LunaGraphicsPipeline pipeline)
{
    assert(device != LUNA_NULL_HANDLE);
    assert(commandBuffer != LUNA_NULL_HANDLE);

    return luna::helpers::fromHandle<luna::GraphicsPipeline>(pipeline)->pushConstants(
            lunaGetVkDevice(device),
            *luna::helpers::fromHandle<luna::CommandBuffer>(commandBuffer));
}
