#include "pch.h"
#include "Asset/AssetCache.h"

#include "Core/Assert.h"
#include "Core/Log.h"

namespace SDEngine::Asset
{
    size_t AssetKeyHash::operator()(const AssetKey& key) const noexcept
    {
        const size_t guid_hash = AssetGuidHash{}(key.guid);
        const size_t file_hash = std::hash<int64_t>{}(key.file_id);
        return guid_hash ^ (file_hash + 0x9e3779b97f4a7c15ull + (guid_hash << 6) + (guid_hash >> 2));
    }

    AssetHandle::AssetHandle(AssetCache& owner, const AssetKey& asset_key) : cache(&owner), key(asset_key)
    {
        this->cache->AddRef(this->key);
    }

    AssetHandle::AssetHandle(const AssetHandle& other) : cache(other.cache), key(other.key)
    {
        if (this->cache != nullptr)
        {
            this->cache->AddRef(this->key);
        }
    }

    AssetHandle::AssetHandle(AssetHandle&& other) noexcept : cache(other.cache), key(other.key)
    {
        other.cache = nullptr;
    }

    AssetHandle& AssetHandle::operator=(const AssetHandle& other)
    {
        if (this != &other)
        {
            // 先に増やしてから手放す。同じアセットへの代入で、一瞬 0 にならないように。
            AssetHandle copy(other);
            *this = std::move(copy);
        }
        return *this;
    }

    AssetHandle& AssetHandle::operator=(AssetHandle&& other) noexcept
    {
        if (this != &other)
        {
            this->Release();
            this->cache = other.cache;
            this->key = other.key;
            other.cache = nullptr;
        }
        return *this;
    }

    AssetHandle::~AssetHandle()
    {
        this->Release();
    }

    bool AssetHandle::IsValid() const noexcept
    {
        return this->cache != nullptr;
    }

    const AssetKey& AssetHandle::GetKey() const noexcept
    {
        return this->key;
    }

    std::shared_ptr<const void> AssetHandle::GetData() const
    {
        return this->cache != nullptr ? this->cache->GetData(this->key) : nullptr;
    }

    void AssetHandle::Release() noexcept
    {
        if (this->cache != nullptr)
        {
            this->cache->ReleaseRef(this->key);
            this->cache = nullptr;
        }
    }

    AssetCache::AssetCache(NowFunction now_function, std::chrono::seconds keep)
        : now(std::move(now_function)), keep_time(keep)
    {
    }

    AssetCache::~AssetCache() = default;

    void AssetCache::SetMemoryBudget(uint64_t bytes) noexcept
    {
        this->memory_budget = bytes;
    }

    AssetCache::Clock::time_point AssetCache::GetNow() const
    {
        return this->now ? this->now() : Clock::now();
    }

    AssetHandle AssetCache::Acquire(const AssetKey& key, uint64_t fingerprint, const Loader& loader)
    {
        const auto found = this->entries.find(key);
        if (found != this->entries.end() && found->second.fingerprint == fingerprint)
        {
            return AssetHandle(*this, key);
        }

        LoadedAsset loaded = loader();
        if (!loaded.data)
        {
            return {};
        }
        const bool is_new = found == this->entries.end();
        Entry& entry = this->entries[key];
        entry.data = std::move(loaded.data);
        entry.byte_size = loaded.byte_size;
        entry.fingerprint = fingerprint;
        if (is_new)
        {
            entry.zero_since = this->GetNow();
        }
        ++this->total_load_count;
        const uint32_t count = ++this->load_counts[key];
        // 統合テストが、全体送り直しで読み込みが増えないことを、この行の数で確かめる（FR-EDT-14）。
        LogInfo(
            std::format("[AssetCache] 読み込み guid={} fileID={} 回数={}", key.guid.ToString(), key.file_id, count));
        return AssetHandle(*this, key);
    }

    uint32_t AssetCache::Collect()
    {
        const Clock::time_point current = this->GetNow();
        uint32_t removed = 0;
        uint64_t zero_bytes = 0;
        for (auto it = this->entries.begin(); it != this->entries.end();)
        {
            const Entry& entry = it->second;
            if (entry.ref_count == 0 && current - entry.zero_since >= this->keep_time)
            {
                it = this->entries.erase(it);
                ++removed;
                continue;
            }
            if (entry.ref_count == 0)
            {
                zero_bytes += entry.byte_size;
            }
            ++it;
        }

        while (this->memory_budget != 0 && zero_bytes > this->memory_budget)
        {
            auto oldest = this->entries.end();
            for (auto it = this->entries.begin(); it != this->entries.end(); ++it)
            {
                if (it->second.ref_count == 0 &&
                    (oldest == this->entries.end() || it->second.zero_since < oldest->second.zero_since))
                {
                    oldest = it;
                }
            }
            if (oldest == this->entries.end())
            {
                break;
            }
            zero_bytes -= oldest->second.byte_size;
            this->entries.erase(oldest);
            ++removed;
        }
        return removed;
    }

    bool AssetCache::Contains(const AssetKey& key) const
    {
        return this->entries.contains(key);
    }

    uint32_t AssetCache::GetRefCount(const AssetKey& key) const
    {
        const auto found = this->entries.find(key);
        return found != this->entries.end() ? found->second.ref_count : 0;
    }

    uint32_t AssetCache::GetEntryCount() const noexcept
    {
        return static_cast<uint32_t>(this->entries.size());
    }

    uint32_t AssetCache::GetTotalLoadCount() const noexcept
    {
        return this->total_load_count;
    }

    uint32_t AssetCache::GetLoadCount(const AssetKey& key) const
    {
        const auto found = this->load_counts.find(key);
        return found != this->load_counts.end() ? found->second : 0;
    }

    void AssetCache::AddRef(const AssetKey& key)
    {
        const auto found = this->entries.find(key);
        Check(found != this->entries.end(), "AssetCache にないアセットの参照を増やした");
        ++found->second.ref_count;
    }

    void AssetCache::ReleaseRef(const AssetKey& key) noexcept
    {
        const auto found = this->entries.find(key);
        if (found == this->entries.end() || found->second.ref_count == 0)
        {
            // 参照の数が負になるのはバグ。デストラクタから呼ぶので、例外にせず止める。
            Check(false, "AssetCache の参照の数が負になった");
            return;
        }
        if (--found->second.ref_count == 0)
        {
            found->second.zero_since = this->GetNow();
        }
    }

    std::shared_ptr<const void> AssetCache::GetData(const AssetKey& key) const
    {
        const auto found = this->entries.find(key);
        return found != this->entries.end() ? found->second.data : nullptr;
    }
}
