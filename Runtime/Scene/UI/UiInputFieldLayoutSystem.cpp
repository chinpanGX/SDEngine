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
#include "Scene/UI/UiHitTest.h"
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
        // 変換中の文字の下線の太さ。字の大きさに掛ける。1 より細くしない。
        constexpr float UNDERLINE_THICKNESS_RATIO = 0.05f;
        // 変換している文節の下線は、ほかの何倍の太さにするか。
        constexpr float TARGET_UNDERLINE_SCALE = 2.0f;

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

        // 文字の範囲の四角を、行ごとに 1 つ作る。origin は、ずらしたあとの、字の並びの原点。
        // height が 0 以下なら行の高さ。0 より大きければ、行の下端からその高さ（下線）。
        void AddLineRects(std::vector<UiRect>& selections, const Asset::TextCaretMap& map, TextRange selection,
                          Vector2 origin, float height)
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
                                          .size = {end - begin, height > 0.0f ? height : line.top - line.bottom}});
                }
            }
        }
    }

    SDENGINE_SYSTEM(UiInputFieldLayoutSystem, FrameTiming::Presentation, .after = {"UiLayoutSystem"},
                    .run_mode = SystemRunMode::Always)

    bool UiInputFieldLayoutSystem::UpdateLayout(UiInputFieldDraw& draw, const InputField& field, const Text& text,
                                                Vector2 size, std::string_view composition, TextRange replaced)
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
        const bool is_text_changed = !draw.layout_inputs || draw.layout_inputs->text != field.text ||
                                     draw.layout_inputs->composition != composition ||
                                     (!composition.empty() && draw.layout_inputs->replaced != replaced);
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
        inputs.composition = composition;
        inputs.replaced = replaced;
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
        if (!composition.empty())
        {
            // 選択の文字は、表示だけから除く。スクリプトが同じフレームに文字を短くしていても、外を読まない。
            const size_t begin = std::min<size_t>(replaced.begin, field.text.size());
            const size_t end = std::clamp<size_t>(replaced.end, begin, field.text.size());
            this->composed.assign(field.text, 0, begin);
            this->composed.append(composition);
            this->composed.append(field.text, end);
            shown = this->composed;
        }
        if (is_password)
        {
            // 変換中の文字も伏せる。つないだあとの全体を、見た目の 1 字に 1 つの「●」に替える。
            FindCharacterBoundaries(shown, this->boundaries);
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
                                               float unscaled_delta_seconds, TextInputRequest* request)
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
        draw.underlines.clear();
        draw.caret.reset();
        const bool is_editing = IsEditing(entity);
        // 変換中は、選択の所に変換中の文字を出す。並びの位置は、選択の前 + 変換中の文字 + 選択の後ろの位置。
        std::string_view composition;
        TextRange replaced;
        if (is_editing)
        {
            const InputFieldState& state = entity.Read<InputFieldState>();
            composition = state.composition;
            replaced = composition.empty() ? TextRange{} : state.editor.GetSelection();
        }
        const Text& text = text_entity->Read<Text>();
        const bool is_text_changed = this->UpdateLayout(draw, field, text, rect.size, composition, replaced);

        Asset::TextCaretPosition caret_position;
        TextRange selection;
        TextRange target;
        float blink_seconds = 0.0f;
        if (is_editing)
        {
            InputFieldState& state = entity.Get<InputFieldState>();
            if (composition.empty())
            {
                caret_position = state.editor.GetCaret();
                selection = state.editor.GetSelection();
            }
            else
            {
                caret_position = {.offset = replaced.begin + state.composition_cursor};
                target = {.begin = replaced.begin + state.composition_target.begin,
                          .end = replaced.begin + state.composition_target.end};
            }
            const bool restarts = !draw.was_editing || is_text_changed || caret_position != draw.previous_caret ||
                                  selection != draw.previous_selection || state.is_composition_received;
            state.is_composition_received = false;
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
        const Vector2 origin{rect.min.x + draw.offset.x, rect.min.y + draw.offset.y};
        if (selection.begin < selection.end)
        {
            AddLineRects(draw.selections, map, selection, origin, 0.0f);
        }
        if (!composition.empty())
        {
            const float thin = std::max(1.0f, text.font_size * UNDERLINE_THICKNESS_RATIO);
            const uint32_t begin = replaced.begin;
            const uint32_t end = begin + static_cast<uint32_t>(composition.size());
            if (target.begin < target.end)
            {
                AddLineRects(draw.underlines, map, {begin, target.begin}, origin, thin);
                AddLineRects(draw.underlines, map, target, origin, thin * TARGET_UNDERLINE_SCALE);
                AddLineRects(draw.underlines, map, {target.end, end}, origin, thin);
            }
            else
            {
                AddLineRects(draw.underlines, map, {begin, end}, origin, thin);
            }
        }
        // 右揃えの短い文字と空の欄では、カーソルが枠の右端の外に出るので、四角だけを枠の中に戻す。
        const float x = fits_width ? std::min(caret.x, rect.size.x - CARET_WIDTH) : caret.x;
        const UiRect caret_rect{.min = {origin.x + x, origin.y + caret.bottom},
                                .size = {CARET_WIDTH, caret.top - caret.bottom}};
        if (shows_caret && std::fmod(blink_seconds, BLINK_HALF_SECONDS * 2.0f) < BLINK_HALF_SECONDS)
        {
            draw.caret = caret_rect;
        }
        if (request != nullptr)
        {
            // 候補の窓は Windows が描く。点滅で消えている間も、カーソルの所に出す。
            const UiLayoutResult& layout = text_entity->Read<UiLayoutResult>();
            const std::optional<Vector2> screen_top =
                LocalToScreen(scene, layout, {caret_rect.min.x, caret_rect.min.y + caret_rect.size.y});
            const std::optional<Vector2> screen_bottom = LocalToScreen(scene, layout, caret_rect.min);
            // カメラに映らないときは、窓が画面の端へ飛ばないように、前の位置のままにする。
            if (screen_top && screen_bottom)
            {
                const UiScreenSize screen = scene.GetUiScreenSize();
                const UiInputRect input_rect = scene.GetUiInputRect();
                const Float2 top = ScreenToInput(*screen_top, input_rect, screen);
                const Float2 bottom = ScreenToInput(*screen_bottom, input_rect, screen);
                request->caret_x = static_cast<int32_t>(std::lround(top.x));
                request->caret_y = static_cast<int32_t>(std::lround(top.y));
                request->caret_height =
                    static_cast<int32_t>(std::lround(std::hypot(bottom.x - top.x, bottom.y - top.y)));
            }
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
        TextInputRequest* request = context.play_input != nullptr ? &context.play_input->text_input_request : nullptr;
        scene.ForEach<InputField>([this, &scene, shows_caret, unscaled_delta_seconds, request](Entity entity) {
            this->UpdateField(scene, entity, shows_caret, unscaled_delta_seconds, request);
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
