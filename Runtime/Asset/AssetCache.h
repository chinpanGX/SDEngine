#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>

#include "Asset/AssetGuid.h"

namespace SDEngine::Asset
{
    // アセットのキー。サブアセットは {guid, fileID}（D-CNV-09）。本体のアセットは file_id が 0。
    struct AssetKey
    {
        AssetGuid guid;
        int64_t file_id = 0;

        [[nodiscard]] bool operator==(const AssetKey&) const = default;
    };

    struct AssetKeyHash
    {
        [[nodiscard]] size_t operator()(const AssetKey& key) const noexcept;
    };

    class AssetCache;

    // 参照 1 つ。コピーで参照の数が増え、捨てると減る（コンポーネントや、ステージングのワールドが持つ）。
    // AssetCache より長く持たない。
    class AssetHandle
    {
      public:
        AssetHandle() = default;
        AssetHandle(const AssetHandle& other);
        AssetHandle(AssetHandle&& other) noexcept;
        AssetHandle& operator=(const AssetHandle& other);
        AssetHandle& operator=(AssetHandle&& other) noexcept;
        ~AssetHandle();

        [[nodiscard]] bool IsValid() const noexcept;
        [[nodiscard]] const AssetKey& GetKey() const noexcept;

        // 読み込んだ中身。Asset は型を知らないので、呼ぶ側が static_pointer_cast で型を戻す。
        [[nodiscard]] std::shared_ptr<const void> GetData() const;

      private:
        friend class AssetCache;

        AssetHandle(AssetCache& owner, const AssetKey& asset_key);
        void Release() noexcept;

        AssetCache* cache = nullptr;
        AssetKey key;
    };

    // 読み込んだアセットの中身と、メモリの見積り。
    struct LoadedAsset
    {
        std::shared_ptr<const void> data;
        uint64_t byte_size = 0;
    };

    // {guid, fileID} をキーにした参照カウントつきのキャッシュ（21_通信と同期 3.4 節、N-21-06）。
    // 全体送り直しで、新しいワールドの参照を先に増やしてから古いワールドを捨てれば、両方に参照されるアセットは
    // 数が 0 にならず、読み込まれたまま残る。メインスレッドだけで使う。
    // CPU 側のデータだけを持つ。GPU のリソースの解放（フェンスを待つ）は、GPU に転送する RenderPipeline の側が行う。
    class AssetCache
    {
      public:
        using Clock = std::chrono::steady_clock;
        using NowFunction = std::function<Clock::time_point()>;
        // 読めなかったときは data が null。
        using Loader = std::function<LoadedAsset()>;

        // 参照が 0 になってから残す長さ（暫定値（案）30 秒。Undo の見当）。
        static constexpr std::chrono::seconds DEFAULT_KEEP_TIME{30};

        // now は、参照が 0 になった時刻と、Collect の判定に使う時計（テストが進める）。空なら steady_clock。
        explicit AssetCache(NowFunction now_function = {}, std::chrono::seconds keep = DEFAULT_KEEP_TIME);
        AssetCache(const AssetCache&) = delete;
        AssetCache& operator=(const AssetCache&) = delete;
        ~AssetCache();

        // 0 は予算なし。参照が 0 のアセットの byte_size の合計が予算を超えたら、Collect が古い順に捨てる。
        void SetMemoryBudget(uint64_t bytes) noexcept;

        // 持っていて fingerprint が同じなら、読み込まずに参照を増やす（ホットリロードや全体送り直しで同じ内容を
        // 読み直さない）。持っていないか fingerprint が違えば loader で読み、読み込み回数を増やして、GUID と回数を
        // ログに 1 行書く。読めなかったときは、無効な AssetHandle を返す（何も持たない）。
        [[nodiscard]] AssetHandle Acquire(const AssetKey& key, uint64_t fingerprint, const Loader& loader);

        // 参照が 0 で、残す長さを過ぎたアセットと、予算を超えた分を捨てる。捨てた数を返す。
        uint32_t Collect();

        [[nodiscard]] bool Contains(const AssetKey& key) const;
        [[nodiscard]] uint32_t GetRefCount(const AssetKey& key) const;
        [[nodiscard]] uint32_t GetEntryCount() const noexcept;

        // 読み込んだ回数の合計と、キーごとの回数（読み込み直しを含む。捨てて読み直したときも足す）。
        [[nodiscard]] uint32_t GetTotalLoadCount() const noexcept;
        [[nodiscard]] uint32_t GetLoadCount(const AssetKey& key) const;

      private:
        friend class AssetHandle;

        struct Entry
        {
            std::shared_ptr<const void> data;
            uint64_t byte_size = 0;
            uint64_t fingerprint = 0;
            uint32_t ref_count = 0;
            Clock::time_point zero_since;
        };

        void AddRef(const AssetKey& key);
        void ReleaseRef(const AssetKey& key) noexcept;
        [[nodiscard]] std::shared_ptr<const void> GetData(const AssetKey& key) const;
        [[nodiscard]] Clock::time_point GetNow() const;

        NowFunction now;
        std::chrono::seconds keep_time;
        uint64_t memory_budget = 0;
        std::unordered_map<AssetKey, Entry, AssetKeyHash> entries;
        // 捨てたアセットの分も数えるので、entries とは別に持つ。
        std::unordered_map<AssetKey, uint32_t, AssetKeyHash> load_counts;
        uint32_t total_load_count = 0;
    };
}
