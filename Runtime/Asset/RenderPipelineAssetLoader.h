#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "Asset/RenderPipelineAssetDesc.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    struct RenderPipelineAssetError
    {
        std::string message;
    };

    // Render Pipeline Asset のファイル（.renderpipeline。D-ENG-60）の YAML を読む。主のオブジェクトの区切りが
    // --- !u!114 &11400000 でないとき、最上位の鍵が MonoBehaviour でないとき、YAML として読めないときは
    // RenderPipelineAssetError。 無い項目は RenderPipelineAssetDesc の既定値。rapidyaml
    // の例外は、この関数の中で捕まえて Result に変える（D-ENG-14）。
    [[nodiscard]] Result<RenderPipelineAssetDesc, RenderPipelineAssetError> LoadRenderPipelineAsset(
        std::string_view yaml);

    [[nodiscard]] Result<RenderPipelineAssetDesc, RenderPipelineAssetError> LoadRenderPipelineAssetFile(
        const std::filesystem::path& path);

    // directory の直下の .renderpipeline から、使う 1 つを選ぶ。ファイル名の大文字小文字を無視した序数順の先頭
    // （複数あるときは警告をログに出す）。1 つも無ければ nullopt。
    [[nodiscard]] std::optional<std::filesystem::path> SelectRenderPipelineAssetFile(
        const std::filesystem::path& directory);
}
