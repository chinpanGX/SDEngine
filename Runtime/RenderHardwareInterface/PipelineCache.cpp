#include "pch.h"

#include "RenderHardwareInterface/PipelineCache.h"

#include <ranges>

#include "Core/Assert.h"
#include "Core/FileWatcher.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

namespace SDEngine::RenderHardwareInterface
{
    PipelineCache::PipelineCache(Device& device, const RootSignature& root) : device(device), root(root)
    {
    }

    PipelineCache::~PipelineCache() = default;

    std::string PipelineCache::MakeKey(const GraphicsPipelineDesc& desc)
    {
        // 区切りの縦棒は、パスにもエントリ名にも使えない文字なので、別の設定と鍵がぶつからない。
        return std::format("{}|{}|{}|{}|{}", NormalizePathKey(desc.vertex.path), desc.vertex.entry_point,
                           NormalizePathKey(desc.pixel.path), desc.pixel.entry_point,
                           static_cast<uint32_t>(desc.format));
    }

    std::vector<std::string> PipelineCache::MakeWatchedKeys(const GraphicsPipelineDesc& desc,
                                                            const ShaderBinary& vertex, const ShaderBinary& pixel)
    {
        std::vector<std::string> keys = {NormalizePathKey(desc.vertex.path), NormalizePathKey(desc.pixel.path)};
        for (const auto& dependency : vertex.dependencies)
        {
            keys.push_back(NormalizePathKey(dependency));
        }
        for (const auto& dependency : pixel.dependencies)
        {
            keys.push_back(NormalizePathKey(dependency));
        }
        std::ranges::sort(keys);
        const auto duplicates = std::ranges::unique(keys);
        keys.erase(duplicates.begin(), duplicates.end());
        return keys;
    }

    Result<PipelineHandle> PipelineCache::GetOrCreate(const GraphicsPipelineDesc& desc, const ShaderBinary& vertex,
                                                      const ShaderBinary& pixel)
    {
        std::string key = MakeKey(desc);
        if (const auto found = this->handles.find(key); found != this->handles.end())
        {
            return found->second;
        }
        auto pipeline = GraphicsPipelineState::Create(this->device, this->root, vertex, pixel, desc.format);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        const PipelineHandle handle{static_cast<uint32_t>(this->entries.size())};
        this->entries.push_back(Entry{desc, std::move(*pipeline), MakeWatchedKeys(desc, vertex, pixel)});
        this->handles.emplace(std::move(key), handle);
        return handle;
    }

    std::optional<PipelineHandle> PipelineCache::Find(const GraphicsPipelineDesc& desc) const
    {
        const auto found = this->handles.find(MakeKey(desc));
        if (found == this->handles.end())
        {
            return std::nullopt;
        }
        return found->second;
    }

    const GraphicsPipelineState& PipelineCache::Get(PipelineHandle handle) const
    {
        Check(handle.index < this->entries.size(), "PipelineCache に無い handle");
        return *this->entries[handle.index].pipeline;
    }

    const GraphicsPipelineDesc& PipelineCache::GetDesc(PipelineHandle handle) const
    {
        Check(handle.index < this->entries.size(), "PipelineCache に無い handle");
        return this->entries[handle.index].desc;
    }

    std::vector<PipelineHandle> PipelineCache::FindAffected(std::span<const std::string> changed_paths) const
    {
        std::vector<PipelineHandle> affected;
        if (changed_paths.empty())
        {
            return affected;
        }
        std::vector<std::string> changed_keys;
        for (const auto& path : changed_paths)
        {
            changed_keys.push_back(NormalizePathKey(path));
        }
        for (const auto& [index, entry] : std::views::enumerate(this->entries))
        {
            const bool is_affected = std::ranges::any_of(changed_keys, [&entry](const std::string& changed) {
                return std::ranges::find(entry.watched_keys, changed) != entry.watched_keys.end();
            });
            if (is_affected)
            {
                affected.push_back(PipelineHandle{static_cast<uint32_t>(index)});
            }
        }
        return affected;
    }

    Result<void> PipelineCache::Replace(PipelineHandle handle, const ShaderBinary& vertex, const ShaderBinary& pixel)
    {
        Check(handle.index < this->entries.size(), "PipelineCache に無い handle");
        Entry& entry = this->entries[handle.index];
        auto pipeline = GraphicsPipelineState::Create(this->device, this->root, vertex, pixel, entry.desc.format);
        if (!pipeline)
        {
            return std::unexpected(pipeline.error());
        }
        // 前の PSO を、まだ実行中のコマンドが使っているかもしれない。差し替えは編集のときだけなので、GPU
        // が終えるのを待つ。
        if (const auto waited = this->device.WaitForIdle(); !waited)
        {
            return std::unexpected(waited.error());
        }
        entry.pipeline = std::move(*pipeline);
        entry.watched_keys = MakeWatchedKeys(entry.desc, vertex, pixel);
        return {};
    }

    uint32_t PipelineCache::GetCount() const noexcept
    {
        return static_cast<uint32_t>(this->entries.size());
    }
}
