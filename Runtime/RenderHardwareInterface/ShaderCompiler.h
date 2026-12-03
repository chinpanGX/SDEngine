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
        Pixel,
        Compute,
        // DXR のライブラリ（lib_6_9）。entry_point はレイ生成のシェーダの名前（SER の HitObject は SM 6.9
        // のレイ生成だけ）。
        RayGeneration
    };
    struct ShaderBinary
    {
        std::vector<uint8_t> bytes;
        // #include で読んだファイルの絶対パス（UTF-8）。変わったときにこのシェーダを作り直すため。
        std::vector<std::string> dependencies;
    };
    struct ShaderError
    {
        std::string message;
        HRESULT hr;
    };
    [[nodiscard]] Result<std::filesystem::path> GetShaderDirectory();
    // D3D12 のデバイスに触らないので、ワーカーから呼んでよい。
    // 呼ぶたびに DXC のインスタンスを作るので、複数のワーカーで同時に呼んでもよい。
    class ShaderCompiler
    {
      public:
        [[nodiscard]] Result<ShaderBinary, ShaderError> Compile(const std::filesystem::path& path,
                                                                std::string_view entry_point, ShaderStage stage);
        // source_path は、エラーの文に出すファイル名と、#include を探す場所に使う。空なら探さない。
        [[nodiscard]] Result<ShaderBinary, ShaderError> CompileSource(std::string_view source,
                                                                      std::string_view entry_point, ShaderStage stage,
                                                                      const std::filesystem::path& source_path = {});
    };
}
