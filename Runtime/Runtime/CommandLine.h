#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "Core/Result.h"
#include "EditorLink/EditorSession.h"

namespace SDEngine
{
    struct CommandLineOptions
    {
        // 0 は、ウィンドウが閉じられるまで描き続ける。--scene のときは 1 フレームとして扱う。
        uint32_t frame_count = 0;
        bool debug_layer = false;
        // D-EDT-16。GPU-Based Validation は遅いので、付けたときだけ有効にする。
        bool gpu_validation = false;
        // 窓を作らず、このテストシーンを描画先のテクスチャに描く（D-TST-08）。
        std::optional<std::string> scene;
        std::optional<std::filesystem::path> capture_path;
        std::optional<std::filesystem::path> compare_path;
        // シェーダを読み、見張るフォルダ（D-ENG-57）。無ければ、元のフォルダ Runtime/Shaders/、それも無ければ exe
        // の隣の Shaders/。
        std::optional<std::filesystem::path> shader_dir;
        // Tests/Data/ の場所（テストシーンが Sponza などを読む）。無ければ exe の場所から上へたどって探す。
        std::optional<std::filesystem::path> data_dir;
        // 窓に描くとき、三角形の代わりに、この glTF を簡易ライティングで描く（FR-RHI-06）。
        std::optional<std::filesystem::path> gltf_path;
        // 空でないときは、protocol.json と schema.json をこのフォルダに書いて終わる（D3D12 もウィンドウも作らない）。
        std::string emit_protocol_directory;
        // 値があるときは、D3D12 の初期化の前に、この 127.0.0.1:<port> のエディタにつなぐ（Q-EDT-13）。
        std::optional<EditorLink::Endpoint> editor_endpoint;
    };

    // arguments は、プログラム名を除いた引数。失敗の理由（日本語）を返す。
    [[nodiscard]] Result<CommandLineOptions, std::string> ParseCommandLine(std::span<const std::string_view> arguments);
}
