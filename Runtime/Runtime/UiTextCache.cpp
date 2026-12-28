#include "Runtime/UiTextCache.h"

#include <bit>
#include <format>
#include <utility>

#include "Asset/Font/FontLibrary.h"
#include "Core/Log.h"
#include "Scene/UI/Text.h"

namespace SDEngine
{
    namespace
    {
        // Scene の列挙を、番号のまま Asset の列挙に写す。番号がずれたら、ここで止める。
        template <typename Target, typename Source> constexpr bool IsSameValue(Target target, Source source)
        {
            return static_cast<int64_t>(target) == static_cast<int64_t>(source);
        }
        static_assert(IsSameValue(Asset::TextHorizontalAlignment::Left, Scene::TextHorizontalAlignment::Left));
        static_assert(IsSameValue(Asset::TextHorizontalAlignment::Center, Scene::TextHorizontalAlignment::Center));
        static_assert(IsSameValue(Asset::TextHorizontalAlignment::Right, Scene::TextHorizontalAlignment::Right));
        static_assert(IsSameValue(Asset::TextVerticalAlignment::Top, Scene::TextVerticalAlignment::Top));
        static_assert(IsSameValue(Asset::TextVerticalAlignment::Middle, Scene::TextVerticalAlignment::Middle));
        static_assert(IsSameValue(Asset::TextVerticalAlignment::Bottom, Scene::TextVerticalAlignment::Bottom));
        static_assert(IsSameValue(Asset::TextOverflow::Overflow, Scene::TextOverflow::Overflow));
        static_assert(IsSameValue(Asset::TextOverflow::Truncate, Scene::TextOverflow::Truncate));
        static_assert(IsSameValue(Asset::TextOverflow::Ellipsis, Scene::TextOverflow::Ellipsis));

        // NaN どうしも同じとみなす（== で比べると、NaN の値で毎フレーム並べ直すため）。
        bool IsSameBits(float left, float right) noexcept
        {
            return std::bit_cast<uint32_t>(left) == std::bit_cast<uint32_t>(right);
        }
    }

    std::shared_ptr<const Asset::TextLayoutResult> UiTextCache::Find(const Guid& entity, const Scene::Text& text,
                                                                     Vector2 size, Asset::FontLibrary& fonts)
    {
        // 毎フレーム引く。差し替わったフォントは番号が変わるので、下の比べで並べ直しになる。
        std::shared_ptr<const Asset::FontFace> font = fonts.Resolve(text.font);
        std::shared_ptr<const Asset::FontFace> fallback = fonts.Resolve(AssetRef{});
        if (!font || !fallback)
        {
            return nullptr;
        }
        const auto horizontal = static_cast<Asset::TextHorizontalAlignment>(text.horizontal_alignment);
        const auto vertical = static_cast<Asset::TextVerticalAlignment>(text.vertical_alignment);
        const auto overflow = static_cast<Asset::TextOverflow>(text.overflow);

        const auto [position, is_new] = this->entries.try_emplace(entity);
        Entry& entry = position->second;
        entry.is_used = true;
        if (!is_new && entry.text == text.text && entry.font_id == font->GetId() &&
            entry.fallback_id == fallback->GetId() && IsSameBits(entry.font_size, text.font_size) &&
            IsSameBits(entry.size.x, size.x) && IsSameBits(entry.size.y, size.y) && entry.horizontal == horizontal &&
            entry.vertical == vertical && entry.wrap == text.wrap && entry.overflow == overflow &&
            IsSameBits(entry.line_spacing, text.line_spacing))
        {
            return entry.layout;
        }
        entry.text = text.text;
        entry.font_id = font->GetId();
        entry.fallback_id = fallback->GetId();
        entry.font_size = text.font_size;
        entry.size = size;
        entry.horizontal = horizontal;
        entry.vertical = vertical;
        entry.wrap = text.wrap;
        entry.overflow = overflow;
        entry.line_spacing = text.line_spacing;

        ++this->layout_count;
        auto result = this->layouter.Layout(text.text, Asset::TextLayoutDesc{.font = std::move(font),
                                                                             .fallback_font = std::move(fallback),
                                                                             .font_size = text.font_size,
                                                                             .width = size.x,
                                                                             .height = size.y,
                                                                             .horizontal = horizontal,
                                                                             .vertical = vertical,
                                                                             .wrap = text.wrap,
                                                                             .overflow = overflow,
                                                                             .line_spacing = text.line_spacing});
        if (!result)
        {
            // 失敗も覚えるので、同じ値のあいだは、ここに 1 回だけ来る。
            LogWarning("UI", std::format("Text の字を並べられない: 0x{:08X}", static_cast<uint32_t>(result.error())));
            entry.layout = nullptr;
            return nullptr;
        }
        entry.layout = std::make_shared<const Asset::TextLayoutResult>(std::move(*result));
        return entry.layout;
    }

