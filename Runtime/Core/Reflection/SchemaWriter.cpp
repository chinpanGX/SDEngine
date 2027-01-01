#include "pch.h"
#include "Core/Reflection/SchemaWriter.h"

#include "Core/Assert.h"
#include "Core/Hash64.h"
#include "Core/Reflection/FieldJson.h"
#include "Core/Reflection/TypeRegistry.h"

namespace SDEngine
{
    namespace
    {
        std::string_view FieldTypeName(FieldType type)
        {
            switch (type)
            {
            case FieldType::Bool:
                return "bool";
            case FieldType::Int:
                return "int";
            case FieldType::Float:
                return "float";
            case FieldType::Vec2:
                return "vec2";
            case FieldType::Vec3:
                return "vec3";
            case FieldType::Vec4:
                return "vec4";
            case FieldType::Quat:
                return "quat";
            case FieldType::Color:
                return "color";
            case FieldType::String:
                return "string";
            case FieldType::Enum:
                return "enum";
            case FieldType::LayerMask:
                return "layerMask";
            case FieldType::Ref:
                return "ref";
            case FieldType::Curve:
                return "curve";
            case FieldType::List:
                return "list";
            case FieldType::Struct:
                return "struct";
            case FieldType::Int64:
                return "int64";
            case FieldType::Json:
                return "json";
            case FieldType::Gradient:
                return "gradient";
            case FieldType::Double:
                return "double";
            }
            Check(false, "知らない FieldType");
            return {};
        }

        std::string_view OperatorName(FieldCondition::Operator op)
        {
            switch (op)
            {
            case FieldCondition::Operator::Equal:
                return "==";
            case FieldCondition::Operator::NotEqual:
                return "!=";
            case FieldCondition::Operator::In:
                return "in";
            case FieldCondition::Operator::And:
                return "and";
            case FieldCondition::Operator::Or:
                return "or";
            }
            Check(false, "知らない FieldCondition::Operator");
            return {};
        }

        nlohmann::json ConditionToJson(const FieldCondition& condition)
        {
            nlohmann::json json = nlohmann::json::object();
            json["op"] = OperatorName(condition.op);
            if (condition.op == FieldCondition::Operator::And || condition.op == FieldCondition::Operator::Or)
            {
                nlohmann::json children = nlohmann::json::array();
                for (const FieldCondition& child : condition.children)
                {
                    children.push_back(ConditionToJson(child));
                }
                json["children"] = std::move(children);
            }
            else
            {
                json["field"] = condition.field;
                json["value"] = condition.GetValue();
            }
            return json;
        }

        nlohmann::json MetaToJson(const FieldMeta& meta)
        {
            nlohmann::json json = nlohmann::json::object();
            if (meta.min)
            {
                json["min"] = FieldToJson(*meta.min);
            }
            if (meta.max)
            {
                json["max"] = FieldToJson(*meta.max);
            }
            if (meta.range)
            {
                json["range"] = nlohmann::json::array({FieldToJson(meta.range->min), FieldToJson(meta.range->max)});
            }
            if (!meta.tooltip.empty())
            {
                json["tooltip"] = meta.tooltip;
            }
            if (!meta.header.empty())
            {
                json["header"] = meta.header;
            }
            if (meta.hide_in_inspector)
            {
                json["hideInInspector"] = true;
            }
            if (meta.hdr)
            {
                json["hdr"] = true;
            }
            if (meta.show_alpha)
            {
                json["showAlpha"] = true;
            }
            if (meta.multiline)
            {
                json["multiline"] = true;
            }
            if (!meta.unit.empty())
            {
                json["unit"] = meta.unit;
            }
            if (meta.step)
            {
                json["step"] = FieldToJson(*meta.step);
            }
            if (!meta.enum_labels.empty())
            {
                json["enumLabels"] = meta.enum_labels;
            }
            if (!meta.display_name.empty())
            {
                json["displayName"] = meta.display_name;
            }
            if (meta.omit_default)
            {
                json["omitDefault"] = true;
            }
            return json;
        }

