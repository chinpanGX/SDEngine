#include "pch.h"
#include "EditorLink/Protocol/ProtocolWriter.h"

#include <set>

#include "Asset/BuiltinAssets.h"
#include "Core/Assert.h"
#include "Core/Reflection/SchemaWriter.h"
#include "Core/Reflection/TypeRegistry.h"
#include "EditorLink/Protocol/MessageRegistry.h"

namespace SDEngine::EditorLink
{
    std::string WriteEditorSchemaJson()
    {
        // スクリプトの型は、プロジェクトごとに違う。エディタの schema.json と照合するハッシュに入れると、スクリプトを
        // 持つプロジェクトで合わなくなる。スクリプトの型は、プロジェクトのスクリプトの型の schema に書く。
        return WriteSchemaJson(Asset::BuiltinAssets::ToSchemaJson(), false);
    }

    std::string WriteProtocolJson()
    {
        nlohmann::json messages = nlohmann::json::array();
        // 型名の順に並べ、使う enum は名前の順に 1 回ずつ書く。登録の順に依存しないため。
        std::set<std::string> used_enums;
        std::set<std::string> used_structs;
        for (const MessageInfo& message : MessageRegistry::Get().GetMessages())
        {
            nlohmann::json fields = nlohmann::json::array();
            for (const FieldInfo& field : message.fields)
            {
                fields.push_back(FieldInfoToSchemaJson(field));
                CollectFieldTypeNames(field, used_enums, used_structs);
            }
            messages.push_back(
                {{"type", message.type_name}, {"kind", ToString(message.kind)}, {"fields", std::move(fields)}});
        }

        nlohmann::json enums = nlohmann::json::array();
        for (const std::string& name : used_enums)
        {
            const auto info = TypeRegistry::Get().FindEnum(name);
            Check(info.has_value(), "メッセージが使う enum が登録されていない");
            enums.push_back(EnumInfoToSchemaJson(info->get()));
        }

        nlohmann::json structs = nlohmann::json::array();
        for (const std::string& name : used_structs)
        {
            structs.push_back(StructInfoToSchemaJson(TypeRegistry::Get().FindStruct(name)->get()));
        }

        nlohmann::json document = nlohmann::json::object();
        document["messages"] = std::move(messages);
        document["enums"] = std::move(enums);
        document["structs"] = std::move(structs);
        return WriteHashedJson(document, "protocolHash");
    }
}
