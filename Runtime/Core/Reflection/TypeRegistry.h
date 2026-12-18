#pragma once

#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "Core/EngineApi.h"
#include "Core/Reflection/TypeInfo.h"

namespace SDEngine
{
    // 登録された型情報の表。登録は静的初期化から呼ばれるので、Get() は関数の中の static で持つ。
    // 登録は静的初期化のあいだ（単一スレッド）だけに行い、実行中は読むだけにする。
    class TypeRegistry
    {
      public:
        // 表はプロセスに 1 つ。実体は、エンジンの DLL の中にある。
        [[nodiscard]] SDENGINE_API static TypeRegistry& Get();

        // 同じ名前を 2 回登録するのはバグとして止める。
        void RegisterComponent(ComponentTypeInfo info);
        // Volume のオーバーライド。コンポーネントの一覧とは分けて持つ（Add Component に混ぜないため）。
        // category が Post-processing、Lighting、Sky、Exposure の 4
        // つのどれでもないとき、型名がコンポーネントかほかのオーバーライドと重なるときは止める。
        void RegisterVolumeOverride(ComponentTypeInfo info);
        void RegisterEnum(EnumInfo info);
        void RegisterStruct(StructInfo info);

        // 型名の順。
        [[nodiscard]] std::span<const ComponentTypeInfo> GetComponents() const;
        [[nodiscard]] std::span<const ComponentTypeInfo> GetVolumeOverrides() const;
        [[nodiscard]] std::span<const EnumInfo> GetEnums() const;
        [[nodiscard]] std::span<const StructInfo> GetStructs() const;

        // 返す参照は、次の登録まで使える。
        [[nodiscard]] std::optional<std::reference_wrapper<const ComponentTypeInfo>> FindComponent(
            std::string_view type_name) const;
        [[nodiscard]] std::optional<std::reference_wrapper<const ComponentTypeInfo>> FindVolumeOverride(
            std::string_view type_name) const;
        [[nodiscard]] std::optional<std::reference_wrapper<const EnumInfo>> FindEnum(std::string_view name) const;
        [[nodiscard]] std::optional<std::reference_wrapper<const StructInfo>> FindStruct(std::string_view name) const;

      private:
        TypeRegistry() = default;

        std::vector<ComponentTypeInfo> components;
        std::vector<ComponentTypeInfo> volume_overrides;
        std::vector<EnumInfo> enums;
        std::vector<StructInfo> structs;
    };
}
