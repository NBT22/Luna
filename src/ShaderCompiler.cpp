//
// Created by NBT22 on 12/1/26.
//

#include <algorithm>
#include <atomic>
#include <glslang/MachineIndependent/Versions.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <luna/lunaShader.h>
#include <SPIRV/GlslangToSpv.h>
#include <thread>
#include <vector>
#include "ShaderCompiler.hpp"

static std::list<luna::ShaderCompiler> shaderCompilers;

namespace luna
{
namespace helpers
{
    static EShLanguage shaderTypeToEShLanguage(const LunaShaderType shaderType)
    {
        switch (shaderType)
        {
            default:
            case LUNA_SHADER_TYPE_VERTEX:
                return EShLangVertex;
            case LUNA_SHADER_TYPE_TESSELLATION_CONTROL:
                return EShLangTessControl;
            case LUNA_SHADER_TYPE_TESSELLATION_EVALUATION:
                return EShLangTessEvaluation;
            case LUNA_SHADER_TYPE_GEOMETRY:
                return EShLangGeometry;
            case LUNA_SHADER_TYPE_FRAGMENT:
                return EShLangFragment;
            case LUNA_SHADER_TYPE_COMPUTE:
                return EShLangCompute;
            case LUNA_SHADER_TYPE_RAYGEN:
                return EShLangRayGen;
            case LUNA_SHADER_TYPE_INTERSECTION:
                return EShLangIntersect;
            case LUNA_SHADER_TYPE_ANY_HIT:
                return EShLangAnyHit;
            case LUNA_SHADER_TYPE_CLOSEST_HIT:
                return EShLangClosestHit;
            case LUNA_SHADER_TYPE_MISS:
                return EShLangMiss;
            case LUNA_SHADER_TYPE_CALLABLE:
                return EShLangCallable;
            case LUNA_SHADER_TYPE_TASK:
                return EShLangTask;
            case LUNA_SHADER_TYPE_MESH:
                return EShLangMesh;
        }
    }

