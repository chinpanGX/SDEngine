#pragma once

#include <string>
#include <string_view>

#include <nlohmann/json_fwd.hpp>

#include "Core/Reflection/TypeInfo.h"

namespace SDEngine
{
    // TypeRegistry から schema.json の文字列を作る（21_通信と同期 3.4 節の型情報）。
    // runtimeOnly の型は出さない。同じ登録なら毎回同じバイト列になる。
    [[nodiscard]] std::string WriteSchemaJson();

    // schema.json と protocol.json が同じ形で書く、フィールドと enum の JSON。
    [[nodiscard]] nlohmann::json FieldInfoToSchemaJson(const FieldInfo& field);
    [[nodiscard]] nlohmann::json EnumInfoToSchemaJson(const EnumInfo& info);

    // document（ハッシュの欄を持たないオブジェクト）に hash_key の欄を足して、ファイルの文字列にする。
    // ハッシュは、欄を除いた document をキーの順に並べて詰めて書いた JSON の Hash64。
    // 欄はオブジェクトの先頭に書く。
    [[nodiscard]] std::string WriteHashedJson(const nlohmann::json& document, std::string_view hash_key);
}
