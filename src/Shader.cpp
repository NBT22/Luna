//
// Created by NBT22 on 11/25/25.
//

#include <cassert>
#include <luna/luna.h>
#include <luna/lunaShader.h>
#include <luna/lunaTypes.h>
#include <thread>
#include <volk.h>
#include <vulkan/vulkan_core.h>
#include "helpers/Handle.hpp"
#include "Luna.hpp"

namespace luna
{
Shader::Shader(const LunaShaderGlslSource &source): source_(source) {}
Shader::Shader(const VkDevice device, const LunaShaderGlslSource &source, const LunaShaderGlslCompileInfo &compileInfo):
    Shader(source)
{
    CHECK_RESULT_THROW(compile(device, compileInfo));
}
Shader::Shader(const VkDevice device, const LunaShaderSpirvCreationInfo &creationInfo)
{
    CHECK_RESULT_THROW(createShaderModule(device,
                                          std::vector<uint32_t>(creationInfo.spirv,
                                                                creationInfo.spirv + creationInfo.size / 4)));
}

void Shader::destroy(const VkDevice device)
{
    vkDestroyShaderModule(device, module_, nullptr);
    module_ = VK_NULL_HANDLE;
}

VkResult Shader::compile(const VkDevice device, const LunaShaderGlslCompileInfo &compileInfo)
{
    assert(compileInfo.compiler != LUNA_NULL_HANDLE);

    std::vector<uint32_t> spirv;
    if (!helpers::fromHandle<ShaderCompiler>(compileInfo.compiler)
                 ->compile(source_, compileInfo.preamble, spirv, compileLog_))
    {
        if (compileInfo.successfullyCompiled != nullptr)
        {
            *compileInfo.successfullyCompiled = false;
        }

        return VK_ERROR_INVALID_SHADER_NV;
    }

    CHECK_RESULT_RETURN(createShaderModule(device, spirv));
    if (compileInfo.successfullyCompiled != nullptr)
    {
        *compileInfo.successfullyCompiled = true;
    }

    return VK_SUCCESS;
}
VkResult Shader::createShaderModule(const VkDevice device, const std::vector<uint32_t> &spirv)
{
    const VkShaderModuleCreateInfo shaderModuleCreateInfo = {
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = spirv.size() * sizeof(uint32_t),
        .pCode = spirv.data(),
    };
    CHECK_RESULT_RETURN(vkCreateShaderModule(device, &shaderModuleCreateInfo, nullptr, &module_));
    return VK_SUCCESS;
}
} // namespace luna

VkResult lunaCreateShader(const LunaDevice device, const LunaShaderSpirvCreationInfo *creationInfo, LunaShader *shader)
{
    assert(device != LUNA_NULL_HANDLE);
    assert(creationInfo != nullptr);
    CHECK_RESULT_RETURN(luna::helpers::fromHandle<luna::Device>(device)->createShader(*creationInfo, shader));
    return VK_SUCCESS;
}

VkResult lunaCreateShaderFromSource(const LunaDevice device,
                                    const LunaShaderGlslSource *source,
                                    const LunaShaderGlslCompileInfo *compileInfo,
                                    LunaShader *shader)
{
    assert(device != LUNA_NULL_HANDLE);
    assert(source != nullptr);

    luna::Device &deviceObject = *luna::helpers::fromHandle<luna::Device>(device);
    if (compileInfo != nullptr)
    {
        CHECK_RESULT_RETURN(deviceObject.createShader(*source, *compileInfo, shader));
    } else
    {
        CHECK_RESULT_RETURN(deviceObject.createShader(*source, shader));
    }
    return VK_SUCCESS;
}

void lunaDestroyShader(const LunaDevice device, const LunaShader shader)
{
    assert(device != LUNA_NULL_HANDLE);
    luna::helpers::fromHandle<luna::Device>(device)->destroyShader(shader);
}

bool lunaCompileShader(const LunaDevice device, const LunaShader shader, const LunaShaderGlslCompileInfo *compileInfo)
{
    assert(shader != LUNA_NULL_HANDLE);
    assert(compileInfo != nullptr);

    return luna::helpers::fromHandle<luna::Shader>(shader)->compile(lunaGetVkDevice(device), *compileInfo) ==
           VK_SUCCESS;
}

bool lunaCompileShaders(const LunaDevice device,
                        const uint32_t shaderCount,
                        const LunaShader *shaders,
                        const LunaShaderGlslCompileInfo *compileInfos,
                        const int maxThreads)
{
    assert(shaders != nullptr);
    assert(compileInfos != nullptr);

    if (shaderCount == 0)
    {
        return true;
    }

    uint32_t threadCount = shaderCount;
    if (maxThreads > 0)
    {
        threadCount = std::min(threadCount, static_cast<uint32_t>(maxThreads));
    } else if (maxThreads < 0)
    {
        const int availableThreads = static_cast<int>(std::thread::hardware_concurrency()) + maxThreads;
        threadCount = std::min(threadCount, static_cast<uint32_t>(std::max(availableThreads, 1)));
    }

    const VkDevice vkDevice = lunaGetVkDevice(device);
    std::atomic<uint32_t> nextShaderIndex{0};
    std::atomic<bool> allSucceeded{true};
    const auto worker = [&]() -> void {
        for (uint32_t i = nextShaderIndex++; i < shaderCount; i = nextShaderIndex++)
        {
            assert(shaders[i] != LUNA_NULL_HANDLE);
            if (luna::helpers::fromHandle<luna::Shader>(shaders[i])->compile(vkDevice, compileInfos[i]) != VK_SUCCESS)
            {
                allSucceeded = false;
            }
        }
    };

    {
        std::vector<std::jthread> threads;
        threads.reserve(threadCount);
        for (uint32_t i = 0; i < threadCount; i++)
        {
            threads.emplace_back(worker);
        }
        // Scope is used so that we wait on the threads automatically here
    }

    return allSucceeded;
}

const char *lunaShaderCompileLog(const LunaShader shader)
{
    assert(shader != LUNA_NULL_HANDLE);
    return luna::helpers::fromHandle<luna::Shader>(shader)->compileLog();
}
