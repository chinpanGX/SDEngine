#pragma once

#include <cstdint>
#include <memory>

#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"

struct ImGuiContext;
struct ImTextureData;

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
    class GraphicsPipelineState;
    class RootSignature;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    class TextureUploader;

    // ビューポート内の Dear ImGui を、このエンジンの RHI で描く（FR-SV-02。D-ENG-08）。ImGui のコンテキストを 1
    // つ持つ。
    // プラットフォームの入力は受けない（ビューポート内の表示は、いまは見るだけ）。表示の大きさは、描く先の画素の大きさ。
    // 頂点とインデックスは、アップロードのリング（D-ENG-68）に書いて bindless で読む。フォントなどのテクスチャは、
    // ImGui の ImTextureData の要求（作る、更新する、捨てる）に従って、TextureUploader で GPU に載せる。
    //
    // 使い方: BeginFrame → ImGui の呼び出し（GetContext() が現在のコンテキスト）→ Render。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。device、heap、frames、textures より先に壊す。
    // ImGui のコンテキストは同時に 1 つだけ（現在のコンテキストは、各メソッドが自分のものに切り替える）。
    class ImGuiRenderer
    {
      public:
        // textures の Collect は、呼び出し側が毎フレーム呼ぶ（BeginFrame のあと）。
        [[nodiscard]] static Result<std::unique_ptr<ImGuiRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, TextureUploader& textures,
            RenderHardwareInterface::Format color_format);

        ~ImGuiRenderer();
        ImGuiRenderer(const ImGuiRenderer&) = delete;
        ImGuiRenderer& operator=(const ImGuiRenderer&) = delete;

        [[nodiscard]] ImGuiContext* GetContext() const noexcept
        {
            return this->context;
        }

        // ImGui のフレームを始める（現在のコンテキストにする）。width と height は描く先の画素の大きさ。
        void BeginFrame(uint32_t width, uint32_t height, float delta_seconds = 1.0f / 60.0f);

        // BeginFrame からの ImGui の呼び出しを閉じ、target に描く（target の中身の上に、アルファでブレンドする）。
        // 今のフレームのコマンドリストに記録するので、BeginFrame と EndFrame のあいだに呼ぶ。
        void Render(RenderHardwareInterface::Texture& target);

        // 今のフレームで描いた頂点と描画の数（テスト用）。
        [[nodiscard]] uint32_t GetLastVertexCount() const noexcept
        {
            return this->last_vertex_count;
        }
        [[nodiscard]] uint32_t GetLastDrawCount() const noexcept
        {
            return this->last_draw_count;
        }

      private:
        ImGuiRenderer(RenderHardwareInterface::DescriptorHeap& heap, RenderHardwareInterface::FrameResources& frames,
                      TextureUploader& textures);

        // ImGui の要求に従って、テクスチャを作る、更新する、捨てる。
        void UpdateTexture(ImTextureData& texture);

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        TextureUploader& textures;
        ImGuiContext* context = nullptr;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> pipeline;
        uint32_t ring_srv_index = 0;
        uint32_t last_vertex_count = 0;
        uint32_t last_draw_count = 0;
    };
}
