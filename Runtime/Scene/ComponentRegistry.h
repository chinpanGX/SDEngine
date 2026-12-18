#pragma once

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "Core/EngineApi.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Result.h"
#include "Scene/Entity.h"

namespace SDEngine::Scene
{
    // 型の名前でコンポーネントを触る操作（エディタからの命令が使う）。
    // 値の形は、型情報（Core/Reflection）の JSON。
    class ComponentOps
    {
      public:
        // 型ごとの処理。SDENGINE_COMPONENT が作る。
        struct Table
        {
            std::function<bool(const Entity&)> has;
            std::function<void(const Entity&)> remove;
            std::function<nlohmann::json(const Entity&)> to_json;
            std::function<Result<void, FieldError>(const Entity&, const nlohmann::json&)> add_from_json;
            std::function<Result<void, FieldError>(const Entity&, const nlohmann::json&)> set_from_json;
            std::function<const void*(const Entity&)> read_pointer;
            std::function<void*(const Entity&)> write_pointer;
            std::function<void(Scene&, std::vector<Entity>&)> collect;
        };

        // 追加、削除、書き換えができない型（EntityGuid）の処理。追加と削除と書き換えはバグとして止め、書き出しは空のオブジェクト。
        [[nodiscard]] static Table MakeFixedTable(std::function<bool(const Entity&)> has);

        ComponentOps(std::string type_name, Table table);

        [[nodiscard]] std::string_view GetTypeName() const;

        [[nodiscard]] bool Has(const Entity& entity) const;

        // 持っていない型を消すのは何もしない。
        void Remove(const Entity& entity) const;

        // 持っていない型を渡すのはバグとして止める。
        [[nodiscard]] nlohmann::json ToJson(const Entity& entity) const;

        // 既定値から始めて、value に書いてあるフィールドを書き込み、追加する。
        // すでに持っている型を渡すのはバグとして止める（呼ぶ前に Has で確かめる）。失敗したときは追加しない。
        [[nodiscard]] Result<void, FieldError> AddFromJson(const Entity& entity, const nlohmann::json& value) const;

        // value に書いてあるフィールドだけを書き込む。失敗したときは、どのフィールドも変えない。
        // 持っていない型を渡すのはバグとして止める。
        [[nodiscard]] Result<void, FieldError> SetFromJson(const Entity& entity, const nlohmann::json& value) const;

        // 実体へのポインタ（型情報の FieldInfo の read と write に渡す）。JSON を作らずに 1
        // つのフィールドを触るために使う。 ReadPointer は世代番号を進めず、WritePointer は進める。寿命は
        // Entity::Read、Entity::Get と同じ。
        // 持っていない型と、書き換えができない型（EntityGuid）を渡すのはバグとして止める。
        [[nodiscard]] const void* ReadPointer(const Entity& entity) const;
        [[nodiscard]] void* WritePointer(const Entity& entity) const;

        // この型を持つエンティティを、型が追加された順に out の後ろへ足す。out に空きがあれば、ヒープを確保しない。
        void Collect(Scene& scene, std::vector<Entity>& out) const;

      private:
        std::string type_name;
        Table table;
    };

    // 型の名前から ComponentOps を引く表。登録は静的初期化のあいだ（単一スレッド）だけに行う。
    class ComponentRegistry
    {
      public:
        // 表はプロセスに 1 つ。実体は、エンジンの DLL の中にある。
        [[nodiscard]] SDENGINE_API static ComponentRegistry& Get();

        // 同じ名前を 2 回登録するのはバグとして止める。
        void Register(ComponentOps ops);

        // 返す参照は、次の登録まで使える。
        [[nodiscard]] std::optional<std::reference_wrapper<const ComponentOps>> Find(std::string_view type_name) const;

        // 型名の順。
        [[nodiscard]] std::span<const ComponentOps> GetAll() const;

      private:
        ComponentRegistry() = default;

        std::vector<ComponentOps> operations;
    };
}