    static std::string shaderTypeToString(const LunaShaderType shaderType)
    {
        switch (shaderType)
        {
            case LUNA_SHADER_TYPE_VERTEX:
                return "SHADER_TYPE_VERTEX";
            case LUNA_SHADER_TYPE_TESSELLATION_CONTROL:
                return "SHADER_TYPE_TESSELLATION_CONTROL";
            case LUNA_SHADER_TYPE_TESSELLATION_EVALUATION:
                return "SHADER_TYPE_TESSELLATION_EVALUATION";
            case LUNA_SHADER_TYPE_GEOMETRY:
                return "SHADER_TYPE_GEOMETRY";
            case LUNA_SHADER_TYPE_FRAGMENT:
                return "SHADER_TYPE_FRAGMENT";
            case LUNA_SHADER_TYPE_COMPUTE:
                return "SHADER_TYPE_COMPUTE";
            case LUNA_SHADER_TYPE_RAYGEN:
                return "SHADER_TYPE_RAYGEN";
            case LUNA_SHADER_TYPE_INTERSECTION:
                return "SHADER_TYPE_INTERSECTION";
            case LUNA_SHADER_TYPE_ANY_HIT:
                return "SHADER_TYPE_ANY_HIT";
            case LUNA_SHADER_TYPE_CLOSEST_HIT:
                return "SHADER_TYPE_CLOSEST_HIT";
            case LUNA_SHADER_TYPE_MISS:
                return "SHADER_TYPE_MISS";
            case LUNA_SHADER_TYPE_CALLABLE:
                return "SHADER_TYPE_CALLABLE";
            case LUNA_SHADER_TYPE_TASK:
                return "SHADER_TYPE_TASK";
            case LUNA_SHADER_TYPE_MESH:
                return "SHADER_TYPE_MESH";
            default:
                return "SHADER_TYPE_UNKNOWN";
        }
    }
} // namespace helpers

glslang::TShader::Includer::IncludeResult *ShaderCompiler::GlslIncluder::includeSystem(const char *requestedFile,
                                                                                       const char *requestingFile,
                                                                                       const size_t includeDepth)
{
    if (systemCallback_ == nullptr)
    {
        return nullptr;
    }
    size_t bufferSize{};
    if (!systemCallback_(requestedFile, requestingFile, includeDepth, &bufferSize, nullptr))
    {
        return nullptr;
    }
    std::string tempSourceCode;
    tempSourceCode.resize(bufferSize);
    if (!systemCallback_(requestedFile, requestingFile, includeDepth, &bufferSize, tempSourceCode.data()))
    {
        return nullptr;
    }
    const std::scoped_lock lock{mutex_};
    std::string &sourceCode = headerSources_.emplace_back(tempSourceCode.c_str());
    includeResults_.emplace_back(requestedFile, sourceCode.c_str(), sourceCode.length(), &sourceCode);
    return &includeResults_.back();
}

glslang::TShader::Includer::IncludeResult *ShaderCompiler::GlslIncluder::includeLocal(const char *requestedFile,
                                                                                      const char *requestingFile,
                                                                                      const size_t includeDepth)
{
    if (localCallback_ == nullptr)
    {
        return nullptr;
    }
    size_t bufferSize{};
    if (!localCallback_(requestedFile, requestingFile, includeDepth, &bufferSize, nullptr))
    {
        return nullptr;
    }
    std::string tempSourceCode;
    tempSourceCode.resize(bufferSize);
    if (!localCallback_(requestedFile, requestingFile, includeDepth, &bufferSize, tempSourceCode.data()))
    {
        return nullptr;
    }
    const std::scoped_lock lock{mutex_};
    std::string &sourceCode = headerSources_.emplace_back(tempSourceCode.c_str());
    includeResults_.emplace_back(requestedFile, sourceCode.c_str(), sourceCode.length(), &sourceCode);
    return &includeResults_.back();
}

void ShaderCompiler::GlslIncluder::releaseInclude(IncludeResult *data)
{
    if (data == nullptr)
    {
        return;
    }

    const std::scoped_lock lock{mutex_};

    std::erase_if(headerSources_, [&data](const std::string &str) -> bool { return &str == data->userData; });

    const auto resultMatches = [&data](const IncludeResult &result) -> bool {
        return result.userData == data->userData;
    };
    std::erase_if(includeResults_, resultMatches);
}

ShaderCompiler::ShaderCompiler(const LunaShaderCompilerCreationInfo &creationInfo):
    includer_(creationInfo.systemIncludeCallback, creationInfo.localIncludeCallback),
    generateDebugInfo_(creationInfo.generateDebugInfo),
    stripDebugInfo_(creationInfo.stripDebugInfo),
    generateNonSemanticDebugInfo_(creationInfo.generateNonSemanticDebugInfo),
    optimize_(creationInfo.optimize),
    validate_(creationInfo.validate)
{}

bool ShaderCompiler::compile(const LunaShaderGlslSource &shaderSource,
                             const char *applicationPreamble,
                             std::vector<uint32_t> &spirv,
                             std::string &log)
{
    assert(shaderSource.fileName != nullptr);
    assert(shaderSource.code != nullptr);

    const EShLanguage shaderStage = helpers::shaderTypeToEShLanguage(shaderSource.type);
    glslang::TShader shader(shaderStage);
    const int glslLength = static_cast<int>(std::strlen(shaderSource.code));
    shader.setStringsWithLengthsAndNames(&shaderSource.code, &glslLength, &shaderSource.fileName, 1);
    static constexpr int GL_KHR_VULKAN_GLSL_SPEC_VERSION = 100;
    shader.setEnvInput(glslang::EShSourceGlsl, shaderStage, glslang::EShClientVulkan, GL_KHR_VULKAN_GLSL_SPEC_VERSION);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_2);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_5);
    shader.setEnhancedMsgs();
    const std::string preamble = "#extension GL_GOOGLE_include_directive : require\n#define " +
                                 helpers::shaderTypeToString(shaderSource.type) +
                                 "\n" +
                                 (applicationPreamble == nullptr ? "" : applicationPreamble);
    shader.setPreamble(preamble.c_str());

    static constexpr EShMessages MESSAGES = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules);
    static constexpr int DEFAULT_GLSL_VERSION = 460;
    if (!shader.parse(GetDefaultResources(), DEFAULT_GLSL_VERSION, ECoreProfile, false, false, MESSAGES, includer_))
    {
        log = std::string{"GLSL Parsing Failed:\n"} + shader.getInfoLog();
        return false;
    }

    glslang::TProgram program;
    program.addShader(&shader);

    if (!program.link(MESSAGES))
    {
        log = std::string{"GLSL Linking Failed:\n"} + shader.getInfoLog();
        return false;
    }

    glslang::SpvOptions options = {
        .generateDebugInfo = generateDebugInfo_,
        .stripDebugInfo = stripDebugInfo_,
        .disableOptimizer = !optimize_,
        .optimizePerformance = optimize_,
        .validate = validate_,
        .emitNonSemanticShaderDebugInfo = generateNonSemanticDebugInfo_,
        .emitNonSemanticShaderDebugSource = generateNonSemanticDebugInfo_,
    };
    glslang::GlslangToSpv(*program.getIntermediate(shaderStage), spirv, &options);

    return true;
}
} // namespace luna

void lunaCreateShaderCompiler(const LunaShaderCompilerCreationInfo *creationInfo, LunaShaderCompiler *shaderCompiler)
{
    assert(creationInfo != nullptr);
    assert(shaderCompiler != nullptr);

    *shaderCompiler = luna::helpers::toHandle(shaderCompilers.emplace_back(*creationInfo));
}
