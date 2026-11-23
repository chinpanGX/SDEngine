#pragma once

#include <filesystem>
#include <functional>
#include <string>

#include "Asset/AssetRegistry.h"
#include "Asset/ModelData.h"
#include "EditorLink/Protocol/Envelope.h"
#include "EditorLink/Protocol/Messages.h"

namespace SDEngine::EditorLink
{
    // モデル（glTF、FBX）のノード構成の問い合わせ QueryNodeTree
    // の受け口（Q-EDT-17。FR-PLC-02）。ランタイムだけが元ファイルを 読む（エディタは GUID と .meta
    // だけを扱う）ので、GUID を GUID の表（AssetRegistry）でパスにして、その場で読んで答える。
    // 読み込みはメインスレッドで行う（大きいモデルは、読み終えるまでフレームが止まる。期限は 30
    // 秒の案）。メインスレッドだけで使う。
    class NodeTreeService
    {
      public:
        using SendFunction = std::function<void(const Envelope&)>;

        // registry と project_root は、呼ぶ側が持ち続ける（registry は参照で持つ）。
        NodeTreeService(SendFunction send, const Asset::AssetRegistry& registry, std::filesystem::path project_root);

        // QueryNodeTree なら処理して true。ほかは何もせず false。壊れた本文は、found = false で答える。
        bool HandleMessage(const Envelope& envelope);

        // 読んだモデルから、応答の中身（found = true、nodes、meshes、materials）を作る。
        [[nodiscard]] static QueryNodeTreeResult BuildResult(const Asset::ModelData& model);

        // GUID から応答を作る（読めなければ found = false と理由）。
        [[nodiscard]] QueryNodeTreeResult Query(const std::string& guid_text) const;

      private:
        SendFunction send;
        const Asset::AssetRegistry& registry;
        std::filesystem::path project_root;
    };
}
