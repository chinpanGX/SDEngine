#pragma once

#include <concepts>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "Core/Result.h"
#include "RenderGraph/PassFunction.h"
#include "RenderGraph/RenderGraphBuilder.h"
#include "RenderGraph/RenderGraphContext.h"
#include "RenderGraph/RenderGraphResources.h"

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class Texture;
}

namespace SDEngine::RenderGraph
{
    class TransientResourcePool;

    // execute のキャプチャの上限（バイト）。06 以降のパスで足りなくなったら、理由をここに書いて上げる。
    inline constexpr uint32_t PASS_FUNCTION_CAPACITY = 64;
    using ExecuteFunction = Detail::PassFunction<PASS_FUNCTION_CAPACITY>;

    // パスの枠。フレームをまたいで使い回し、名前と並びの容量を残す（D-ENG-37、D-ENG-54）。
    struct RenderPass
    {
        std::string name;
        std::vector<TextureHandle> reads;
        std::vector<TextureHandle> writes;
        std::vector<TextureHandle> creates;
        bool allow_culling = true;
        // カリング（FR-RG-03）の根。取り込んだリソースに書くパスと、AllowPassCulling(false) のパス。
        bool is_root = false;
        ExecuteFunction execute;
    };

    // リソースの枠。パスの枠と同じく使い回す。
    struct ResourceRecord
    {
        std::string name;
        TextureDesc desc;
        bool is_imported = false;
        RenderHardwareInterface::Texture* imported_texture = nullptr;
    };

    // Compile() が作る実行の計画。CPU だけで作り、GPU のリソースは作らない。
    struct CompiledGraph
    {
        static constexpr uint32_t NO_TRANSIENT = 0xFFFFFFFFu;

        // 実行するパスの番号。最初は登録した順（FR-RG-02 で実行順を決める）。
        std::vector<uint32_t> pass_order;
        // TransientResourcePool に用意させるリソースの記述子。並びはリソースの番号の順。
        std::vector<TextureDesc> transient_descs;
        // リソースの番号から transient_descs の添字を引く。取り込んだものは NO_TRANSIENT。
        std::vector<uint32_t> transient_index_of_resource;
    };

    // 登録 → コンパイル → 実行（D-RG-01）。登録とコンパイルはデバイス無しで動く。
    class RenderGraph
    {
      public:
        RenderGraph() = default;
        RenderGraph(const RenderGraph&) = delete;
        RenderGraph& operator=(const RenderGraph&) = delete;

        // setup は登録のときにすぐ呼ぶ。execute はとっておいて、Execute のときに呼ぶ。
        // execute に渡したいものは、値でキャプチャするか、グラフより長く生きるものを参照する（setup のローカルは
        // 使えない）。名前は使い回す枠の std::string に代入する（D-ENG-30 の例外。D-ENG-54）。
        template <typename Setup, typename Execute>
            requires std::invocable<Setup&, RenderGraphBuilder&> && std::invocable<Execute&, RenderGraphContext&>
        void AddPass(std::string_view name, Setup&& setup, Execute&& execute)
        {
            RenderPass& pass = this->BeginPass(name);
            RenderGraphBuilder builder(*this, pass);
            setup(builder);
            pass.execute.Assign(std::forward<Execute>(execute));
        }

        // グラフの外のテクスチャ（出力先）を、記述子だけで宣言する。実物は SetImportedTexture で結ぶ。
        [[nodiscard]] TextureHandle ImportTexture(std::string_view name, const ImportedTextureDesc& desc);
        // 実物は、記述子と大きさと形式が同じものを、Execute より前に結ぶ。Execute のあいだ生きていること。
        void SetImportedTexture(TextureHandle handle, RenderHardwareInterface::Texture& texture);

        // 実行の計画を作る。戻り値は、次の Reset か Compile まで有効。
        const CompiledGraph& Compile();

        // 結んでいない取り込みや、記述子と違う実物は、プログラムのバグとして Check で止める。
        // Compile のあとに呼ぶ。
        [[nodiscard]] Result<void> Execute(TransientResourcePool& pool, RenderHardwareInterface::CommandList& commands);

        // 次のフレームのために空にする。枠と容量は残す。
        void Reset();

        [[nodiscard]] uint32_t GetPassCount() const noexcept;
        [[nodiscard]] const RenderPass& GetPass(uint32_t index) const;
        [[nodiscard]] uint32_t GetResourceCount() const noexcept;
        [[nodiscard]] const ResourceRecord& GetResource(TextureHandle handle) const;

      private:
        friend class RenderGraphBuilder;
        friend class RenderGraphContext;

        RenderPass& BeginPass(std::string_view name);
        TextureHandle AddTransientResource(std::string_view name, const TextureDesc& desc);
        [[nodiscard]] bool IsValidHandle(TextureHandle handle) const noexcept;
        [[nodiscard]] bool IsImported(TextureHandle handle) const;

        // 枠は壊さずに数だけ戻す（std::string の容量を、次のフレームで使うため）。
        std::vector<RenderPass> passes;
        uint32_t pass_count = 0;
        std::vector<ResourceRecord> resources;
        uint32_t resource_count = 0;
        CompiledGraph compiled;
        bool is_compiled = false;
        std::vector<RenderHardwareInterface::Texture*> resolved_textures;
        std::vector<uint32_t> resolved_srv_indices;
    };
}