    float UiTextCache::MeasureWidth(const Guid& entity, const Scene::Text& text, Asset::FontLibrary& fonts)
    {
        return this->Measure(entity, text, std::nullopt, fonts);
    }

    float UiTextCache::MeasureHeight(const Guid& entity, const Scene::Text& text, float width,
                                     Asset::FontLibrary& fonts)
    {
        return this->Measure(entity, text, width, fonts);
    }

    float UiTextCache::Measure(const Guid& entity, const Scene::Text& text, std::optional<float> width,
                               Asset::FontLibrary& fonts)
    {
        std::shared_ptr<const Asset::FontFace> font = fonts.Resolve(text.font);
        std::shared_ptr<const Asset::FontFace> fallback = fonts.Resolve(AssetRef{});
        if (!font || !fallback)
        {
            // 引けないことは FontLibrary が覚えるので、ここでは控えを作らない。
            return 0.0f;
        }

        const auto [position, is_new] = this->measures.try_emplace(entity);
        MeasureEntry& entry = position->second;
        entry.is_used = true;
        const bool is_same = !is_new && entry.text == text.text && entry.font_id == font->GetId() &&
                             entry.fallback_id == fallback->GetId() && IsSameBits(entry.font_size, text.font_size) &&
                             entry.wrap == text.wrap && IsSameBits(entry.line_spacing, text.line_spacing);
        if (!is_same)
        {
            entry.text = text.text;
            entry.font_id = font->GetId();
            entry.fallback_id = fallback->GetId();
            entry.font_size = text.font_size;
            entry.wrap = text.wrap;
            entry.line_spacing = text.line_spacing;
            entry.has_width = false;
            entry.has_height = false;
        }
        const bool is_height = width.has_value();
        if (!is_height && entry.has_width)
        {
            return entry.width;
        }
        // 折り返さないときは、幅が変わっても高さは同じ。
        if (is_height && entry.has_height && (!text.wrap || IsSameBits(entry.height_width, *width)))
        {
            return entry.height;
        }

        ++this->measure_count;
        // 四角の高さで切らずに、全部の行を数える。揃えは大きさに効かない。
        const auto result =
            this->layouter.Layout(text.text, Asset::TextLayoutDesc{.font = std::move(font),
                                                                   .fallback_font = std::move(fallback),
                                                                   .font_size = text.font_size,
                                                                   .width = is_height ? *width : 0.0f,
                                                                   .height = 0.0f,
                                                                   .horizontal = Asset::TextHorizontalAlignment::Left,
                                                                   .vertical = Asset::TextVerticalAlignment::Top,
                                                                   .wrap = is_height && text.wrap,
                                                                   .overflow = Asset::TextOverflow::Overflow,
                                                                   .line_spacing = text.line_spacing});
        if (!result)
        {
            // 失敗も 0 で覚えるので、同じ値のあいだは、ここに 1 回だけ来る。
            LogWarning("UI", std::format("Text の字を並べられない: 0x{:08X}", static_cast<uint32_t>(result.error())));
        }
        if (is_height)
        {
            entry.has_height = true;
            entry.height_width = *width;
            entry.height = result ? result->preferred_size.y : 0.0f;
            return entry.height;
        }
        entry.has_width = true;
        entry.width = result ? result->preferred_size.x : 0.0f;
        return entry.width;
    }

    void UiTextCache::BeginFrame()
    {
        for (auto& [guid, entry] : this->entries)
        {
            entry.is_used = false;
        }
    }

    void UiTextCache::EndFrame()
    {
        std::erase_if(this->entries, [](const auto& pair) { return !pair.second.is_used; });
        std::erase_if(this->measures, [](const auto& pair) { return !pair.second.is_used; });
        // 配置は次の BeginFrame より前に測るので、印はここで戻す。
        for (auto& [guid, entry] : this->measures)
        {
            entry.is_used = false;
        }
    }

    uint32_t UiTextCache::GetMeasureCount() const noexcept
    {
        return this->measure_count;
    }

    uint32_t UiTextCache::GetLayoutCount() const noexcept
    {
        return this->layout_count;
    }
}
