#include "pch.h"
#include "Scene/UI/UiInputFieldLayoutSystem.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <utility>

#include "Asset/Font/FontLibrary.h"
#include "Core/Log.h"
#include "Core/TextBoundary.h"
#include "Scene/PlayInput.h"
#include "Scene/Scene.h"
#include "Scene/SystemRegistry.h"
#include "Scene/UI/InputField.h"
#include "Scene/UI/InputFieldState.h"
#include "Scene/UI/Text.h"
#include "Scene/UI/UiFonts.h"
#include "Scene/UI/UiInputFieldDraw.h"
#include "Scene/UI/UiLayoutResult.h"

namespace SDEngine::Scene
{
    namespace
    {
        // UI の単位。
        constexpr float CARET_WIDTH = 2.0f;
        // 秒。出ている時間と消えている時間は同じ。
        constexpr float BLINK_HALF_SECONDS = 0.5f;
        constexpr std::string_view BULLET = "●";

        // NaN どうしも同じとみなす（== で比べると、NaN の値で毎フレーム並べ直すため）。
        [[nodiscard]] bool IsSameBits(float left, float right) noexcept
        {
            return std::bit_cast<uint32_t>(left) == std::bit_cast<uint32_t>(right);
        }

        // 前の値から、カーソルが枠に入る所まで、最小だけ動かす。中身の端より先は見せない。
        // caret_min と caret_max、content_min と content_max は、ずらす前の位置。中身は枠より長いこと。
        [[nodiscard]] float KeepCaretInside(float previous, float frame, float caret_min, float caret_max,
                                            float content_min, float content_max) noexcept
        {
            float offset = std::min(previous, frame - caret_max);
            offset = std::max(offset, -caret_min);
            return std::clamp(offset, frame - content_max, -content_min);
        }

        // 選択の四角を、行ごとに 1 つ作る。origin は、Text Component の四角の左下。
        void AddSelections(std::vector<UiRect>& selections, const Asset::TextCaretMap& map, TextRange selection,
                           Vector2 origin)
        {
            for (const Asset::TextCaretLine& line : map.lines)
            {
                if (selection.end <= map.stops[line.first].offset || selection.begin >= map.stops[line.last].offset)
                {
                    continue;
                }
                float begin = map.stops[line.first].x;
                float end = begin;
                for (uint32_t index = line.first; index <= line.last; ++index)
                {
                    const Asset::TextCaretStop& stop = map.stops[index];
                    if (stop.offset <= selection.begin)
                    {
                        begin = stop.x;
                    }
                    if (stop.offset <= selection.end)
                    {
                        end = stop.x;
                    }
                }
                if (end > begin)
                {
                    selections.push_back({.min = {origin.x + begin, origin.y + line.bottom},
                                          .size = {end - begin, line.top - line.bottom}});
                }
            }
        }
    }

    SDENGINE_SYSTEM(UiInputFieldLayoutSystem, FrameTiming::Presentation, .after = {"UiLayoutSystem"},
                    .run_mode = SystemRunMode::Always)

