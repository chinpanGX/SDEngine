#pragma once

#include <cstdint>
#include <memory>

#include "Asset/Font/FontFace.h"
#include "Asset/Font/GlyphSdf.h"
#include "Core/Math.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/DescriptorHeap.h"

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class FrameResources;
}

namespace SDEngine::RenderPipeline
{
    struct GlyphAtlasOptions
    {
        // 1 枚のテクスチャの幅と高さ。
        uint32_t page_size = 2048;
        uint32_t max_pages = 3;
    };

    struct GlyphAtlasEntry
    {
        RenderHardwareInterface::DescriptorIndex srv_index = 0;
        // マスの左上のテクセルと、画像の大きさ。
        uint32_t x = 0;
        uint32_t y = 0;
        uint32_t width = 0;
        uint32_t height = 0;
        float texels_per_em = 0.0f;
        // 画像の左上の位置。字の基準点からの、em の値。
        Float2 top_left;
    };

    enum class GlyphWait : uint32_t
    {
        None,
        All,
    };

    // 字の距離の画像を、スレッドプールで作って 1 つのテクスチャに並べる。
    // コマンドを記録するスレッドだけで使う。1 フレームに Request、Update、Find の順で呼ぶ。
    // TaskScheduler のあるスレッドで使う。device、heap、frames より先に、GPU が使い終えてから壊す。
    class GlyphAtlas
    {
      public:
        // 1 枚に 1 字も入らない page_size と、0 の max_pages は E_INVALIDARG。
        [[nodiscard]] static Result<std::unique_ptr<GlyphAtlas>> Create(RenderHardwareInterface::Device& device,
                                                                        RenderHardwareInterface::DescriptorHeap& heap,
                                                                        RenderHardwareInterface::FrameResources& frames,
                                                                        const GlyphAtlasOptions& options = {});
        ~GlyphAtlas();
        GlyphAtlas(const GlyphAtlas&) = delete;
        GlyphAtlas& operator=(const GlyphAtlas&) = delete;

        // このフレームで使う字を知らせる。
        void Request(const std::shared_ptr<const Asset::FontFace>& font, uint32_t glyph_index);
        // 足りない字の生成を始め、できた字を GPU に送る。BeginFrame と EndFrame のあいだに呼ぶ。
        // All は、頼んだ字がそろうまで待つ。画像を撮るときに使う。
        // 失敗したときは、全部の字を捨てる。次に Request したフレームで作り直す。
        [[nodiscard]] Result<void> Update(GlyphWait wait);
        // まだ無い字、形の無い字、入らなかった字は nullptr。次の Update まで有効。
        [[nodiscard]] const GlyphAtlasEntry* Find(const Asset::GlyphKey& key) const;
        // 全部の字を捨てる。次に使うときに作り直す。
        void Clear();
        // 生成を始めた回数の合計。形の無い字と、失敗した字も数える。Clear で 0 に戻さない。
        [[nodiscard]] uint32_t GetGeneratedCount() const noexcept;
        // 生成が終わり、まだ Update が受け取っていない字の数。
        [[nodiscard]] uint32_t GetReadyCount() const;

      private:
        struct State;
        explicit GlyphAtlas(std::unique_ptr<State> state);

        std::unique_ptr<State> state;
    };
}
