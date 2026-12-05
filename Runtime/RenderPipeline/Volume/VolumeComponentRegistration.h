#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <typeindex>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "Core/Assert.h"
#include "Core/MacroConcat.h"
#include "Core/Reflection/ClassId.h"
#include "Core/Reflection/FieldName.h"
#include "Core/Reflection/Reflect.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/TypeRegistry.h"
#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeValueText.h"

// .cpp から SDENGINE_VOLUME_COMPONENT を使うときに読む（json の全体と Reflect.h
// を読むので、公開ヘッダからは読まない）。
namespace SDEngine::RenderPipeline
{
    // {"override": bool, "value": <値>} の形。
    template <typename Parameter>
        requires std::derived_from<Parameter, VolumeParameterBase>
    [[nodiscard]] nlohmann::json ParameterToJson(const Parameter& parameter)
    {
        return {{"override", parameter.override_state}, {"value", FieldToJson(parameter.value)}};
    }

    // "override" と "value" のうち、書いてあるものだけを書き込む。ほかのキーと、型の違う値は BadValue。
    // 失敗したときは parameter を変えない。
    template <typename Parameter>
        requires std::derived_from<Parameter, VolumeParameterBase>
    [[nodiscard]] Result<void, FieldError> ParameterFromJson(const nlohmann::json& json, Parameter& parameter)
    {
        if (!json.is_object())
        {
            return std::unexpected(FieldError::BadValue);
        }
        for (const auto& [key, element] : json.items())
        {
            if (key != "override" && key != "value")
            {
                return std::unexpected(FieldError::BadValue);
            }
        }
        bool override_state = parameter.override_state;
        auto value = parameter.value;
        if (json.contains("override"))
        {
            if (const auto result = FieldFromJson(json["override"], override_state); !result)
            {
                return result;
            }
        }
        if (json.contains("value"))
        {
            if (const auto result = FieldFromJson(json["value"], value); !result)
            {
                return result;
            }
        }
        parameter.override_state = override_state;
        parameter.value = std::move(value);
        return {};
    }

    // 列挙の値は SDENGINE_ENUM に書いた名前。書いていない値は数のまま。ほかの型は VolumeValueText.h。
    template <typename E>
        requires std::is_enum_v<E>
    void AppendVolumeValue(VolumeValueText& text, E value)
    {
        const auto number = static_cast<int32_t>(std::to_underlying(value));
        for (const EnumValueInfo& entry : ReflectEnumInfo(value).values)
        {
            if (entry.value == number)
            {
                text.Append(entry.name);
                return;
            }
        }
        text.AppendInteger(number);
    }

    // 型情報のフィールドと、コンポーネントの中のパラメータを返す道、値を表示用の文字にする道の組。
    struct VolumeFieldEntry
    {
        FieldInfo info;
        std::function<VolumeParameterBase*(VolumeComponent&)> accessor;
        std::function<size_t(const VolumeComponent&, std::span<char>)> formatter;
    };

    // ftype は値の型から決まり（ClampedFloat は range、MinFloat は min、Color は hdr と showAlpha、Texture は ref）、
    // 既定値は {"override", "value"} の形。SDENGINE_VOLUME_FIELD が使う。
    template <typename Self, typename Parameter>
        requires std::derived_from<Self, VolumeComponent> && std::derived_from<Parameter, VolumeParameterBase>
    [[nodiscard]] VolumeFieldEntry MakeVolumeFieldEntry(std::string_view member_name, Parameter Self::* member,
                                                        FieldOptions options)
    {
        const Self defaults{};
        FieldInfo info = MakeValueInfo<typename Parameter::ValueType>();
        info.name = ToCamelCase(member_name);
        (defaults.*member).DescribeMeta(info);
        if (options.min)
        {
            info.meta.min = options.min;
        }
        if (options.max)
        {
            info.meta.max = options.max;
        }
        if (options.range)
        {
            info.meta.range = options.range;
        }
        info.meta.tooltip = std::move(options.tooltip);
        info.meta.header = std::move(options.header);
        info.meta.hide_in_inspector = options.hide_in_inspector;
        info.meta.hdr = info.meta.hdr || options.hdr;
        info.meta.show_alpha = info.meta.show_alpha || options.show_alpha;
        info.meta.unit = std::move(options.unit);
        info.meta.step = options.step;
        info.meta.enum_labels = std::move(options.enum_labels);
        info.meta.display_name = std::move(options.display_name);
        info.visible_if = std::move(options.visible_if);
        info.enabled_if = std::move(options.enabled_if);
        info.default_value = [member]() { return ParameterToJson(Self{}.*member); };
        info.read = [member](const void* component) {
            return ParameterToJson(static_cast<const Self*>(component)->*member);
        };
        info.write = [member](void* component, const nlohmann::json& value) {
            return ParameterFromJson(value, static_cast<Self*>(component)->*member);
        };
        return VolumeFieldEntry{
            .info = std::move(info),
            .accessor = [member](VolumeComponent& component) -> VolumeParameterBase* {
                return &(static_cast<Self&>(component).*member);
            },
            .formatter = [member](const VolumeComponent& component, std::span<char> out) -> size_t {
                VolumeValueText text(out);
                AppendVolumeValue(text, (static_cast<const Self&>(component).*member).value);
                return text.GetText().size();
            },
        };
    }