    bool UiInputFieldLayoutSystem::UpdateLayout(UiInputFieldDraw& draw, const InputField& field, const Text& text,
                                                Vector2 size)
    {
        Asset::FontLibrary* fonts = GetUiFonts();
        // 毎フレーム引く。差し替わったフォントは番号が変わるので、下の比べで並べ直しになる。
        std::shared_ptr<const Asset::FontFace> font = fonts != nullptr ? fonts->Resolve(text.font) : nullptr;
        std::shared_ptr<const Asset::FontFace> fallback = fonts != nullptr ? fonts->Resolve(AssetRef{}) : nullptr;
        if (!font || !fallback)
        {
            draw.layout = nullptr;
            draw.layout_inputs.reset();
            return false;
        }
        const bool is_password = field.content_type == InputContentType::Password;
        const bool wraps = field.line_type == InputLineType::MultiLine;
        const bool is_text_changed = !draw.layout_inputs || draw.layout_inputs->text != field.text;
        if (draw.layout_inputs)
        {
            const UiInputFieldDraw::LayoutInputs& previous = *draw.layout_inputs;
            if (!is_text_changed && previous.is_password == is_password && previous.font_id == font->GetId() &&
                previous.fallback_id == fallback->GetId() && IsSameBits(previous.font_size, text.font_size) &&
                IsSameBits(previous.size.x, size.x) && IsSameBits(previous.size.y, size.y) &&
                previous.horizontal == text.horizontal_alignment && previous.vertical == text.vertical_alignment &&
                previous.wrap == wraps && IsSameBits(previous.line_spacing, text.line_spacing))
            {
                return false;
            }
        }
        else
        {
            draw.layout_inputs.emplace();
        }
        UiInputFieldDraw::LayoutInputs& inputs = *draw.layout_inputs;
        inputs.text = field.text;
        inputs.is_password = is_password;
        inputs.font_id = font->GetId();
        inputs.fallback_id = fallback->GetId();
        inputs.font_size = text.font_size;
        inputs.size = size;
        inputs.horizontal = text.horizontal_alignment;
        inputs.vertical = text.vertical_alignment;
        inputs.wrap = wraps;
        inputs.line_spacing = text.line_spacing;

        std::string_view shown = field.text;
        if (is_password)
        {
            FindCharacterBoundaries(field.text, this->boundaries);
            this->masked.clear();
            for (size_t index = 1; index < this->boundaries.size(); ++index)
            {
                this->masked += BULLET;
            }
            shown = this->masked;
        }
        // Scene の列挙は、Asset の列挙と同じ番号にしてある。Text のコンポーネントは変えずに、折り返しと
        // はみ出しの扱いだけを、Input Field の値にする。
        auto result = this->layouter.Layout(
            shown,
            Asset::TextLayoutDesc{.font = std::move(font),
                                  .fallback_font = std::move(fallback),
                                  .font_size = text.font_size,
                                  .width = size.x,
                                  .height = size.y,
                                  .horizontal = static_cast<Asset::TextHorizontalAlignment>(text.horizontal_alignment),
                                  .vertical = static_cast<Asset::TextVerticalAlignment>(text.vertical_alignment),
                                  .wrap = wraps,
                                  .overflow = Asset::TextOverflow::Overflow,
                                  .line_spacing = text.line_spacing,
                                  .with_carets = true});
        if (!result)
        {
            // 失敗も覚えるので、同じ値のあいだは、ここに 1 回だけ来る。
            LogWarning("UI",
                       std::format("Input Field の字を並べられない: 0x{:08X}", static_cast<uint32_t>(result.error())));
            draw.layout = nullptr;
            return is_text_changed;
        }
        if (is_password)
        {
            // 並びの位置は、伏せた文字（1 字が 3 バイト）の位置で返る。元の文字列の位置に直す。
            // stops の添字は使わない。折り返しでは、同じ位置の stop が 2 つあるため。
            for (Asset::TextCaretStop& stop : result->carets.stops)
            {
                const size_t character = std::min<size_t>(stop.offset / BULLET.size(), this->boundaries.size() - 1);
                stop.offset = this->boundaries[character];
            }
        }
        draw.layout = std::make_shared<const Asset::TextLayoutResult>(std::move(*result));
        return is_text_changed;
    }

