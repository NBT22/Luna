//
// Created by NBT22 on 12/1/26.
//

#ifndef LUNA_LUNASHADERCOMPILER_H
#define LUNA_LUNASHADERCOMPILER_H

#ifdef __cplusplus
extern "C"
{
#endif

#include <luna/lunaTypes.h>

void lunaCreateShaderCompiler(const LunaShaderCompilerCreationInfo *creationInfo, LunaShaderCompiler *shaderCompiler);

bool lunaCompileShader(LunaShaderCompiler shaderCompiler, const LunaShaderSource *shader);

/**
 * Compiles multiple shaders at the same time by spawning temporary threads
 * @param shaderCompiler The shader compiler to use
 * @param shaderSourceCount The number of shaders that will be compiled
 * @param shaders The shaders to compile
 * @param maxThreads The maximum number of threads.
 *                   Zero means unlimited, and negative numbers subtract from the system thread count
 * @return True if all files were compiled successfully, or false otherwise.
 */
bool lunaCompileShaders(LunaShaderCompiler shaderCompiler,
                               uint32_t shaderSourceCount,
                               const LunaShaderSource *shaders,
                               int maxThreads);

#ifdef __cplusplus
}
#endif

#endif //LUNA_LUNASHADERCOMPILER_H
