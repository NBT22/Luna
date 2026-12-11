//
// Created by NBT22 on 12/1/26.
//

#ifndef LUNA_LUNASHADER_H
#define LUNA_LUNASHADER_H

#ifdef __cplusplus
extern "C"
{
#endif

#include <luna/lunaTypes.h>

/**
 * @brief Create a new shader module
 * @param device The device to use when creating the shader module
 * @param[in] creationInfo Contains the SPIR-V for the shader to use
 * @param[out] shader A pointer to the @c LunaShader handle in which the resulting shader will be returned
 */
VkResult lunaCreateShader(LunaDevice device, const LunaShaderSpirvCreationInfo *creationInfo, LunaShader *shader);

/**
 * @brief Create a new shader module from a GLSL source
 * @param device The device to use when creating the shader module
 * @param[in] source Contains the information about the GLSL source
 * @param[in] compileInfo Optionally contains the information about how the shader should be compiled, or NULL if the shader should not be compiled now
 * @param[out] shader A pointer to the @c LunaShader handle in which the resulting shader will be returned
 */
VkResult lunaCreateShaderFromSource(LunaDevice device,
                                    const LunaShaderGlslSource *source,
                                    const LunaShaderGlslCompileInfo *compileInfo,
                                    LunaShader *shader);

/**
 * @brief Destroy a shader
 * @param device The device with which the shader was created
 * @param shader The shader to destroy
 */
void lunaDestroyShader(LunaDevice device, LunaShader shader);

void lunaCreateShaderCompiler(const LunaShaderCompilerCreationInfo *creationInfo, LunaShaderCompiler *shaderCompiler);

bool lunaCompileShader(LunaDevice device, LunaShader shader, const LunaShaderGlslCompileInfo *compileInfo);

/**
 * Compiles multiple shaders at the same time by spawning temporary threads
 * @param device The device to use when creating the VkShaderModule objects
 * @param shaderCount The number of shaders that will be compiled
 * @param shaders The shaders to compile
 * @param compileInfos The information about how to compile each shader
 * @param maxThreads The maximum number of threads.
 *                   Zero means unlimited, and negative numbers subtract from the system thread count
 * @return True if all files were compiled successfully, or false otherwise.
 */
bool lunaCompileShaders(LunaDevice device,
                        uint32_t shaderCount,
                        const LunaShader *shaders,
                        const LunaShaderGlslCompileInfo *compileInfos,
                        int maxThreads);

const char *lunaShaderCompileLog(LunaShader shader);

#ifdef __cplusplus
}
#endif

#endif //LUNA_LUNASHADER_H
