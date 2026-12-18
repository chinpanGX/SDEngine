#include "pch.h"
#include "Scene/ComponentRegistry.h"

#include <nlohmann/json.hpp>

#include "Core/Assert.h"

namespace SDEngine::Scene
{
    ComponentOps::Table ComponentOps::MakeFixedTable(std::function<bool(const Entity&)> has)
    {
        Table table;
        table.has = std::move(has);
        table.remove = [](const Entity&) { Check(false, "削除できないコンポーネントを削除した"); };
        table.to_json = [](const Entity&) { return nlohmann::json::object(); };
        table.add_from_json = [](const Entity&, const nlohmann::json&) -> Result<void, FieldError> {
            Check(false, "追加できないコンポーネントを追加した");
            return {};
        };
        table.set_from_json = table.add_from_json;
        table.read_pointer = [](const Entity&) -> const void* {
            Check(false, "実体を触れないコンポーネントのポインタを取った");
            return nullptr;
        };
        table.write_pointer = [](const Entity&) -> void* {
            Check(false, "実体を触れないコンポーネントのポインタを取った");
            return nullptr;
        };
        return table;
    }

    ComponentOps::ComponentOps(std::string name, Table value) : type_name(std::move(name)), table(std::move(value))
    {
    }

    std::string_view ComponentOps::GetTypeName() const
    {
        return this->type_name;
    }

    bool ComponentOps::Has(const Entity& entity) const
    {
        return this->table.has(entity);
    }

    void ComponentOps::Remove(const Entity& entity) const
    {
        this->table.remove(entity);
    }

    nlohmann::json ComponentOps::ToJson(const Entity& entity) const
    {
        return this->table.to_json(entity);
    }

    Result<void, FieldError> ComponentOps::AddFromJson(const Entity& entity, const nlohmann::json& value) const
    {
        return this->table.add_from_json(entity, value);
    }

    Result<void, FieldError> ComponentOps::SetFromJson(const Entity& entity, const nlohmann::json& value) const
    {
        return this->table.set_from_json(entity, value);
    }

    const void* ComponentOps::ReadPointer(const Entity& entity) const
    {
        return this->table.read_pointer(entity);
    }

    void* ComponentOps::WritePointer(const Entity& entity) const
    {
        return this->table.write_pointer(entity);
    }

    void ComponentOps::Collect(Scene& scene, std::vector<Entity>& out) const
    {
        this->table.collect(scene, out);
    }

    ComponentRegistry& ComponentRegistry::Get()
    {
        // 静的初期化の順番が決まっていないので、最初に呼ばれたときに作る。
        static ComponentRegistry instance;
        return instance;
    }

    void ComponentRegistry::Register(ComponentOps ops)
    {
        const auto position = std::ranges::lower_bound(this->operations, ops.GetTypeName(), {},
                                                       [](const ComponentOps& item) { return item.GetTypeName(); });
        Check(position == this->operations.end() || position->GetTypeName() != ops.GetTypeName(),
              "同じ名前のコンポーネントの操作を 2 回登録した");
        this->operations.insert(position, std::move(ops));
    }

    std::optional<std::reference_wrapper<const ComponentOps>> ComponentRegistry::Find(std::string_view type_name) const
    {
        const auto position = std::ranges::lower_bound(this->operations, type_name, {},
                                                       [](const ComponentOps& item) { return item.GetTypeName(); });
        if (position == this->operations.end() || position->GetTypeName() != type_name)
        {
            return std::nullopt;
        }
        return std::cref(*position);
    }

    std::span<const ComponentOps> ComponentRegistry::GetAll() const
    {
        return this->operations;
    }
}
