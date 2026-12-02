//
// Created by NBT22 on 12/1/26.
//

#pragma once

#include <glslang/Public/ShaderLang.h>
#include <mutex>

namespace luna
{
class ShaderCompiler
{
        class GlslIncluder: public glslang::TShader::Includer
        {
            public:
                GlslIncluder(const LunaGlslIncludeCallback systemCallback, const LunaGlslIncludeCallback localCallback):
                    systemCallback_(systemCallback),
                    localCallback_(localCallback)
                {}

                IncludeResult *includeSystem(const char *requestedFile,
                                             const char *requestingFile,
                                             size_t includeDepth) override;

                IncludeResult *includeLocal(const char *requestedFile,
                                            const char *requestingFile,
                                            size_t includeDepth) override;

                void releaseInclude(IncludeResult *data) override;

            private:
                std::mutex mutex_;

                LunaGlslIncludeCallback systemCallback_{};
                LunaGlslIncludeCallback localCallback_{};
                std::list<IncludeResult> includeResults_{};
                std::list<std::string> headerSources_;
        };

    public:
        explicit ShaderCompiler(const LunaShaderCompilerCreationInfo &creationInfo);

        bool compile(const LunaShaderSource &shaderSource);

    private:
        struct CompileResult
        {
            std::string log;
            std::vector<uint32_t> spriv;
        };

        GlslIncluder includer_;

        bool generateDebugInfo_;
        bool stripDebugInfo_;
        bool generateNonSemanticDebugInfo_;
        bool optimize_;
        bool validate_;

        std::mutex compileResultsMutex_;
        std::list<CompileResult> compileResults_;
};
} // namespace luna
