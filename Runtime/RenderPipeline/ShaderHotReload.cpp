#include "pch.h"

#include "RenderPipeline/ShaderHotReload.h"

#include <new>
#include "Core/Async.h"
#include "Core/FileWatcher.h"
#include "Core/Log.h"
#include "Core/TaskVoid.h"
#include "Core/TerminateHandler.h"

namespace SDEngine::RenderPipeline
{
    namespace Detail
    {
        struct ShaderHotReloadState
        {
            struct Entry
            {
                bool reloading = false;
                // コンパイルの途中に、また変更が来た。終わったあとにもう 1 回だけ作り直す。
                bool dirty = false;
                uint32_t retry_count = 0;
            };

            ShaderHotReloadState(RenderHardwareInterface::PipelineCache& cache,
                                 ShaderHotReloadOptions::CompileFunction compile,
                                 std::function<void(RenderHardwareInterface::PipelineHandle)> on_replaced)
                : cache(cache), compile(std::move(compile)), on_replaced(std::move(on_replaced))
            {
            }

            RenderHardwareInterface::PipelineCache& cache;
            // 作ったあとは読むだけなので、ワーカーから呼んでよい。
            ShaderHotReloadOptions::CompileFunction compile;
            std::function<void(RenderHardwareInterface::PipelineHandle)> on_replaced;
            // メインスレッドだけで読み書きする。真なら、cache はもう無いかもしれないので触らない。
            bool destroyed = false;
            std::vector<Entry> entries;
            uint32_t reloading_count = 0;
        };
    }

    namespace
    {
        using RenderHardwareInterface::GraphicsPipelineDesc;
        using RenderHardwareInterface::PipelineHandle;
        using RenderHardwareInterface::ShaderBinary;
        using RenderHardwareInterface::ShaderStage;
        using State = Detail::ShaderHotReloadState;

        // エディタの保存は、書き込み中でファイルが開けないことがある。次のフレームで読み直す回数の上限。
        constexpr uint32_t MAX_RETRY_FRAMES = 30;

        struct CompileOutcome
        {
            std::optional<ShaderBinary> vertex;
            std::optional<ShaderBinary> pixel;
            std::string message;
            // ファイルを開けなかっただけなので、あとで読み直す。
            bool should_retry = false;
        };

        // ワーカーで呼ぶ。D3D12 のデバイスと PipelineCache には触らない（D-ENG-53）。
        CompileOutcome CompileBoth(const ShaderHotReloadOptions::CompileFunction& compile,
                                   const GraphicsPipelineDesc& desc)
        {
            CompileOutcome outcome;
            try
            {
                auto vertex =
                    compile(std::filesystem::path(desc.vertex.path), desc.vertex.entry_point, ShaderStage::Vertex);
                if (!vertex)
                {
                    outcome.message = vertex.error().message;
                    outcome.should_retry = vertex.error().hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
                    return outcome;
                }
                auto pixel =
                    compile(std::filesystem::path(desc.pixel.path), desc.pixel.entry_point, ShaderStage::Pixel);
                if (!pixel)
                {
                    outcome.message = pixel.error().message;
                    outcome.should_retry = pixel.error().hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
                    return outcome;
                }
                outcome.vertex = std::move(*vertex);
                outcome.pixel = std::move(*pixel);
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                // ワーカーの一番外側は、例外を捕まえる境目（D-ENG-24）。握りつぶさずにログの文にする。
                outcome.message = DescribeException(std::current_exception());
            }
            return outcome;
        }

        // 1 つの PSO を作り直す。始めるのはメインスレッド。引数は持ち主になる型で受ける（D-ENG-30）。
        TaskVoid Reload(std::shared_ptr<State> state, PipelineHandle handle)
        {
            for (;;)
            {
                const GraphicsPipelineDesc desc = state->cache.GetDesc(handle);

                co_await Async::SwitchToThreadPool();
                CompileOutcome outcome = CompileBoth(state->compile, desc);
                co_await Async::SwitchToMainThread();

                if (state->destroyed)
                {
                    co_return;
                }
                State::Entry& entry = state->entries[handle.index];
                if (outcome.vertex && outcome.pixel)
                {
                    entry.retry_count = 0;
                    const auto replaced = state->cache.Replace(handle, *outcome.vertex, *outcome.pixel);
                    if (replaced)
                    {
                        if (state->on_replaced)
                        {
                            state->on_replaced(handle);
                        }
                    }
                    else
                    {
                        LogError(std::format("PSO を作り直せなかった（前の PSO のまま続ける）: 0x{:08X}",
                                             static_cast<uint32_t>(replaced.error())));
                    }
                }
                else if (outcome.should_retry && entry.retry_count < MAX_RETRY_FRAMES)
                {
                    ++entry.retry_count;
                    entry.dirty = true;
                    co_await Async::NextFrame();
                    if (state->destroyed)
                    {
                        co_return;
                    }
                }
                else
                {
                    entry.retry_count = 0;
                    LogError(
                        std::format("シェーダのコンパイルに失敗した（前の PSO のまま続ける）: {}", outcome.message));
                }

                // NextFrame を待つあいだに entries が伸びて、entry の参照が無効になることがあるので、取り直す。
                State::Entry& current = state->entries[handle.index];
                if (!current.dirty)
                {
                    current.reloading = false;
                    --state->reloading_count;
                    co_return;
                }
                current.dirty = false;
            }
        }
    }

    Result<std::unique_ptr<ShaderHotReload>> ShaderHotReload::Create(RenderHardwareInterface::PipelineCache& cache,
                                                                     const std::filesystem::path& shader_directory,
                                                                     ShaderHotReloadOptions options)
    {
        auto watcher = FileWatcher::Create(shader_directory);
        if (!watcher)
        {
            return std::unexpected(watcher.error());
        }
        if (!options.compile)
        {
            options.compile = [](const std::filesystem::path& path, std::string_view entry_point, ShaderStage stage) {
                RenderHardwareInterface::ShaderCompiler compiler;
                return compiler.Compile(path, entry_point, stage);
            };
        }
        std::unique_ptr<ShaderHotReload> reload(new ShaderHotReload());
        reload->watcher = std::move(*watcher);
        reload->state = std::make_shared<State>(cache, std::move(options.compile), std::move(options.on_replaced));
        return reload;
    }

    ShaderHotReload::~ShaderHotReload()
    {
        if (this->state)
        {
            this->state->destroyed = true;
        }
    }

    void ShaderHotReload::Update()
    {
        const std::span<const std::string> changed = this->watcher->TakeChangedPaths();
        if (changed.empty())
        {
            return;
        }
        for (const PipelineHandle handle : this->state->cache.FindAffected(changed))
        {
            if (this->state->entries.size() <= handle.index)
            {
                this->state->entries.resize(handle.index + 1);
            }
            State::Entry& entry = this->state->entries[handle.index];
            if (entry.reloading)
            {
                entry.dirty = true;
                continue;
            }
            entry.reloading = true;
            ++this->state->reloading_count;
            Reload(this->state, handle).Forget();
        }
    }

    uint32_t ShaderHotReload::GetReloadingCount() const noexcept
    {
        return this->state->reloading_count;
    }
}
