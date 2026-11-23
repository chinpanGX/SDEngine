#pragma once

// GPU のテストが共有する準備（FR-RND-02。FR-RND-03 など、後のコンピュートのテストも使う）。
// Debug Layer を有効にして、デバイス、bindless のヒープ、ルートシグネチャ、シェーダのコンパイラを持つ。
// GPU が使えないときは、doctest の REQUIRE で止まる。

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

namespace SDEngine::Tests
{
    struct GpuTestContextOptions
    {
        bool enable_gpu_based_validation = false;
    };

    class GpuTestContext
    {
      public:
        explicit GpuTestContext(const GpuTestContextOptions& options = {});
        ~GpuTestContext();
        GpuTestContext(const GpuTestContext&) = delete;
        GpuTestContext& operator=(const GpuTestContext&) = delete;

        [[nodiscard]] RenderHardwareInterface::Device& GetDevice() noexcept
        {
            return *this->device;
        }
        [[nodiscard]] RenderHardwareInterface::DescriptorHeap& GetHeap() noexcept
        {
            return *this->heap;
        }
        [[nodiscard]] const RenderHardwareInterface::RootSignature& GetRootSignature() const noexcept
        {
            return *this->root;
        }
        [[nodiscard]] RenderHardwareInterface::ShaderCompiler& GetCompiler() noexcept
        {
            return this->compiler;
        }
        // Runtime/Shaders（ビルドでコピーしたもの）の中のファイルの絶対パス。
        [[nodiscard]] std::filesystem::path GetShaderPath(std::string_view file_name) const;

      private:
        std::unique_ptr<RenderHardwareInterface::Device> device;
        std::unique_ptr<RenderHardwareInterface::DescriptorHeap> heap;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        RenderHardwareInterface::ShaderCompiler compiler;
        std::filesystem::path shader_directory;
    };

    // コンピュートシェーダ（entry は CSMain、numthreads(64, 1, 1)）を 1 回走らせ、出力のバイト列を読み戻す。
    // ルート定数: 0 入力（StructuredBuffer）の SRV の番号  1 出力（RWStructuredBuffer）の UAV の番号  2 要素の数。
    // 入力と出力の要素の数は同じ。
    [[nodiscard]] std::vector<std::byte> RunComputeAndReadBackBytes(GpuTestContext& gpu, std::string_view shader_file,
                                                                    std::span<const std::byte> input,
                                                                    uint32_t input_stride, uint32_t output_stride,
                                                                    uint32_t count);

    template <typename Output, typename Input>
    [[nodiscard]] std::vector<Output> RunComputeAndReadBack(GpuTestContext& gpu, std::string_view shader_file,
                                                            const std::vector<Input>& inputs)
    {
        const auto bytes = RunComputeAndReadBackBytes(
            gpu, shader_file, std::as_bytes(std::span(inputs)), static_cast<uint32_t>(sizeof(Input)),
            static_cast<uint32_t>(sizeof(Output)), static_cast<uint32_t>(inputs.size()));
        std::vector<Output> outputs(inputs.size());
        std::memcpy(outputs.data(), bytes.data(), bytes.size());
        return outputs;
    }
}