        nlohmann::json RefToJson(const RefInfo& ref)
        {
            nlohmann::json json = nlohmann::json::object();
            json["kind"] = ref.kind == RefKind::Asset ? "asset" : "entity";
            if (!ref.asset_type.empty())
            {
                json["assetType"] = ref.asset_type;
            }
            if (!ref.required_components.empty())
            {
                json["requires"] = ref.required_components;
            }
            return json;
        }

        nlohmann::json ComponentToJson(const ComponentTypeInfo& component)
        {
            nlohmann::json json = nlohmann::json::object();
            json["type"] = component.type_name;
            json["category"] = component.category;
            json["classId"] = component.class_id;
            json["serializedVersion"] = component.serialized_version;
            json["formerNames"] = component.former_names;
            nlohmann::json fields = nlohmann::json::array();
            for (const FieldInfo& field : component.fields)
            {
                fields.push_back(FieldInfoToSchemaJson(field));
            }
            json["fields"] = std::move(fields);
            return json;
        }
    }

    nlohmann::json FieldInfoToSchemaJson(const FieldInfo& field)
    {
        nlohmann::json json = nlohmann::json::object();
        json["name"] = field.name;
        json["ftype"] = FieldTypeName(field.type);
        if (field.type == FieldType::Enum)
        {
            json["enum"] = field.enum_name;
        }
        if (field.type == FieldType::Struct)
        {
            json["struct"] = field.struct_name;
        }
        if (field.element)
        {
            json["element"] = FieldInfoToSchemaJson(*field.element);
        }
        if (field.ref)
        {
            json["ref"] = RefToJson(*field.ref);
        }
        json["default"] = field.default_value();
        json["meta"] = MetaToJson(field.meta);
        if (field.visible_if)
        {
            json["visibleIf"] = ConditionToJson(*field.visible_if);
        }
        if (field.enabled_if)
        {
            json["enabledIf"] = ConditionToJson(*field.enabled_if);
        }
        return json;
    }

    nlohmann::json EnumInfoToSchemaJson(const EnumInfo& info)
    {
        nlohmann::json values = nlohmann::json::array();
        for (const EnumValueInfo& value : info.values)
        {
            values.push_back({{"name", value.name}, {"value", value.value}});
        }
        return {{"name", info.name}, {"values", std::move(values)}};
    }

    nlohmann::json StructInfoToSchemaJson(const StructInfo& info)
    {
        nlohmann::json fields = nlohmann::json::array();
        for (const FieldInfo& field : info.fields)
        {
            fields.push_back(FieldInfoToSchemaJson(field));
        }
        return {{"name", info.name}, {"fields", std::move(fields)}};
    }

    void CollectFieldTypeNames(const FieldInfo& field, std::set<std::string>& enums, std::set<std::string>& structs)
    {
        if (field.type == FieldType::Enum)
        {
            enums.insert(field.enum_name);
        }
        if (field.element)
        {
            CollectFieldTypeNames(*field.element, enums, structs);
        }
        if (field.type == FieldType::Struct && structs.insert(field.struct_name).second)
        {
            const auto info = TypeRegistry::Get().FindStruct(field.struct_name);
            Check(info.has_value(), "フィールドが使う構造体が登録されていない");
            for (const FieldInfo& member : info->get().fields)
            {
                CollectFieldTypeNames(member, enums, structs);
            }
        }
    }

    std::string WriteHashedJson(const nlohmann::json& document, std::string_view hash_key)
    {
        Check(document.is_object(), "ハッシュを足す JSON はオブジェクトでなければならない");
        Check(!document.contains(hash_key), "ハッシュの欄は、足す前の JSON に書かない");

        // キーは std::map の順（辞書順）に並ぶので、同じ内容なら同じ文字列になる。
        const std::string hash = FormatHash(Hash64(document.dump()));
        const std::string body = document.dump(2);
        const std::string hash_line = std::format("  \"{}\": \"{}\"", hash_key, hash);
        if (document.empty())
        {
            return std::format("{{\n{}\n}}\n", hash_line);
        }
        // 空でないオブジェクトの dump(2) は "{\n" で始まる。ハッシュの行を先頭に差し込む。
        return std::format("{{\n{},\n{}\n", hash_line, std::string_view(body).substr(2));
    }

