#include "pch.h"

#include "RenderPipeline/Debug/PostTaaDebugSettings.h"

#include <array>
#include <string>
#include <string_view>

#include "Core/DebugPanel.h"
#include "RenderPipeline/Debug/DebugViewSettings.h"

// 「Post / TAA」パネル。TAA の入力と履歴の棄却の表示を 1 つの Enum で選び、露出のヒストグラムとジッタの固定を
// bool で切り替える。現在の EV100 を読み取り専用で出す。view は Scene View のデバッグ表示と同じ値を読み書きし、
// ほかのパネルの値（Albedo など）のときは None を表示する。
// 表示名は URP の Rendering Debugger（DebugFullScreenMode などの項目名）に合わせたつもりだが、
// URP のソースで確かめていない（版と取得日の記録なし。確かめたらここに書く）。
namespace SDEngine::RenderPipeline
{
    namespace
    {
        DebugViewSettings* post_taa_settings = nullptr;
        int32_t post_taa_view_id = 0;
    }

    void SetPostTaaDebugPanelSource(DebugViewSettings* settings, int32_t view_id)
    {
        post_taa_settings = settings;
        post_taa_view_id = view_id;
    }

    namespace
    {
        struct PostTaaItem
        {
            std::string_view id;
            std::string_view label;
            DebugViewMode mode;
        };

        constexpr std::array<PostTaaItem, 3> POST_TAA_ITEMS{
            {{"none", "None", DebugViewMode::None},
             {"motion_vectors", "Motion Vectors", DebugViewMode::MotionVectors},
             {"taa_history_rejection", "TAA History Rejection", DebugViewMode::TaaHistoryRejection}}};

        class PostTaaDebugPanel final : public IDebugPanel
        {
          public:
            void Describe(DebugPanelBuilder& builder) override
            {
                builder.SetName("Post / TAA");
                std::array<std::string_view, POST_TAA_ITEMS.size()> ids{};
                std::array<std::string_view, POST_TAA_ITEMS.size()> labels{};
                for (size_t i = 0; i < POST_TAA_ITEMS.size(); ++i)
                {
                    ids[i] = POST_TAA_ITEMS[i].id;
                    labels[i] = POST_TAA_ITEMS[i].label;
                }
                builder.AddEnum(
                    "view", "PostTaaDebugView", ids, labels,
                    {.tooltip = "TAA の入力と履歴の棄却を表示する。Material、Lighting の表示と同時には選べない"});
                builder.AddBool("exposureHistogram",
                                {.tooltip = "露出のヒストグラムを最終出力の下に重ねる（Scene View とヘッドレスだけ）"});
                builder.AddBool("freezeJitter", {.tooltip = "TAA のジッタを 0 に固定する。TAA は掛け続ける"});
                builder.AddReadOnlyValue("ev100", "float", {.unit = "EV100", .tooltip = "現在の露出"});
            }

            void WriteValues(DebugValueWriter& writer) override
            {
                const PostTaaDebugSettings& settings = GetPostTaaDebugSettings();
                writer.Set("exposureHistogram", settings.show_exposure_histogram);
                writer.Set("freezeJitter", settings.freeze_jitter);
                writer.Set("ev100", settings.exposure_ev100);
                if (post_taa_settings == nullptr)
                {
                    return;
                }
                const DebugViewMode current = post_taa_settings->GetDebugViewMode(post_taa_view_id);
                std::string_view label = "None";
                for (const PostTaaItem& item : POST_TAA_ITEMS)
                {
                    if (item.mode == current)
                    {
                        label = item.label;
                    }
                }
                writer.Set("view", std::string(label));
            }

            bool SetWidget(std::string_view widget_id, const nlohmann::json& value) override
            {
                PostTaaDebugSettings& settings = GetPostTaaDebugSettings();
                if (widget_id == "exposureHistogram" || widget_id == "freezeJitter")
                {
                    if (!value.is_boolean())
                    {
                        return false;
                    }
                    bool& target =
                        widget_id == "exposureHistogram" ? settings.show_exposure_histogram : settings.freeze_jitter;
                    target = value.get<bool>();
                    return true;
                }
                if (widget_id != "view" || !value.is_string() || post_taa_settings == nullptr)
                {
                    return false;
                }
                // ID（--debug-widget）と表示名（エディタ）のどちらも受け付ける。
                const std::string text = value.get<std::string>();
                for (const PostTaaItem& item : POST_TAA_ITEMS)
                {
                    if (item.id == text || item.label == text)
                    {
                        post_taa_settings->SetDebugViewMode(post_taa_view_id, item.mode);
                        return true;
                    }
                }
                return false;
            }
        };

        SDENGINE_DEBUG_PANEL(PostTaaDebugPanel);
    }
}
