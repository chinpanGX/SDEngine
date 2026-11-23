#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Asset/AssetGuid.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    // サブアセット（メッシュ、マテリアル、テクスチャなど）の 1 行。ModelImporter の subAssets の表（02_規約 §3.3）。
    struct MetaSubAsset
    {
        std::string type;
        std::string name;
        int64_t file_id = 0;
    };

    // `.meta`（YAML）の中身。書くのはエディタだけで、ランタイムは読むだけ（D-ENG-13）。
    // インポータの設定のうち、ランタイムが使うものだけを取り出す（ほかは読み飛ばす）。
    struct MetaFileData
    {
        int32_t file_format_version = 0;
        AssetGuid guid;
        // インポータの欄の名前（TextureImporter、ModelImporter、DefaultImporter、NativeFormatImporter）。欄が無いときは空。
        std::string importer;
        // NativeFormatImporter の mainObjectFileID。
        std::optional<int64_t> main_object_file_id;
        std::vector<MetaSubAsset> sub_assets;
    };

    struct MetaFileError
    {
        std::string message;
    };

    // `.meta` の YAML を読む。YAML の文法の誤り、fileFormatVersion か guid が無い・形が違うときは MetaFileError。
    // rapidyaml の例外は、この関数の中で捕まえて Result に変える（D-ENG-14）。
    [[nodiscard]] Result<MetaFileData, MetaFileError> ReadMetaFile(std::string_view text);

    // その拡張子のファイルが `.meta` を持つか。C# の MetaFile.IsSupported と同じ表（FR-PRJ-05、D-ENG-53）。
    // 足すときは、両方の表に足す（テストが同じ一覧で確かめる）。
    [[nodiscard]] bool HasMeta(std::string_view path) noexcept;
}
