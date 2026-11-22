#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string_view>

#include "Core/Result.h"
#include "RenderHardwareInterface/PipelineCache.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

namespace SDEngine
{
    class FileWatcher;
}

namespace SDEngine::RenderPipeline
{
    namespace Detail
    {
        struct ShaderHotReloadState;
    }

    struct ShaderHotReloadOptions
    {
        using CompileFunction =
            std::function<Result<RenderHardwareInterface::ShaderBinary, RenderHardwareInterface::ShaderError>(
                const std::filesystem::path& path, std::string_view entry_point,
                RenderHardwareInterface::ShaderStage stage)>;

        // ワーカーで呼ばれる。空なら ShaderCompiler で DXC を呼ぶ。テストが呼ばれる場所を確かめるために差し替える。
        CompileFunction compile;
        // PSO を差し替えたあとに、メインスレッドで呼ばれる。
        std::function<void(RenderHardwareInterface::PipelineHandle)> on_replaced;
    };

    // FileWatcher と PipelineCache をつなぐ（FR-RHI-05）。シェーダの監視と再コンパイルは、ランタイムが自前で持つ。
    // DXC のコンパイルはワーカー、PSO の作成と差し替えはメインスレッド（D-ENG-09、D-ENG-53）。
    // 作るには TaskScheduler が要る。壊すときは、実行中のコンパイルの結果を捨てる。
    class ShaderHotReload
    {
      public:
        // shader_directory（サブフォルダを含む）を見張る。cache は、このオブジェクトより長く生きている必要がある。
        [[nodiscard]] static Result<std::unique_ptr<ShaderHotReload>> Create(
            RenderHardwareInterface::PipelineCache& cache, const std::filesystem::path& shader_directory,
            ShaderHotReloadOptions options = {});

        ~ShaderHotReload();
        ShaderHotReload(const ShaderHotReload&) = delete;
        ShaderHotReload& operator=(const ShaderHotReload&) = delete;

        // メインスレッドで、毎フレーム呼ぶ。変わったファイルを受け取り、影響する PSO の作り直しを始める。
        // 変更が無いフレームでは、ヒープを確保しない（D-ENG-37）。
        void Update();

        // コンパイル中か、差し替えを待っている PSO の数。
        [[nodiscard]] uint32_t GetReloadingCount() const noexcept;

      private:
        ShaderHotReload() = default;

        std::unique_ptr<FileWatcher> watcher;
        // 実行中のコルーチンが、このオブジェクトより長く生きても安全なように共有で持つ。
        std::shared_ptr<Detail::ShaderHotReloadState> state;
    };
}
