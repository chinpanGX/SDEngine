#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Core/Guid.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    // シーンのファイルの 1 つのドキュメント（`--- !u!<クラス ID> &<fileID>`）。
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
        // 区切りの行の終わりに ` stripped` がある（Prefab のインスタンスの中身を指すだけの GameObject と Transform）。
        // serializedVersion を持たない。
        bool stripped = false;

        // GameObject のドキュメント: m_EntityGuid、m_StaticEditorFlags、m_Component（コンポーネントの fileID の並び）。
        std::optional<std::string> entity_guid;
        std::optional<int64_t> static_editor_flags;
        std::optional<std::vector<int64_t>> components;

        // コンポーネントのドキュメント: m_GameObject（持ち主の GameObject の fileID）、m_TypeName（114 の型名）。
        std::optional<int64_t> game_object;
        std::optional<std::string> type_name;
        // スクリプトのコンポーネントのドキュメント: m_Script の guid（型を宣言する .h の GUID。ハイフンなし、小文字の
        // 16 進数 32 桁）。このドキュメントは m_TypeName を持たない。type_name は、ResolveScriptTypes が GUID
        // から引いて入れる。
        std::optional<std::string> script_guid;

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
    // rapidyaml の例外は、この関数の中で捕まえて Result に変える。
    // PrefabInstance と stripped のドキュメントは、読んだまま残す（展開しない）。
    [[nodiscard]] Result<SceneFileData, SceneFileError> ParseSceneYaml(std::string_view text);

    // Prefab の GUID（ハイフンなし、小文字の 16 進数 32 桁）から、`.prefab` の YAML を引く。無ければ std::nullopt。
    using PrefabTextSource = std::function<std::optional<std::string>(std::string_view guid_text)>;

    // スクリプトの .h の GUID（ハイフンなし、小文字の 16 進数 32 桁）から、その .h
    // が宣言するコンポーネントの型名を引く。 無ければ std::nullopt。
    using ScriptTypeSource = std::function<std::optional<std::string>(std::string_view guid_text)>;

    // m_Script で指すドキュメントの type_name を、scripts で引いて入れる。scripts が空のときと、引けない GUID
    // のドキュメントは、type_name が空のまま残る（読み込む側は、登録の無い型として捨てる）。
    void ResolveScriptTypes(SceneFileData& data, const ScriptTypeSource& scripts);

    // 読んだあとに、m_Script の型名を scripts で引き、ExpandPrefabs（Asset/PrefabExpander.h）で PrefabInstance
    // をエンティティに展開する。source が空のときは、どのインスタンスも元の Prefab が無いものとして扱う。
    [[nodiscard]] Result<SceneFileData, SceneFileError> ParseSceneYaml(std::string_view text,
                                                                       const PrefabTextSource& source,
                                                                       const ScriptTypeSource& scripts = {});

    // GameObject の fileID。エンティティの GUID の下位 64 bit（表記の後ろ 16 桁）を符号付きにしたもの。
    [[nodiscard]] int64_t EntityFileId(const Guid& guid) noexcept;

    // コンポーネントの fileID。エンティティの GUID の 16 バイトに型名の UTF-8 をつないだものの Hash64 を、
    // 符号付きにしたもの。保存のたびに変わらない。
    [[nodiscard]] int64_t ComponentFileId(const Guid& guid, std::string_view type_name);

    // ParseSceneYaml の逆。C# のエディタが書くのと同じ形（鍵の並び、インデント、引用符）で書く。
    // ランタイムはシーンのファイルを書かないので、比べるためだけに使う。
    [[nodiscard]] std::string EmitSceneYaml(const SceneFileData& data);
}
