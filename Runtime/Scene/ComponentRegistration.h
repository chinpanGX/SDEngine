#pragma once

#include <concepts>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Core/Assert.h"
#include "Core/Reflection/ClassId.h"
#include "Core/Reflection/Reflect.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Reflection/TypeRegistry.h"
#include "Scene/Component.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    // 型 T を、Core の TypeRegistry（型情報）と Scene の ComponentRegistry（操作）に登録する。
    // SDENGINE_COMPONENT の静的な変数が作る。
    template <typename T>
        requires Component<T>
    class ComponentRegistration
    {
      public:
        ComponentRegistration(std::string_view type_name, std::string_view category, ClassId class_id,
                              bool runtime_only, std::vector<FieldInfo> fields)
        {
            ComponentTypeInfo info;
            info.type_name = std::string(type_name);
            info.category = std::string(category);
            info.runtime_only = runtime_only;
            info.class_id = static_cast<int32_t>(class_id);
            info.fields = std::move(fields);
            info.default_to_json = [name = std::string(type_name)]() {
                const T component{};
                return FindInfo(name).ToJson(&component);
            };
            TypeRegistry::Get().RegisterComponent(std::move(info));
            ComponentRegistry::Get().Register(ComponentOps(std::string(type_name), MakeTable(std::string(type_name))));
        }

      private:
        [[nodiscard]] static ComponentOps::Table MakeTable(std::string type_name)
        {
            ComponentOps::Table table;
            table.has = [](const Entity& entity) { return entity.Has<T>(); };
            if constexpr (std::same_as<T, EntityGuid>)
            {
                // EntityGuid は GUID の表と対なので、追加と削除と書き換えはできない（Entity と同じ）。
                table = ComponentOps::MakeFixedTable(table.has);
            }
            else
            {
                table.remove = [](const Entity& entity) { entity.Remove<T>(); };
                table.to_json = [type_name](const Entity& entity) {
                    return FindInfo(type_name).ToJson(&entity.Read<T>());
                };
                table.add_from_json = [type_name](const Entity& entity,
                                                  const nlohmann::json& value) -> Result<void, FieldError> {
                    T component{};
                    if (const auto result = FindInfo(type_name).FromJson(&component, value); !result)
                    {
                        return result;
                    }
                    entity.Add(std::move(component));
                    return {};
                };
                table.set_from_json = [type_name](const Entity& entity,
                                                  const nlohmann::json& value) -> Result<void, FieldError> {
                    // 途中で失敗しても元の値を変えないよう、コピーに書いてから戻す。
                    T component = entity.Read<T>();
                    if (const auto result = FindInfo(type_name).FromJson(&component, value); !result)
                    {
                        return result;
                    }
                    entity.Get<T>() = std::move(component);
                    return {};
                };
            }
            return table;
        }

        [[nodiscard]] static const ComponentTypeInfo& FindInfo(const std::string& type_name)
        {
            const auto info = TypeRegistry::Get().FindComponent(type_name);
            Check(info.has_value(), "登録した型情報が見つからない");
            return info->get();
        }
    };
}

// コンポーネントを登録する（D-ECS-05、D-ENV-09）。.cpp のファイルの先頭の階層に、型ごとに 1 回だけ書く。
// category は Add Component のメニューの分類、class_id は YAML のクラス ID（D-ENG-59 (A)。Unity に無い型は
// ClassId::Script）。 フィールドは SDENGINE_FIELD で並べる。 Scene.lib の自己登録は、リンクで消えないよう
// /WHOLEARCHIVE:Scene.lib で残す（D-PH-15）。
#define SDENGINE_COMPONENT(Type, category, class_id, ...)                                                              \
    namespace                                                                                                          \
    {                                                                                                                  \
        [[maybe_unused]] const ::SDEngine::Scene::ComponentRegistration<Type> SDENGINE_DETAIL_CONCAT(                  \
            sd_component_registration_, __COUNTER__)(#Type, category, class_id, false, []() {                          \
            using SdSelf = Type;                                                                                       \
            [[maybe_unused]] constexpr bool SdAllowJson = false;                                                       \
            return std::vector<::SDEngine::FieldInfo>{__VA_ARGS__};                                                    \
        }());                                                                                                          \
    }

// 保存と digest の対象外で、フィールドを持たないコンポーネントを登録する（EntityGuid など。21_通信と同期 3.4 節）。
#define SDENGINE_RUNTIME_ONLY_COMPONENT(Type, class_id)                                                                \
    namespace                                                                                                          \
    {                                                                                                                  \
        [[maybe_unused]] const ::SDEngine::Scene::ComponentRegistration<Type> SDENGINE_DETAIL_CONCAT(                  \
            sd_component_registration_, __COUNTER__)(#Type, "", class_id, true, std::vector<::SDEngine::FieldInfo>{}); \
    }
