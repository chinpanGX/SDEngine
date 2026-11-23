#include "pch.h"
#include "Core/Reflection/TypeInfo.h"

#include "Core/Reflection/Reflect.h"

namespace SDEngine
{
    const nlohmann::json& FieldCondition::GetValue() const
    {
        static const nlohmann::json NULL_VALUE;
        return this->stored_value ? *this->stored_value : NULL_VALUE;
    }

    FieldCondition FieldCondition::Equals(std::string field, nlohmann::json value)
    {
        FieldCondition condition;
        condition.op = Operator::Equal;
        condition.field = std::move(field);
        condition.stored_value = std::make_shared<const nlohmann::json>(std::move(value));
        return condition;
    }

    FieldCondition FieldCondition::NotEquals(std::string field, nlohmann::json value)
    {
        FieldCondition condition;
        condition.op = Operator::NotEqual;
        condition.field = std::move(field);
        condition.stored_value = std::make_shared<const nlohmann::json>(std::move(value));
        return condition;
    }

    FieldCondition FieldCondition::In(std::string field, std::vector<nlohmann::json> values)
    {
        FieldCondition condition;
        condition.op = Operator::In;
        condition.field = std::move(field);
        nlohmann::json array = nlohmann::json::array();
        for (nlohmann::json& value : values)
        {
            array.push_back(std::move(value));
        }
        condition.stored_value = std::make_shared<const nlohmann::json>(std::move(array));
        return condition;
    }

    FieldCondition FieldCondition::And(std::vector<FieldCondition> children)
    {
        FieldCondition condition;
        condition.op = Operator::And;
        condition.children = std::move(children);
        return condition;
    }

    FieldCondition FieldCondition::Or(std::vector<FieldCondition> children)
    {
        FieldCondition condition;
        condition.op = Operator::Or;
        condition.children = std::move(children);
        return condition;
    }

    std::optional<std::reference_wrapper<const FieldInfo>> StructInfo::FindField(std::string_view field_name) const
    {
        const auto found = std::ranges::find(this->fields, field_name, &FieldInfo::name);
        if (found == this->fields.end())
        {
            return std::nullopt;
        }
        return std::cref(*found);
    }

    nlohmann::json StructInfo::ToJson(const void* value) const
    {
        nlohmann::json object = nlohmann::json::object();
        for (const FieldInfo& field : this->fields)
        {
            object[field.name] = field.read(value);
        }
        return object;
    }

    Result<void, FieldError> StructInfo::FromJson(void* value, const nlohmann::json& json) const
    {
        if (!json.is_object())
        {
            return std::unexpected(FieldError::BadValue);
        }
        for (const FieldInfo& field : this->fields)
        {
            const auto found = json.find(field.name);
            if (found == json.end())
            {
                continue;
            }
            if (const auto result = field.write(value, *found); !result)
            {
                return result;
            }
        }
        return {};
    }

    std::optional<std::reference_wrapper<const FieldInfo>> ComponentTypeInfo::FindField(std::string_view name) const
    {
        const auto found = std::ranges::find(this->fields, name, &FieldInfo::name);
        if (found == this->fields.end())
        {
            return std::nullopt;
        }
        return std::cref(*found);
    }

    nlohmann::json ComponentTypeInfo::ToJson(const void* component) const
    {
        nlohmann::json object = nlohmann::json::object();
        for (const FieldInfo& field : this->fields)
        {
            object[field.name] = field.read(component);
        }
        return object;
    }

    Result<void, FieldError> ComponentTypeInfo::FromJson(void* component, const nlohmann::json& value) const
    {
        if (!value.is_object())
        {
            return std::unexpected(FieldError::BadValue);
        }
        // 未知の名前は、書き込みを始める前に断る（半分だけ書いた状態を減らす）。
        for (const auto& [name, field_value] : value.items())
        {
            if (!this->FindField(name))
            {
                return std::unexpected(FieldError::UnknownField);
            }
        }
        for (const FieldInfo& field : this->fields)
        {
            const auto found = value.find(field.name);
            if (found == value.end())
            {
                continue;
            }
            if (const auto result = field.write(component, *found); !result)
            {
                return result;
            }
        }
        return {};
    }

    std::vector<std::string> SplitEnumNames(std::string_view names)
    {
        std::vector<std::string> result;
        std::string current;
        for (const char c : names)
        {
            if (c == ',')
            {
                result.push_back(std::move(current));
                current.clear();
            }
            else if (c != ' ' && c != '\t' && c != '\n' && c != '\r')
            {
                current.push_back(c);
            }
        }
        if (!current.empty())
        {
            result.push_back(std::move(current));
        }
        return result;
    }
}
