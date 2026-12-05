#include "pch.h"

#include "RenderPipeline/Debug/VolumeDebugPanel.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "Core/DebugPanel.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/TypeRegistry.h"
#include "RenderPipeline/RenderScene.h"
#include "RenderPipeline/Volume/VolumeBlendTrace.h"
#include "RenderPipeline/Volume/VolumeManager.h"
#include "RenderPipeline/Volume/VolumeProfile.h"
#include "RenderPipeline/Volume/VolumeStack.h"
#include "RenderPipeline/Volume/VolumeValueText.h"

// 「Volume」パネル。Rendering Debugger の登録の仕組みに、このファイル 1 つで足す。
// 選んだ Camera に影響している Volume（Volume Mask を通り t > 0 のもの）を適用順に出す表と、選んだ Component の
// パラメータごとの Default、各 Volume の値と override、Result の表を書く。値は、VolumeManager のブレンドを
// VolumeBlendTrace を付けてもう一度行って得る（値を書くのは、パネルが購読されているときだけ）。
// パラメータの表の 1 行は 1 つの値（parameter、source、value、override）。Default、各 Volume、Result の順に並ぶ。
// 表の列の数は定義で固定なので、Volume ごとに列を作ることはできない。
// 値の書き方は 2 通り。エディタへ送る JSON には、型情報の JSON の値をそのまま入れる。ゲーム画面のオーバーレイには、
// 一定の間隔で読み直されるので、ヒープを確保せずに、型ごとに登録した書き方で文字にして渡す。
namespace SDEngine::RenderPipeline
{
    namespace
    {
        // メインスレッドだけで読み書きする。
        VolumeDebugPanelSource panel_source;

        constexpr const char* NO_ITEM = "(none)";

        // パラメータの値を文字にするバッファの大きさ（Vector4 の 4 つの数が入る）。超えた分は切る。
        constexpr size_t VALUE_TEXT_CAPACITY = 96;

        std::string_view EntityName(const Guid& entity)
        {
            return panel_source.entity_name ? panel_source.entity_name(entity) : std::string_view();
        }

        // 同じ名前が重なるときは、2 つ目から " (2)" のように番号を足す。名前が空のカメラは "Camera"。
        // labels の文字列を使い回すので、カメラの並びが変わらないあいだはヒープを確保しない。
        void FillCameraLabels(const std::vector<RenderCameraEntry>& cameras, std::vector<std::string>& labels)
        {
            labels.resize(std::max<size_t>(cameras.size(), 1));
            if (cameras.empty())
            {
                labels.front() = NO_ITEM;
                return;
            }
            for (size_t index = 0; index < cameras.size(); ++index)
            {
                const RenderCameraEntry& camera = cameras[index];
                std::string_view base = camera.fixed_name.empty() ? EntityName(camera.entity) : camera.fixed_name;
                if (base.empty())
                {
                    base = "Camera";
                }
                std::string& label = labels[index];
                label.assign(base);
                const auto earlier = std::span<const std::string>(labels).first(index);
                for (int32_t number = 2; std::ranges::find(earlier, label) != earlier.end(); ++number)
                {
                    char digits[12];
                    const auto digit_count =
                        static_cast<size_t>(std::to_chars(digits, digits + sizeof(digits), number).ptr - digits);
                    label.assign(base).append(" (").append(digits, digit_count).append(")");
                }
            }
        }

        std::vector<std::string> MakeComponentNames()
        {
            std::vector<std::string> names;
            for (const auto& info : VolumeComponentRegistry::Get().GetAll())
            {
                names.push_back(info->type_name);
            }
            if (names.empty())
            {
                names.emplace_back(NO_ITEM);
            }
            return names;
        }

        std::vector<std::string_view> ToViews(const std::vector<std::string>& values)
        {
            return {values.begin(), values.end()};
        }

        // JSON の表のセルの値。Color（リニアの RGBA の配列）は sRGB の #RRGGBB にし、ほかは型情報の JSON のまま。
        nlohmann::json ToCell(const FieldInfo& field, const nlohmann::json& value)
        {
            if (field.type == FieldType::Color && value.is_array() && value.size() >= 3)
            {
                char buffer[VALUE_TEXT_CAPACITY];
                VolumeValueText text(buffer);
                AppendVolumeValue(text,
                                  Color{value[0].get<float>(), value[1].get<float>(), value[2].get<float>(), 1.0f});
                return std::string(text.GetText());
            }
            return value;
        }

        std::string_view VolumeName(const VolumeInput& volume)
        {
            const std::string_view name = EntityName(volume.entity);
            return name.empty() ? std::string_view("Volume") : name;
        }