    void UiInputFieldLayoutSystem::UpdateField(Scene& scene, Entity entity, bool shows_caret,
                                               float unscaled_delta_seconds)
    {
        const InputField& field = entity.Read<InputField>();
        if (!field.enabled)
        {
            return;
        }
        const std::optional<Entity> text_entity = scene.FindEntity(field.text_component.guid);
        if (!text_entity || !text_entity->Has<UiInputFieldDraw>() || !text_entity->Has<Text>() ||
            !text_entity->Has<UiLayoutResult>())
        {
            return;
        }
        const UiRect rect = text_entity->Read<UiLayoutResult>().rect;
        UiInputFieldDraw& draw = text_entity->Get<UiInputFieldDraw>();
        draw.visited = true;
        draw.clip = rect;
        draw.selections.clear();
        draw.caret.reset();
        const bool is_text_changed = this->UpdateLayout(draw, field, text_entity->Read<Text>(), rect.size);

        const bool is_editing = IsEditing(entity);
        Asset::TextCaretPosition caret_position;
        TextRange selection;
        float blink_seconds = 0.0f;
        if (is_editing)
        {
            InputFieldState& state = entity.Get<InputFieldState>();
            caret_position = state.editor.GetCaret();
            selection = state.editor.GetSelection();
            const bool restarts = !draw.was_editing || is_text_changed || caret_position != draw.previous_caret ||
                                  selection != draw.previous_selection;
            state.blink_seconds = restarts ? 0.0f : state.blink_seconds + unscaled_delta_seconds;
            blink_seconds = state.blink_seconds;
            draw.previous_caret = caret_position;
            draw.previous_selection = selection;
        }
        draw.was_editing = is_editing;
        if (!draw.layout || draw.layout->carets.lines.empty())
        {
            draw.offset = {};
            return;
        }

        const Asset::TextCaretMap& map = draw.layout->carets;
        float content_left = map.stops[map.lines.front().first].x;
        float content_right = content_left;
        for (const Asset::TextCaretLine& line : map.lines)
        {
            content_left = std::min(content_left, map.stops[line.first].x);
            content_right = std::max(content_right, map.stops[line.last].x);
        }
        // カーソルが最後の字の右に出るので、その幅も中身に入れる。
        content_right += CARET_WIDTH;
        const float content_top = map.lines.front().top;
        const float content_bottom = map.lines.back().bottom;
        const Asset::TextCaretRect caret = Asset::GetCaretRect(map, caret_position);

        const bool fits_width = content_right - content_left <= rect.size.x;
        if (fits_width)
        {
            draw.offset.x = 0.0f;
        }
        else if (is_editing)
        {
            draw.offset.x = KeepCaretInside(draw.offset.x, rect.size.x, caret.x, caret.x + CARET_WIDTH, content_left,
                                            content_right);
        }
        else
        {
            draw.offset.x = -content_left;
        }
        // 1 行の欄は、縦にずらさない。
        if (field.line_type != InputLineType::MultiLine || content_top - content_bottom <= rect.size.y)
        {
            draw.offset.y = 0.0f;
        }
        else if (is_editing)
        {
            draw.offset.y =
                KeepCaretInside(draw.offset.y, rect.size.y, caret.bottom, caret.top, content_bottom, content_top);
        }
        else
        {
            draw.offset.y = rect.size.y - content_top;
        }

        if (!is_editing)
        {
            return;
        }
        if (selection.begin < selection.end)
        {
            AddSelections(draw.selections, map, selection, rect.min);
        }
        if (shows_caret && std::fmod(blink_seconds, BLINK_HALF_SECONDS * 2.0f) < BLINK_HALF_SECONDS)
        {
            // 右揃えの短い文字と空の欄では、カーソルが枠の右端の外に出るので、四角だけを枠の中に戻す。
            const float x = fits_width ? std::min(caret.x, rect.size.x - CARET_WIDTH) : caret.x;
            draw.caret = UiRect{.min = {rect.min.x + x, rect.min.y + caret.bottom},
                                .size = {CARET_WIDTH, caret.top - caret.bottom}};
        }
    }

    void UiInputFieldLayoutSystem::Update(SystemContext& context)
    {
        Scene& scene = context.scene;
        scene.ForEach<UiInputFieldDraw>([](Entity entity) { entity.Get<UiInputFieldDraw>().visited = false; });
        // 回している途中で付け外しすると並びが変わるので、集めてから変える。
        this->changed.clear();
        scene.ForEach<InputField>([this, &scene](Entity entity) {
            const InputField& field = entity.Read<InputField>();
            const std::optional<Entity> text = scene.FindEntity(field.text_component.guid);
            if (field.enabled && text && text->Has<Text>() && text->Has<UiLayoutResult>() &&
                !text->Has<UiInputFieldDraw>())
            {
                this->changed.push_back(text->GetGuid());
            }
        });
        for (const Guid& guid : this->changed)
        {
            // 2 つの Input Field が、同じ Text Component を指すことがある。
            if (const std::optional<Entity> text = scene.FindEntity(guid); text && !text->Has<UiInputFieldDraw>())
            {
                text->Add(UiInputFieldDraw{});
            }
        }

        const bool shows_caret = context.play_input != nullptr && context.play_input->readable;
        const float unscaled_delta_seconds = context.time.unscaled_delta_seconds;
        scene.ForEach<InputField>([this, &scene, shows_caret, unscaled_delta_seconds](Entity entity) {
            this->UpdateField(scene, entity, shows_caret, unscaled_delta_seconds);
        });

        this->changed.clear();
        scene.ForEach<UiInputFieldDraw>([this](Entity entity) {
            if (!entity.Read<UiInputFieldDraw>().visited)
            {
                this->changed.push_back(entity.GetGuid());
            }
        });
        for (const Guid& guid : this->changed)
        {
            scene.FindEntity(guid)->Remove<UiInputFieldDraw>();
        }
    }
}
