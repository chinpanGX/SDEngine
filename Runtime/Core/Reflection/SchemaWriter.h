#pragma once

#include <set>
#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

#include "Core/Reflection/TypeInfo.h"

namespace SDEngine
{
    // TypeRegistry から schema.json の文字列を作る。
    // runtimeOnly の型は出さない。同じ登録なら毎回同じバイト列になる。
    [[nodiscard]] std::string WriteSchemaJson();
    // builtinAssets の節（内蔵アセットの GUID と fileID）を足した schema.json。Core は Asset
    // を参照しないので、 節の中身は呼び出し側（EditorLink）が渡す。null のときは節を書かない。
    // include_script_types が false なら、スクリプトの DLL が登録したコンポーネントを書かない。
    [[nodiscard]] std::string WriteSchemaJson(const nlohmann::json& builtin_assets, bool include_script_types = true);
    // スクリプトの DLL が登録したコンポーネントと、そのフィールドが使う enum と構造体だけの schema.json。
    // 節の形は WriteSchemaJson と同じ。volumeOverrides は空で、builtinAssets は書かない。
    [[nodiscard]] std::string WriteScriptSchemaJson();

    // schema.json と protocol.json が同じ形で書く、フィールドと enum の JSON。
    [[nodiscard]] nlohmann::json FieldInfoToSchemaJson(const FieldInfo& field);
    [[nodiscard]] nlohmann::json EnumInfoToSchemaJson(const EnumInfo& info);
    // 構造体の名前とフィールド。
    [[nodiscard]] nlohmann::json StructInfoToSchemaJson(const StructInfo& info);

    // field が使う enum と構造体の名前を、enums と structs に足す（リストの要素と、構造体の中のフィールドも含む）。
    // 構造体が TypeRegistry に登録されていないのはバグとして止める。
    void CollectFieldTypeNames(const FieldInfo& field, std::set<std::string>& enums, std::set<std::string>& structs);

    // document（ハッシュの欄を持たないオブジェクト）に hash_key の欄を足して、ファイルの文字列にする。
    // ハッシュは、欄を除いた document をキーの順に並べて詰めて書いた JSON の Hash64。
    // 欄はオブジェクトの先頭に書く。
    [[nodiscard]] std::string WriteHashedJson(const nlohmann::json& document, std::string_view hash_key);
}
