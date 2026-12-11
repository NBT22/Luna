//
// Created by NBT22 on 11/25/25.
//

#include <cassert>
#include <luna/luna.h>
#include <luna/lunaTypes.h>
#include <volk.h>
#include <vulkan/vulkan_core.h>
#include "helpers/Handle.hpp"
#include "Luna.hpp"

namespace luna
{
ShaderModule::ShaderModule(const VkDevice device, const LunaShaderModuleCreationInfo &creationInfo)
{
    if (creationInfo.creationInfoType == LUNA_SHADER_MODULE_CREATION_INFO_TYPE_SPIRV)
    {
        size_ = creationInfo.creationInfoUnion.spirv.size;
        spirv_.insert(spirv_.begin(),
                      creationInfo.creationInfoUnion.spirv.spirv,
                      creationInfo.creationInfoUnion.spirv.spirv + creationInfo.creationInfoUnion.spirv.size / 4);

        const VkShaderModuleCreateInfo shaderModuleCreateInfo = {
            .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .codeSize = size_,
            .pCode = spirv_.data(),
        };
        CHECK_RESULT_THROW(vkCreateShaderModule(device, &shaderModuleCreateInfo, nullptr, &module_));
        return;
    }
    assert(creationInfo.creationInfoType == LUNA_SHADER_MODULE_CREATION_INFO_TYPE_SPIRV);
}

void ShaderModule::destroy(const VkDevice device)
{
    vkDestroyShaderModule(device, module_, nullptr);
    module_ = VK_NULL_HANDLE;
}
} // namespace luna

VkResult lunaCreateShaderModule(const LunaDevice device,
                                const LunaShaderModuleCreationInfo *creationInfo,
                                LunaShaderModule *shaderModule)
{
    assert(device != LUNA_NULL_HANDLE);
    assert(creationInfo);
    CHECK_RESULT_RETURN(luna::helpers::fromHandle<luna::Device>(device)->createShaderModule(*creationInfo,
                                                                                            shaderModule));
    return VK_SUCCESS;
}

void lunaDestroyShaderModule(const LunaDevice device, const LunaShaderModule shaderModule)
{
    assert(device != LUNA_NULL_HANDLE);
    luna::helpers::fromHandle<luna::Device>(device)->destroyShaderModule(shaderModule);
}
