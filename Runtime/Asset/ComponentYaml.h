#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

// 公開ヘッダは json_fwd だけを読む（D-ENG-35）。
#include <nlohmann/json_fwd.hpp>

#include "Core/Guid.h"
#include "Core/Reflection/TypeInfo.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    // エンティティ参照の GUID と、YAML の GameObject の fileID の対応（D-ENG-62 (4)）。
    // 対応表はシーン全体で決まる（FR-ECS-06）ので、呼び出し側が渡す。無参照は対応表なしで `{fileID: 0}` になる。
    struct YamlEntityIds
    {
        std::function<std::optional<int64_t>(const Guid&)> to_file_id;
        std::function<std::optional<Guid>(int64_t)> from_file_id;
    };

    // 文字列の値を、YAML の二重引用符の文字列にする。フィールドでも m_TypeName でも同じ書き方にする。
    [[nodiscard]] std::string QuoteYamlString(std::string_view value);

    // コンポーネントのフィールドの値（ComponentTypeInfo::ToJson の形の JSON のオブジェクト）を、
    // YAML の項目（`m_<名前>: <値>` の行の並び）にする。値の書き方は D-ENG-61 (1)、項目の名前は ToYamlName()
    // （D-ENG-59 (C)）。シーン全体のファイルの読み書きは SceneFile.h（FR-ECS-06）が、この上に足している。
    [[nodiscard]] Result<std::string, FieldError> WriteComponentYaml(const ComponentTypeInfo& info,
                                                                     const nlohmann::json& fields,
                                                                     const YamlEntityIds& entity_ids = {});

    // WriteComponentYaml の逆。YAML に書いてあるフィールドだけを、型情報の名前の JSON のオブジェクトにして返す。
    // YAML の文法の誤りは BadValue、型情報に無い項目は UnknownField。
    [[nodiscard]] Result<nlohmann::json, FieldError> ReadComponentYaml(const ComponentTypeInfo& info,
                                                                       std::string_view yaml,
                                                                       const YamlEntityIds& entity_ids = {});
}