        class VolumeDebugPanel final : public IDebugPanel
        {
          public:
            VolumeDebugPanel() : components(MakeComponentNames())
            {
            }

            void Describe(DebugPanelBuilder& builder) override
            {
                builder.SetName("Volume");
                this->described_cameras = this->CurrentCameraLabels();
                this->components = MakeComponentNames();
                builder.AddEnum("camera", "VolumeCamera", ToViews(this->described_cameras),
                                {.tooltip = "Volume を調べるカメラ（Volume Mask と位置を使う）"});
                builder.AddEnum("component", "VolumeComponentType", ToViews(this->components),
                                {.tooltip = "パラメータを表に出すオーバーライド"});
                builder.AddTable(
                    "volumes",
                    {{.name = "name", .ftype = "string"},
                     {.name = "mode", .ftype = "string"},
                     {.name = "priority", .ftype = "float"},
                     {.name = "weight", .ftype = "float"},
                     {.name = "influence", .ftype = "float"},
                     {.name = "note", .ftype = "string"},
                     {.name = "entity", .ftype = "string"},
                     {.name = "has_component", .ftype = "bool"}},
                    {.tooltip = "このカメラに影響している Volume（適用する順。Influence はブレンドの係数 t。"
                                "entity は Entity の ID、has_component は選んだオーバーライドを Profile に持つか）"});
                builder.AddTable("parameters",
                                 {{.name = "parameter", .ftype = "string"},
                                  {.name = "source", .ftype = "string"},
                                  {.name = "value", .ftype = "string"},
                                  {.name = "override", .ftype = "bool"}},
                                 {.tooltip = "パラメータごとに、Default、各 Volume の値と override、Result の順"});
            }

            bool SetWidget(std::string_view widget_id, const nlohmann::json& value) override
            {
                if (!value.is_string())
                {
                    return false;
                }
                const std::string text = value.get<std::string>();
                if (widget_id == "camera")
                {
                    const std::vector<std::string> labels = this->CurrentCameraLabels();
                    if (std::ranges::find(labels, text) == labels.end())
                    {
                        return false;
                    }
                    this->selected_camera = text;
                    return true;
                }
                if (widget_id == "component")
                {
                    if (std::ranges::find(this->components, text) == this->components.end())
                    {
                        return false;
                    }
                    this->selected_component = text;
                    return true;
                }
                return false;
            }

            void WriteValues(DebugValueWriter& writer) override
            {
                if (panel_source.scene == nullptr)
                {
                    return;
                }
                const RenderScene& scene = *panel_source.scene;
                FillCameraLabels(scene.cameras, this->camera_labels);
                const std::vector<std::string>& labels = this->camera_labels;
                // Camera の候補が変わったら、定義（enum の値）を作り直してもらう。
                if (labels != this->described_cameras && panel_source.on_definition_changed)
                {
                    panel_source.on_definition_changed();
                }

                const auto found = std::ranges::find(labels, this->selected_camera);
                const size_t camera_index = found == labels.end() ? 0 : static_cast<size_t>(found - labels.begin());
                writer.SetText("camera", labels[camera_index]);
                const std::string& component_name = this->SelectedComponent();
                writer.SetText("component", component_name);

                // カメラが無いときも、空の表を書く。
                const RenderCameraEntry* camera =
                    camera_index < scene.cameras.size() ? &scene.cameras[camera_index] : nullptr;
                if (camera != nullptr)
                {
                    this->Blend(scene, *camera);
                }
                writer.BeginTable("volumes");
                if (camera != nullptr)
                {
                    this->WriteVolumeRows(scene, *camera, component_name, writer);
                }
                writer.BeginTable("parameters");
                if (camera != nullptr)
                {
                    this->WriteParameterRows(scene, component_name, writer);
                }
            }

          private:
            [[nodiscard]] static std::vector<std::string> CurrentCameraLabels()
            {
                static const std::vector<RenderCameraEntry> NO_CAMERAS;
                std::vector<std::string> labels;
                FillCameraLabels(panel_source.scene != nullptr ? panel_source.scene->cameras : NO_CAMERAS, labels);
                return labels;
            }

            [[nodiscard]] const std::string& SelectedComponent() const
            {
                if (std::ranges::find(this->components, this->selected_component) != this->components.end())
                {
                    return this->selected_component;
                }
                return this->components.front();
            }

            void Blend(const RenderScene& scene, const RenderCameraEntry& camera)
            {
                this->manager.SetDefaultProfile(panel_source.default_profile_provider
                                                    ? panel_source.default_profile_provider()
                                                    : panel_source.default_profile);
                this->manager.SetTrace(&this->trace);
                this->manager.Update(this->stack, scene.volumes, ToVector3(camera.position),
                                     LayerMask{camera.volume_mask});
                this->manager.SetTrace(nullptr);
            }