    std::string WriteSchemaJson()
    {
        return WriteSchemaJson(nlohmann::json());
    }

    std::string WriteScriptSchemaJson()
    {
        nlohmann::json components = nlohmann::json::array();
        std::set<std::string> used_enums;
        std::set<std::string> used_structs;
        for (const ComponentTypeInfo& component : TypeRegistry::Get().GetComponents())
        {
            if (component.is_script && !component.runtime_only)
            {
                components.push_back(ComponentToJson(component));
                for (const FieldInfo& field : component.fields)
                {
                    CollectFieldTypeNames(field, used_enums, used_structs);
                }
            }
        }
        // enum には、どの DLL が登録したかの印が無い。スクリプトのコンポーネントが使うものだけを書く。
        // 組み込みの enum と構造体を使っていれば、ここにも書かれる（読む側は、組み込みの定義を優先する）。
        nlohmann::json enums = nlohmann::json::array();
        for (const std::string& name : used_enums)
        {
            const auto info = TypeRegistry::Get().FindEnum(name);
            Check(info.has_value(), "フィールドが使う enum が登録されていない");
            enums.push_back(EnumInfoToSchemaJson(info->get()));
        }
        nlohmann::json structs = nlohmann::json::array();
        for (const std::string& name : used_structs)
        {
            structs.push_back(StructInfoToSchemaJson(TypeRegistry::Get().FindStruct(name)->get()));
        }
        nlohmann::json document = nlohmann::json::object();
        document["components"] = std::move(components);
        document["volumeOverrides"] = nlohmann::json::array();
        document["enums"] = std::move(enums);
        document["structs"] = std::move(structs);
        return WriteHashedJson(document, "schemaHash");
    }

    std::string WriteSchemaJson(const nlohmann::json& builtin_assets, bool include_script_types)
    {
        nlohmann::json components = nlohmann::json::array();
        // コンポーネントのフィールドが使う構造体だけを書く（メッセージだけの構造体は protocol.json に書く）。
        std::set<std::string> used_enums;
        std::set<std::string> used_structs;
        for (const ComponentTypeInfo& component : TypeRegistry::Get().GetComponents())
        {
            if (!component.runtime_only && (include_script_types || !component.is_script))
            {
                components.push_back(ComponentToJson(component));
                for (const FieldInfo& field : component.fields)
                {
                    CollectFieldTypeNames(field, used_enums, used_structs);
                }
            }
        }
        // オーバーライドのフィールドも、使う enum と構造体を集める（enums は全部書く）。
        nlohmann::json volume_overrides = nlohmann::json::array();
        for (const ComponentTypeInfo& info : TypeRegistry::Get().GetVolumeOverrides())
        {
            volume_overrides.push_back(ComponentToJson(info));
            for (const FieldInfo& field : info.fields)
            {
                CollectFieldTypeNames(field, used_enums, used_structs);
            }
        }
        nlohmann::json structs = nlohmann::json::array();
        for (const std::string& name : used_structs)
        {
            structs.push_back(StructInfoToSchemaJson(TypeRegistry::Get().FindStruct(name)->get()));
        }
        nlohmann::json enums = nlohmann::json::array();
        for (const EnumInfo& info : TypeRegistry::Get().GetEnums())
        {
            enums.push_back(EnumInfoToSchemaJson(info));
        }
        nlohmann::json document = nlohmann::json::object();
        document["components"] = std::move(components);
        document["volumeOverrides"] = std::move(volume_overrides);
        document["enums"] = std::move(enums);
        document["structs"] = std::move(structs);
        if (!builtin_assets.is_null())
        {
            document["builtinAssets"] = builtin_assets;
        }
        return WriteHashedJson(document, "schemaHash");
    }
}
