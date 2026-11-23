#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Result.h"

namespace SDEngine::Asset
{
    // シーンのファイルの 1 つのドキュメント（`--- !u!<クラス ID> &<fileID>`）。D-ENG-59、D-ENG-61 (8)。
    // 型の意味は知らない。シーンのファイルの構造の鍵（m_GameObject、m_Children など）だけを取り出し、
    // ほかの項目は fields_yaml（インデントを除いた `m_<名前>: <値>` の行の並び）に残す。
    // fields_yaml は、ComponentYaml の ReadComponentYaml がそのまま読める形。
    struct SceneDocumentData
    {
        // `---` の行（1 始まり）。読み込みのエラーの位置に使う。書くときは 0。
        uint32_t line = 0;
        int32_t class_id = 0;
        int64_t file_id = 0;
        // 最上位の鍵（GameObject、Transform、MonoBehaviour など）。
        std::string top_key;
        int32_t serialized_version = 0;

        // GameObject のドキュメント: m_EntityGuid、m_StaticEditorFlags、m_Component（コンポーネントの fileID の並び）。
        std::optional<std::string> entity_guid;
        std::optional<int64_t> static_editor_flags;
        std::optional<std::vector<int64_t>> components;

        // コンポーネントのドキュメント: m_GameObject（持ち主の GameObject の fileID）、m_TypeName（114 の型名）。
        std::optional<int64_t> game_object;
        std::optional<std::string> type_name;

        // Transform のドキュメント: m_Children と m_Father（どちらも Transform の fileID。根の親は 0）。
        std::optional<std::vector<int64_t>> children;
        std::optional<int64_t> father;

        std::string fields_yaml;
    };

    struct SceneFileData
    {
        std::vector<SceneDocumentData> documents;
    };

    struct SceneFileError
    {
        // 1 始まり。ファイルの行に結び付かないときは 0。
        uint32_t line = 0;
        std::string message;
    };

    // シーンの YAML を読んで、ドキュメントの並びにする。YAML の文法の誤りと、ドキュメントの形の誤りは SceneFileError。
    // rapidyaml の例外は、この関数の中で捕まえて Result に変える（D-ENG-14）。
    [[nodiscard]] Result<SceneFileData, SceneFileError> ParseSceneYaml(std::string_view text);

    // ParseSceneYaml の逆。C# のエディタが書くのと同じ形（鍵の並び、インデント、引用符）で書く。
    // ランタイムはシーンのファイルを書かない（D-EDT-03）ので、比べるためだけに使う。
    [[nodiscard]] std::string EmitSceneYaml(const SceneFileData& data);
}
