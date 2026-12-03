#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include <wrl/client.h>

#include "Core/Result.h"
#include "RenderHardwareInterface/QueueKind.h"
#include "RenderHardwareInterface/RaytracingSupport.h"

struct ID3D12Device;
struct ID3D12CommandQueue;
struct ID3D12InfoQueue1;
struct IDXGIFactory6;
struct IDXGIAdapter1;

namespace SDEngine::RenderHardwareInterface
{
    class CommandList;
    class Fence;
    class MemoryAllocator;

    struct DeviceDesc
    {
        // Debug Layer を有効にする。メッセージは抑制せず、エラーと警告を数えてログに書く。
        bool enable_debug_layer = false;
        bool enable_gpu_based_validation = false;
    };

    class Device
    {
      public:
        [[nodiscard]] static Result<std::unique_ptr<Device>> Create(const DeviceDesc& desc);

        ~Device();
        Device(const Device&) = delete;
        Device& operator=(const Device&) = delete;

        [[nodiscard]] ID3D12Device* GetD3D12Device() const noexcept;
        [[nodiscard]] ID3D12CommandQueue* GetDirectQueue() const noexcept;
        // Async Compute 用のコンピュートのキュー（D3D12_COMMAND_LIST_TYPE_COMPUTE）。
        [[nodiscard]] ID3D12CommandQueue* GetComputeQueue() const noexcept;
        [[nodiscard]] ID3D12CommandQueue* GetQueue(QueueKind kind) const noexcept;
        // キューの GPU の時計と CPU の時計（QPC）の組。キューの時計を突き合わせられなければ失敗を返す。
        [[nodiscard]] Result<QueueClockSample> GetClockCalibration(QueueKind kind) const;
        // キューのタイムスタンプの 1 秒あたりの tick の数。
        [[nodiscard]] Result<uint64_t> GetTimestampFrequency(QueueKind kind) const;
        [[nodiscard]] IDXGIFactory6* GetFactory() const noexcept;
        // GPU の完了を測る時間軸は、キューごとに 1 つ。WaitForIdle とフレームが同じものを使う。
        [[nodiscard]] Fence& GetFence() noexcept;
        [[nodiscard]] MemoryAllocator& GetMemoryAllocator() noexcept;

        // 画像のマニフェストに書く GPU の名前とドライバの版。GPU かドライバが違うと golden が古い。
        // ドライバの版は取れなければ "unknown"。
        [[nodiscard]] std::string_view GetAdapterName() const noexcept;
        [[nodiscard]] std::string_view GetDriverVersion() const noexcept;

        // Debug Layer のエラー（CORRUPTION を含む）と警告の数。Debug Layer が無効なら 0。
        [[nodiscard]] uint32_t GetDebugErrorCount() const noexcept;
        [[nodiscard]] uint32_t GetDebugWarningCount() const noexcept;
        [[nodiscard]] uint32_t GetDebugMessageCount() const noexcept;

        // Enhanced Barriers を使えるか（D3D12_OPTIONS12 の EnhancedBarriersSupported）。
        [[nodiscard]] bool SupportsEnhancedBarriers() const noexcept;
        // 起動時に問い合わせた DXR の Tier。
        [[nodiscard]] RaytracingTier GetRaytracingTier() const noexcept;
        // 起動時に問い合わせた SER の使える範囲。
        [[nodiscard]] ShaderExecutionReorderingSupport GetShaderExecutionReorderingSupport() const noexcept;

        // commands は End で閉じてから渡す。
        [[nodiscard]] Result<void> ExecuteAndWait(CommandList& commands);
        [[nodiscard]] Result<void> WaitForIdle();

      private:
        Device() = default;

        Microsoft::WRL::ComPtr<IDXGIFactory6> factory;
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        Microsoft::WRL::ComPtr<ID3D12Device> device;
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> direct_queue;
        Microsoft::WRL::ComPtr<ID3D12CommandQueue> compute_queue;
        // device より後ろに置く。確保を壊してから device を壊すため。
        std::unique_ptr<MemoryAllocator> memory_allocator;
        std::unique_ptr<Fence> fence;
        Microsoft::WRL::ComPtr<ID3D12InfoQueue1> info_queue;
        std::string adapter_name;
        std::string driver_version;
        uint32_t debug_callback_cookie = 0;
        bool supports_enhanced_barriers = false;
        RaytracingTier raytracing_tier = RaytracingTier::NotSupported;
        ShaderExecutionReorderingSupport shader_execution_reordering = ShaderExecutionReorderingSupport::None;

      public:
        // Debug Layer のコールバック（.cpp の関数）が数えるので公開する。
        // コールバックはどのスレッドから呼ばれるか決まっていないので atomic にする。
        struct DebugMessageCounters
        {
            std::atomic<uint32_t> errors = 0;
            std::atomic<uint32_t> warnings = 0;
        };

      private:
        DebugMessageCounters debug_counters;
    };
}
