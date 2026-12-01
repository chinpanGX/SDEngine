#include "pch.h"

#include "RenderPipeline/Debug/VolumeDebugPanel.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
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

// 「Volume」パネル。Rendering Debugger の登録の仕組みに、このファイル 1 つで足す。
// 選んだ Camera に影響している Volume（Volume Mask を通り t > 0 のもの）を適用順に出す表と、選んだ Component の
// パラメータごとの Default、各 Volume の値と override、Result の表を書く。値は、VolumeManager のブレンドを
// VolumeBlendTrace を付けてもう一度行って得る（値を書くのは、パネルが購読されているときだけ）。
// パラメータの表の 1 行は 1 つの値（parameter、source、value、override）。Default、各 Volume、Result の順に並ぶ。
// 表の列の数は定義で固定なので、Volume ごとに列を作ることはできない。
namespace SDEngine::RenderPipeline
{
    namespace
    {
        // メインスレッドだけで読み書きする。
        VolumeDebugPanelSource panel_source;

        constexpr const char* NO_ITEM = "(none)";

        std::string EntityName(const Guid& entity)
        {
            return panel_source.entity_name ? panel_source.entity_name(entity) : std::string();
        }

        // 同じ名前が重なるときは、2 つ目から " (2)" のように番号を足す。名前が空のカメラは "Camera"。
        std::vector<std::string> MakeCameraLabels(const std::vector<RenderCameraEntry>& cameras)
        {
            std::vector<std::string> labels;
            for (const RenderCameraEntry& camera : cameras)
            {
                std::string base =
                    camera.fixed_name.empty() ? EntityName(camera.entity) : std::string(camera.fixed_name);
                if (base.empty())
                {
                    base = "Camera";
                }
                std::string label = base;
                for (int32_t number = 2; std::ranges::find(labels, label) != labels.end(); ++number)
                {
                    label = std::format("{} ({})", base, number);
                }
                labels.push_back(std::move(label));
            }
            if (labels.empty())
            {
                labels.emplace_back(NO_ITEM);
            }
            return labels;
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

        uint8_t EncodeSrgb(float linear)
        {
            const float clamped = std::clamp(linear, 0.0f, 1.0f);
            const float encoded =
                clamped <= 0.0031308f ? clamped * 12.92f : 1.055f * std::pow(clamped, 1.0f / 2.4f) - 0.055f;
            return static_cast<uint8_t>(std::lround(std::clamp(encoded, 0.0f, 1.0f) * 255.0f));
        }

        // 表のセルの値。Color（リニアの RGBA の配列）は sRGB の #RRGGBB にし、ほかは型情報の JSON のまま。
        nlohmann::json ToCell(const FieldInfo& field, const nlohmann::json& value)
        {
            if (field.type == FieldType::Color && value.is_array() && value.size() >= 3)
            {
                return std::format("#{:02X}{:02X}{:02X}", EncodeSrgb(value[0].get<float>()),
                                   EncodeSrgb(value[1].get<float>()), EncodeSrgb(value[2].get<float>()));
            }
            return value;
        }

        // コンポーネントのフィールドの {"override", "value"}。
        nlohmann::json ReadField(const FieldInfo& field, const VolumeComponent& component)
        {
            return field.read(&component);
        }

        std::string VolumeName(const VolumeInput& volume)
        {
            std::string name = EntityName(volume.entity);
            return name.empty() ? "Volume" : name;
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
                const std::vector<std::string> labels = this->CurrentCameraLabels();
                // Camera の候補が変わったら、定義（enum の値）を作り直してもらう。
                if (labels != this->described_cameras && panel_source.on_definition_changed)
                {
                    panel_source.on_definition_changed();
                }

                const auto found = std::ranges::find(labels, this->selected_camera);
                const size_t camera_index = found == labels.end() ? 0 : static_cast<size_t>(found - labels.begin());
                writer.Set("camera", labels[camera_index]);
                const std::string component_name = this->SelectedComponent();
                writer.Set("component", component_name);

                nlohmann::json volume_rows = nlohmann::json::array();
                nlohmann::json parameter_rows = nlohmann::json::array();
                if (camera_index < scene.cameras.size())
                {
                    const RenderCameraEntry& camera = scene.cameras[camera_index];
                    this->Blend(scene, camera);
                    this->WriteVolumeRows(scene, camera, component_name, volume_rows);
                    this->WriteParameterRows(scene, component_name, parameter_rows);
                }
                writer.Set("volumes", std::move(volume_rows));
                writer.Set("parameters", std::move(parameter_rows));
            }

          private:
            [[nodiscard]] static std::vector<std::string> CurrentCameraLabels()
            {
                static const std::vector<RenderCameraEntry> NO_CAMERAS;
                return MakeCameraLabels(panel_source.scene != nullptr ? panel_source.scene->cameras : NO_CAMERAS);
            }

            [[nodiscard]] std::string SelectedComponent() const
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
                                 const std::string& component_name, nlohmann::json& rows) const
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
                    rows.push_back(nlohmann::json::array(
                        {VolumeName(volume), volume.mode == VolumeMode::Local ? "Local" : "Global", volume.priority,
                         volume.weight, step.influence, in_blend_range ? "in blend range" : "",
                         volume.entity.ToString(), has_component}));
                }
            }

            void WriteParameterRows(const RenderScene& scene, const std::string& component_name,
                                    nlohmann::json& rows) const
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
                for (const FieldInfo& field : type_info->get().fields)
                {
                    const auto add = [&](std::string_view source_name, const nlohmann::json& value,
                                         const nlohmann::json& overridden) {
                        rows.push_back(
                            nlohmann::json::array({field.name, std::string(source_name), value, overridden}));
                    };
                    add("Default", ToCell(field, ReadField(field, defaults)["value"]), nullptr);
                    for (const VolumeBlendStep& step : this->trace.GetSteps())
                    {
                        const VolumeInput& volume = scene.volumes[step.volume_index];
                        const auto component =
                            volume.profile != nullptr ? volume.profile->Find(component_info) : std::nullopt;
                        if (component && component->get().active)
                        {
                            const nlohmann::json json = ReadField(field, component->get());
                            const bool overridden = json["override"].get<bool>();
                            add(VolumeName(volume), overridden ? ToCell(field, json["value"]) : nlohmann::json("-"),
                                overridden);
                        }
                        else
                        {
                            add(VolumeName(volume), "-", false);
                        }
                    }
                    add("Result", ToCell(field, ReadField(field, result)["value"]), nullptr);
                }
            }

            std::vector<std::string> described_cameras;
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