    // 型 T を、RenderPipeline の VolumeComponentRegistry（型を作る道）と、Core の TypeRegistry の
    // オーバーライドの一覧（型情報。コンポーネントの一覧とは別）の両方に登録する。
    template <typename T>
        requires std::derived_from<T, VolumeComponent> && std::default_initializable<T>
    class VolumeComponentRegistration
    {
      public:
        VolumeComponentRegistration(std::string_view type_name, std::string_view category,
                                    std::vector<VolumeFieldEntry> entries)
        {
            ComponentTypeInfo info;
            info.type_name = std::string(type_name);
            info.category = std::string(category);
            info.class_id = static_cast<int32_t>(ClassId::Script);
            VolumeComponentInfo volume_info;
            volume_info.type_name = info.type_name;
            volume_info.category = info.category;
            volume_info.type = typeid(T);
            volume_info.create = []() -> std::unique_ptr<VolumeComponent> { return std::make_unique<T>(); };
            for (VolumeFieldEntry& entry : entries)
            {
                info.fields.push_back(std::move(entry.info));
                volume_info.parameter_accessors.push_back(std::move(entry.accessor));
                volume_info.parameter_formatters.push_back(std::move(entry.formatter));
            }
            info.default_to_json = [name = std::string(type_name)]() {
                const T component{};
                const auto registered = TypeRegistry::Get().FindVolumeOverride(name);
                Check(registered.has_value(), "登録した型情報が見つからない");
                return registered->get().ToJson(&component);
            };
            TypeRegistry::Get().RegisterVolumeOverride(std::move(info));
            VolumeComponentRegistry::Get().Register(std::move(volume_info));
        }
    };
}

// オーバーライドのパラメータを 1 つ書く。SDENGINE_VOLUME_COMPONENT の引数の中だけで使う。
// 引数の書き方は SDENGINE_FIELD と同じ（メンバ名、FieldOptions の指示付き初期化）。
#define SDENGINE_VOLUME_FIELD(member, ...)                                                                             \
    ::SDEngine::RenderPipeline::MakeVolumeFieldEntry<SdSelf>(#member, &SdSelf::member,                                 \
                                                             ::SDEngine::FieldOptions{__VA_ARGS__})

// VolumeComponent の派生クラスを登録する。.cpp のファイルの先頭の階層に、型ごとに 1 回だけ書く。
// category は決まった 4 つ（Post-processing、Lighting、Sky、Exposure）のどれか。
// RenderPipeline.lib の自己登録は、リンクで消えないよう /WHOLEARCHIVE:RenderPipeline.lib で残す。
#define SDENGINE_VOLUME_COMPONENT(Type, category, ...)                                                                 \
    namespace                                                                                                          \
    {                                                                                                                  \
        [[maybe_unused]] const ::SDEngine::RenderPipeline::VolumeComponentRegistration<Type> SDENGINE_DETAIL_CONCAT(   \
            sd_volume_component_registration_, __COUNTER__)(#Type, category, []() {                                    \
            using SdSelf = Type;                                                                                       \
            return std::vector<::SDEngine::RenderPipeline::VolumeFieldEntry>{__VA_ARGS__};                             \
        }());                                                                                                          \
    }
