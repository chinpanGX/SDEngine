#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include "Core/Result.h"
namespace SDEngine::RenderHardwareInterface
{
    enum class ShaderStage
    {
        Vertex,
        Pixel
    };
    struct ShaderBinary
    {
        std::vector<uint8_t> bytes;
    };
    struct ShaderError
    {
        std::string message;
        HRESULT hr;
    };
    [[nodiscard]] Result<std::filesystem::path> GetShaderDirectory();
    class ShaderCompiler
    {
      public:
        [[nodiscard]] Result<ShaderBinary, ShaderError> Compile(const std::filesystem::path& path,
                                                                std::string_view entry_point, ShaderStage stage);
        [[nodiscard]] Result<ShaderBinary, ShaderError> CompileSource(std::string_view source,
                                                                      std::string_view entry_point, ShaderStage stage);
    };
}
