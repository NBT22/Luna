//
// Created by NBT22 on 11/25/25.
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <luna/lunaTypes.h>
#include <string>
#include <vector>
#include <vulkan/vulkan_core.h>

namespace luna
{
class Shader
{
    public:
        explicit Shader(const LunaShaderGlslSource &source);
        Shader(VkDevice device, const LunaShaderGlslSource &source, const LunaShaderGlslCompileInfo &compileInfo);
        Shader(VkDevice device, const LunaShaderSpirvCreationInfo &creationInfo);

        void destroy(VkDevice device);

        [[nodiscard]] VkResult compile(VkDevice device, const LunaShaderGlslCompileInfo &compileInfo);
        [[nodiscard]] VkResult createShaderModule(VkDevice device, const std::vector<uint32_t> &spirv);

        [[nodiscard]] const char *compileLog() const;
        [[nodiscard]] VkShaderModule module() const;

    private:
        std::string compileLog_{};
        LunaShaderGlslSource source_{};
        VkShaderModule module_{};
};
} // namespace luna

#pragma region Implementation

namespace luna
{
inline const char *Shader::compileLog() const
{
    return compileLog_.c_str();
}
inline VkShaderModule Shader::module() const
{
    return module_;
}
} // namespace luna

#pragma endregion Implementation
