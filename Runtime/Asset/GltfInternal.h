#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <string_view>
#include <utility>

#include <cgltf.h>

#include "Asset/ModelData.h"
#include "Core/Result.h"

// ImportGltf と ImportVrm が、glTF の部分を同じ道筋で読むための、Asset の中だけの関数。
// cgltf の実装は GltfImporter.cpp が持つ。
namespace SDEngine::Asset
{
    // cgltf が読んだ glTF。放すときに cgltf_free を呼ぶ。
    class ParsedGltf
    {
      public:
        ParsedGltf() = default;
        explicit ParsedGltf(cgltf_data* data) noexcept : data(data)
        {
        }
        ParsedGltf(const ParsedGltf&) = delete;
        ParsedGltf& operator=(const ParsedGltf&) = delete;
        ParsedGltf(ParsedGltf&& other) noexcept : data(std::exchange(other.data, nullptr))
        {
        }
        ParsedGltf& operator=(ParsedGltf&& other) noexcept
        {
            if (this != &other)
            {
                this->Release();
                this->data = std::exchange(other.data, nullptr);
            }
            return *this;
        }
        ~ParsedGltf()
        {
            this->Release();
        }

        [[nodiscard]] const cgltf_data& Get() const noexcept
        {
            return *this->data;
        }

      private:
        void Release() noexcept
        {
            if (this->data != nullptr)
            {
                cgltf_free(this->data);
                this->data = nullptr;
            }
        }

        cgltf_data* data = nullptr;
    };

    // ファイル（.gltf、.glb）を読み、バッファも読んで検証する。失敗の理由はログに書く。
    [[nodiscard]] Result<ParsedGltf> ParseGltfFile(std::string_view path);

    // バイト列（GLB）を読み、検証する。外部のファイルを指すバッファは読めない。
    [[nodiscard]] Result<ParsedGltf> ParseGltfMemory(std::span<const std::byte> bytes);

    // 読んだ glTF から ModelData を作る（Z の反転と巻き順の反転を含む）。
    // directory は、外部の画像のパスをたどる起点（モデルのあるフォルダ）。
    // source_name は、読めない値のエラーに書く、元のファイルの名前。
    [[nodiscard]] ModelData BuildModelData(const cgltf_data& data, const std::filesystem::path& directory,
                                           std::string_view source_name);
}
