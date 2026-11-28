#include "pch.h"
#include "Core/Reflection/TypeRegistry.h"

#include "Core/Assert.h"

namespace SDEngine
{
    namespace
    {
        // name の順を保ったまま、items に入れる。同じ名前が既にあれば false。
        template <typename T> bool InsertSorted(std::vector<T>& items, T item, std::string T::* name)
        {
            const auto position = std::ranges::lower_bound(items, item.*name, {}, name);
            if (position != items.end() && (*position).*name == item.*name)
            {
                return false;
            }
            items.insert(position, std::move(item));
            return true;
        }

        template <typename T>
        const T* FindSorted(const std::vector<T>& items, std::string_view key, std::string T::* name)
        {
            const auto position = std::ranges::lower_bound(items, key, {}, name);
            if (position == items.end() || (*position).*name != key)
            {
                return nullptr;
            }
            return &*position;
        }
    }

    TypeRegistry& TypeRegistry::Get()
    {
        // 静的初期化の順番が決まっていないので、最初に呼ばれたときに作る。
        static TypeRegistry instance;
        return instance;
    }

    void TypeRegistry::RegisterComponent(ComponentTypeInfo info)
    {
        // runtimeOnly でないコンポーネントは Add Component の一覧に出るので、category を必須にする。
        Check(info.runtime_only || !info.category.empty(), "runtimeOnly でないコンポーネントに category が無い");
        if (FindSorted(this->volume_overrides, info.type_name, &ComponentTypeInfo::type_name) != nullptr)
        {
            // 失敗の処理が戻ってきても（単体テスト）、重なった登録は残さない。
            Check(false, "Volume のオーバーライドと同じ名前のコンポーネントを登録した");
            return;
        }
        Check(InsertSorted(this->components, std::move(info), &ComponentTypeInfo::type_name),
              "同じ名前のコンポーネントの型情報を 2 回登録した");
    }

    void TypeRegistry::RegisterVolumeOverride(ComponentTypeInfo info)
    {
        // Add Override のカテゴリは Post-processing、Lighting、Sky、Exposure の 4 つだけ。
        constexpr std::array<std::string_view, 4> CATEGORIES{"Post-processing", "Lighting", "Sky", "Exposure"};
        if (!std::ranges::contains(CATEGORIES, info.category))
        {
            Check(false,
                  "Volume のオーバーライドの category が Post-processing、Lighting、Sky、Exposure のどれでもない");
            return;
        }
        if (FindSorted(this->components, info.type_name, &ComponentTypeInfo::type_name) != nullptr)
        {
            Check(false, "コンポーネントと同じ名前の Volume のオーバーライドを登録した");
            return;
        }
        Check(InsertSorted(this->volume_overrides, std::move(info), &ComponentTypeInfo::type_name),
              "同じ名前の Volume のオーバーライドの型情報を 2 回登録した");
    }

    void TypeRegistry::RegisterEnum(EnumInfo info)
    {
        Check(InsertSorted(this->enums, std::move(info), &EnumInfo::name), "同じ名前の enum を 2 回登録した");
    }

    void TypeRegistry::RegisterStruct(StructInfo info)
    {
        Check(InsertSorted(this->structs, std::move(info), &StructInfo::name), "同じ名前の構造体を 2 回登録した");
    }

    std::span<const ComponentTypeInfo> TypeRegistry::GetComponents() const
    {
        return this->components;
    }

    std::span<const ComponentTypeInfo> TypeRegistry::GetVolumeOverrides() const
    {
        return this->volume_overrides;
    }

    std::span<const EnumInfo> TypeRegistry::GetEnums() const
    {
        return this->enums;
    }

    std::span<const StructInfo> TypeRegistry::GetStructs() const
    {
        return this->structs;
    }

    std::optional<std::reference_wrapper<const ComponentTypeInfo>> TypeRegistry::FindComponent(
        std::string_view type_name) const
    {
        const ComponentTypeInfo* found = FindSorted(this->components, type_name, &ComponentTypeInfo::type_name);
        if (found == nullptr)
        {
            return std::nullopt;
        }
        return std::cref(*found);
    }

    std::optional<std::reference_wrapper<const ComponentTypeInfo>> TypeRegistry::FindVolumeOverride(
        std::string_view type_name) const
    {
        const ComponentTypeInfo* found = FindSorted(this->volume_overrides, type_name, &ComponentTypeInfo::type_name);
        if (found == nullptr)
        {
            return std::nullopt;
        }
        return std::cref(*found);
    }

    std::optional<std::reference_wrapper<const EnumInfo>> TypeRegistry::FindEnum(std::string_view name) const
    {
        const EnumInfo* found = FindSorted(this->enums, name, &EnumInfo::name);
        if (found == nullptr)
        {
            return std::nullopt;
        }
        return std::cref(*found);
    }

    std::optional<std::reference_wrapper<const StructInfo>> TypeRegistry::FindStruct(std::string_view name) const
    {
        const StructInfo* found = FindSorted(this->structs, name, &StructInfo::name);
        if (found == nullptr)
        {
            return std::nullopt;
        }
        return std::cref(*found);
    }
}
