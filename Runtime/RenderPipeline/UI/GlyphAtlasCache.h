#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "Asset/Font/GlyphSdf.h"

namespace SDEngine::RenderPipeline
{
    // どの字がアトラスのどのマスにあるかを覚える。GPU は使わない。1 つのスレッドだけで使う。
    // 1 フレームに、Request、Assign、Complete、EndFrame の順で呼ぶ。
    class GlyphAtlasCache
    {
      public:
        struct Assignment
        {
            Asset::GlyphKey key;
            uint32_t cell = 0;
            // 割り当てたときの世代。Clear のたびに変わるので、古い結果を見分けられる。
            uint32_t generation = 0;
            // このフレームで、何番目に新しく Request された字か（0 から）。
            uint32_t request_index = 0;
        };

        explicit GlyphAtlasCache(uint32_t capacity);

        // このフレームで使う字を知らせる。このフレームで初めて知らせた字なら、真を返す。
        bool Request(const Asset::GlyphKey& key);
        // Request した字のうち、マスの無い字に、Request の順でマスを割り当てる。新しく割り当てた分だけを返す。
        // 空いたマスが無ければ、最後に使ったフレームが一番古い字のマスを使う。
        // このフレームで Request した字と、作っている途中の字のマスは使わない。次の Assign まで有効。
        [[nodiscard]] std::span<const Assignment> Assign();
        // 作った結果を記録する。偽なら、割り当てはもう無効（Clear された）で、呼ぶ側は結果を捨てる。
        // 形の無い字もマスを持ち続ける。マスを空けると、割り当てる場所がスレッドの速さで変わるため。
        bool Complete(const Assignment& assignment, bool has_shape);
        // 完成していて形のある字だけ、マスの番号を返す。
        [[nodiscard]] std::optional<uint32_t> Find(const Asset::GlyphKey& key) const;
        // 直前の Assign で、マスの足りない字があったか。
        [[nodiscard]] bool HasOverflow() const noexcept;
        void EndFrame();
        // 全部のマスを空ける。このフレームで Request した字は、次の Assign で割り当て直す。
        void Clear();

      private:
        enum class CellState : uint8_t
        {
            Free,
            Pending,
            Ready,
            Shapeless,
        };

        struct Cell
        {
            Asset::GlyphKey key;
            uint64_t last_used_frame = 0;
            CellState state = CellState::Free;
        };

        [[nodiscard]] std::optional<uint32_t> TakeCell();

        std::vector<Cell> cells;
        std::unordered_map<Asset::GlyphKey, uint32_t, Asset::GlyphKeyHash> cell_of;
        // このフレームで Request した字（重なり無し、Request の順）。
        std::vector<Asset::GlyphKey> requested;
        // requested のうち、Request のときにマスが無かった字。同じ字を 2 回足さないために見る。
        std::vector<Asset::GlyphKey> missing;
        std::vector<Assignment> assigned;
        // 0 は「まだ使っていない」を表すので、1 から始める。
        uint64_t frame = 1;
        uint32_t generation = 0;
        bool has_overflow = false;
    };
}
