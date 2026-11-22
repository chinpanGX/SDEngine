#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderHardwareInterface/PipelineState.h"

namespace SDEngine::RenderHardwareInterface
{
    class Device;
    class RootSignature;
    struct ShaderBinary;

    struct ShaderReference
    {
        std::string path;
        std::string entry_point;
    };

    // PSO を作る設定。同じ設定の PSO は 2 回作らない。
    struct GraphicsPipelineDesc
    {
        ShaderReference vertex;
        ShaderReference pixel;
        Format format = Format::Rgba8Unorm;
    };

    // 差し替えても変わらない PSO の指標。呼び出し側はこれを持ち、毎フレーム Get で今の PSO を受け取る。
    struct PipelineHandle
    {
        static constexpr uint32_t INVALID_INDEX = UINT32_MAX;

        uint32_t index = INVALID_INDEX;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return this->index != INVALID_INDEX;
        }
        [[nodiscard]] bool operator==(const PipelineHandle&) const noexcept = default;
    };

    // メモリ上の表だけを持つ。ディスクへの保存は作らない（D-PH-15）。
    // GetOrCreate、Replace、FindAffected、Get はメインスレッドだけで呼ぶ（D-ENG-53。D3D12 のデバイスに触るため）。
    class PipelineCache
    {
      public:
        PipelineCache(Device& device, const RootSignature& root);
        ~PipelineCache();
        PipelineCache(const PipelineCache&) = delete;
        PipelineCache& operator=(const PipelineCache&) = delete;

        // 同じ設定の PSO が既にあれば、作らずにその handle を返す。そのとき vertex と pixel は使わない。
        [[nodiscard]] Result<PipelineHandle> GetOrCreate(const GraphicsPipelineDesc& desc, const ShaderBinary& vertex,
                                                         const ShaderBinary& pixel);

        [[nodiscard]] std::optional<PipelineHandle> Find(const GraphicsPipelineDesc& desc) const;

        // 差し替えのあとは、次に呼んだときから新しい PSO を返す。返した参照は、次の Replace まで有効。
        // 毎フレーム通る。ヒープを確保しない（D-ENG-37）。
        [[nodiscard]] const GraphicsPipelineState& Get(PipelineHandle handle) const;

        [[nodiscard]] const GraphicsPipelineDesc& GetDesc(PipelineHandle handle) const;

        // changed_paths のどれかを、シェーダのファイルか #include したファイルに持つ PSO。
        // 空の一覧には、確保せずに空を返す。
        [[nodiscard]] std::vector<PipelineHandle> FindAffected(std::span<const std::string> changed_paths) const;

        // 新しい PSO を作れたときだけ差し替える。失敗したら前の PSO のまま残す。
        [[nodiscard]] Result<void> Replace(PipelineHandle handle, const ShaderBinary& vertex,
                                           const ShaderBinary& pixel);

        [[nodiscard]] uint32_t GetCount() const noexcept;

      private:
        struct Entry
        {
            GraphicsPipelineDesc desc;
            std::unique_ptr<GraphicsPipelineState> pipeline;
            // シェーダのファイルと #include したファイルの NormalizePathKey。
            std::vector<std::string> watched_keys;
        };

        [[nodiscard]] static std::string MakeKey(const GraphicsPipelineDesc& desc);
        [[nodiscard]] static std::vector<std::string> MakeWatchedKeys(const GraphicsPipelineDesc& desc,
                                                                      const ShaderBinary& vertex,
                                                                      const ShaderBinary& pixel);

        Device& device;
        const RootSignature& root;
        std::vector<Entry> entries;
        std::unordered_map<std::string, PipelineHandle> handles;
    };
}