            void WriteVolumeRows(const RenderScene& scene, const RenderCameraEntry& camera,
                                 const std::string& component_name, DebugValueWriter& writer) const
            {
                const Vector3 position = ToVector3(camera.position);
                const auto info = VolumeComponentRegistry::Get().Find(component_name);
                for (const VolumeBlendStep& step : this->trace.GetSteps())
                {
                    const VolumeInput& volume = scene.volumes[step.volume_index];
                    const bool in_blend_range =
                        volume.mode == VolumeMode::Local && DistanceToVolume(volume, position) > 0.0f;
                    const auto component =
                        info && volume.profile != nullptr ? volume.profile->Find(info->get()) : std::nullopt;
                    const bool has_component = component && component->get().active;
                    char entity_buffer[Guid::BYTE_COUNT * 2];
                    VolumeValueText entity_text(entity_buffer);
                    AppendGuidText(entity_text, volume.entity);
                    writer.AddTextCell(VolumeName(volume));
                    writer.AddTextCell(volume.mode == VolumeMode::Local ? "Local" : "Global");
                    writer.AddCell(volume.priority);
                    writer.AddCell(volume.weight);
                    writer.AddCell(step.influence);
                    writer.AddTextCell(in_blend_range ? "in blend range" : "");
                    writer.AddTextCell(entity_text.GetText());
                    writer.AddCell(has_component);
                    writer.EndRow();
                }
            }

            void WriteParameterRows(const RenderScene& scene, const std::string& component_name,
                                    DebugValueWriter& writer) const
            {
                const auto info = VolumeComponentRegistry::Get().Find(component_name);
                const auto type_info = TypeRegistry::Get().FindVolumeOverride(component_name);
                if (!info || !type_info)
                {
                    return;
                }
                const VolumeComponentInfo& component_info = info->get();
                const VolumeComponent& defaults = this->trace.GetDefaults().GetComponent(component_info);
                const VolumeComponent& result = this->stack.GetComponent(component_info);
                const std::vector<FieldInfo>& fields = type_info->get().fields;
                for (uint32_t index = 0; index < fields.size(); ++index)
                {
                    const FieldInfo& field = fields[index];
                    // 1 行を書く。component が null なら値は "-"。overridden が無い行（Default と Result）は、
                    // override の列を空にする。
                    const auto add = [&](std::string_view source_name, const VolumeComponent* component,
                                         std::optional<bool> overridden) {
                        writer.AddTextCell(field.name);
                        writer.AddTextCell(source_name);
                        if (component == nullptr)
                        {
                            writer.AddTextCell("-");
                        }
                        else if (writer.WritesToSink())
                        {
                            char buffer[VALUE_TEXT_CAPACITY];
                            const size_t length = component_info.parameter_formatters[index](*component, buffer);
                            writer.AddTextCell(std::string_view(buffer, length));
                        }
                        else
                        {
                            writer.AddCell(ToCell(field, field.read(component)["value"]));
                        }
                        if (overridden)
                        {
                            writer.AddCell(*overridden);
                        }
                        else if (writer.WritesToSink())
                        {
                            writer.AddTextCell("");
                        }
                        else
                        {
                            writer.AddCell(nullptr);
                        }
                        writer.EndRow();
                    };
                    add("Default", &defaults, std::nullopt);
                    for (const VolumeBlendStep& step : this->trace.GetSteps())
                    {
                        const VolumeInput& volume = scene.volumes[step.volume_index];
                        const auto component =
                            volume.profile != nullptr ? volume.profile->Find(component_info) : std::nullopt;
                        const bool overridden =
                            component && component->get().active && component->get().GetParameter(index).override_state;
                        add(VolumeName(volume), overridden ? &component->get() : nullptr, overridden);
                    }
                    add("Result", &result, std::nullopt);
                }
            }

            // Describe で定義に書いた Camera の候補と、値を書くたびに作り直す今の候補（文字列を使い回す）。
            std::vector<std::string> described_cameras;
            std::vector<std::string> camera_labels;
            std::vector<std::string> components;
            std::string selected_camera;
            std::string selected_component;
            VolumeManager manager;
            VolumeBlendTrace trace;
            VolumeStack stack;
        };

        SDENGINE_DEBUG_PANEL(VolumeDebugPanel);
    }

    void SetVolumeDebugPanelSource(VolumeDebugPanelSource new_source)
    {
        panel_source = std::move(new_source);
    }
}
