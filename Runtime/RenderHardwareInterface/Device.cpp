#include "pch.h"

#include "RenderHardwareInterface/Device.h"

#include "Core/Assert.h"
#include "Core/Log.h"
#include "Core/StringConversion.h"
#include "Core/TerminateHandler.h"
#include "RenderHardwareInterface/CommandList.h"
#include "RenderHardwareInterface/Fence.h"
#include "RenderHardwareInterface/MemoryAllocator.h"
#include "RenderHardwareInterface/RaytracingSupport.h"

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        // bindlessは Resource Binding Tier 3 と SM 6.6 を求める。使えないときも、起動は続けてログに残す。
        void LogBindlessSupport(ID3D12Device& device)
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
            D3D12_FEATURE_DATA_SHADER_MODEL shader_model = {D3D_SHADER_MODEL_6_6};
            if (FAILED(device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))) ||
                FAILED(device.CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shader_model, sizeof(shader_model))))
            {
                LogWarning("bindless に要る機能（Resource Binding Tier、シェーダモデル）を問い合わせられない");
                return;
            }
            const bool is_tier3 = options.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_3;
            const bool is_sm66 = shader_model.HighestShaderModel >= D3D_SHADER_MODEL_6_6;
            const std::string line =
                std::format("Resource Binding Tier: {}、シェーダモデル 6.6: {}",
                            static_cast<int32_t>(options.ResourceBindingTier), is_sm66 ? "対応" : "非対応");
            if (is_tier3 && is_sm66)
            {
                LogInfo(line);
            }
            else
            {
                LogError(line + "（bindless を使えない）");
            }
        }

        // Enhanced Barriersに対応するか。結果を起動ログに 1 行書く。
        bool QueryEnhancedBarriersSupport(ID3D12Device& device)
        {
            D3D12_FEATURE_DATA_D3D12_OPTIONS12 options = {};
            if (FAILED(device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS12, &options, sizeof(options))))
            {
                LogWarning("Enhanced Barriers の対応を問い合わせられない（従来のバリアを使う）");
                return false;
            }
            LogInfo(std::format("Enhanced Barriers: {}", options.EnhancedBarriersSupported ? "対応" : "非対応"));
            return options.EnhancedBarriersSupported != FALSE;
        }

        // DXR の Tier（NFR-01、FR-GI-01）。結果を起動ログに 1 行書く。Tier 1.1 未満は RT を使う機能を登録しない。
        RaytracingTier LogRaytracingTier(ID3D12Device& device)
        {
            const auto tier = QueryRaytracingTier(device);
            const auto text = std::format("DXR Tier: {}", ToString(tier));
            if (tier >= RaytracingTier::Tier1_1)
            {
                LogInfo(text);
            }
            else
            {
                LogWarning(text + "（RayQuery を使う機能を登録しない）");
            }
            return tier;
        }

        // SER（SM 6.9）を使えるか。結果を起動ログに 1 行書く。
        ShaderExecutionReorderingSupport LogShaderExecutionReordering(ID3D12Device& device)
        {
            const auto report = QueryShaderExecutionReordering(device);
            const auto support = DecideSerSupport(report);
            LogInfo(std::format("ShaderExecutionReorderingSupport: {}（shader model 0x{:x}、actually reorders: {}）",
                                ToString(support), report.highest_shader_model, report.actually_reorders));
            return support;
        }

        std::string_view SeverityName(D3D12_MESSAGE_SEVERITY severity)
        {
            switch (severity)
            {
            case D3D12_MESSAGE_SEVERITY_CORRUPTION:
                return "CORRUPTION";
            case D3D12_MESSAGE_SEVERITY_ERROR:
                return "ERROR";
            case D3D12_MESSAGE_SEVERITY_WARNING:
                return "WARNING";
            case D3D12_MESSAGE_SEVERITY_INFO:
                return "INFO";
            case D3D12_MESSAGE_SEVERITY_MESSAGE:
                return "MESSAGE";
            }
            return "UNKNOWN";
        }

        // Debug Layer のコールバック。C のコールバックは例外を捕まえる境目。
        void __stdcall OnDebugMessage(D3D12_MESSAGE_CATEGORY, D3D12_MESSAGE_SEVERITY severity, D3D12_MESSAGE_ID id,
                                      LPCSTR description, void* context)
        {
            auto* counters = static_cast<Device::DebugMessageCounters*>(context);
            const bool is_error =
                severity == D3D12_MESSAGE_SEVERITY_CORRUPTION || severity == D3D12_MESSAGE_SEVERITY_ERROR;
            const bool is_warning = severity == D3D12_MESSAGE_SEVERITY_WARNING;
            if (is_error)
            {
                counters->errors.fetch_add(1, std::memory_order_relaxed);
            }
            else if (is_warning)
            {
                counters->warnings.fetch_add(1, std::memory_order_relaxed);
            }
            else
            {
                return;
            }

            try
            {
                const std::string line = std::format("D3D12 Debug Layer {} (ID {}): {}", SeverityName(severity),
                                                     static_cast<int32_t>(id), description);
                if (is_error)
                {
                    LogError(line);
                }
                else
                {
                    LogWarning(line);
                }
            }
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                LogError(std::format("Debug Layer のメッセージをログに書けなかった: {}",
                                     DescribeException(std::current_exception())));
            }
        }

        // UMD のバージョンの 64 ビットを、4 つの 16 ビットに分けて "a.b.c.d" にする。
        std::string QueryDriverVersion(IDXGIAdapter1& adapter)
        {
            LARGE_INTEGER version = {};
            const HRESULT hr = adapter.CheckInterfaceSupport(__uuidof(IDXGIDevice), &version);
            if (FAILED(hr))
            {
                LogWarning(std::format("ドライバの版を取れない: 0x{:08X}", static_cast<uint32_t>(hr)));
                return "unknown";
            }
            const uint64_t value = static_cast<uint64_t>(version.QuadPart);
            return std::format("{}.{}.{}.{}", (value >> 48) & 0xFFFF, (value >> 32) & 0xFFFF, (value >> 16) & 0xFFFF,
                               value & 0xFFFF);
        }

        Result<Microsoft::WRL::ComPtr<IDXGIAdapter1>> FindHighPerformanceAdapter(IDXGIFactory6& factory)
        {
            for (UINT index = 0;; ++index)
            {
                Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
                const HRESULT hr = factory.EnumAdapterByGpuPreference(index, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                                      IID_PPV_ARGS(&adapter));
                if (hr == DXGI_ERROR_NOT_FOUND)
                {
                    return std::unexpected(hr);
                }
                if (FAILED(hr))
                {
                    return std::unexpected(hr);
                }
                DXGI_ADAPTER_DESC1 desc = {};
                adapter->GetDesc1(&desc);
                // ソフトウェアのアダプタ（WARP など）は使わない（基準は DXR Tier 1.1 の GPU）。
                if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
                {
                    continue;
                }
                return adapter;
            }
        }
    }

    Device::~Device()
    {
        if (this->direct_queue != nullptr && this->fence != nullptr)
        {
            // GPU が使っているリソースを先に壊さないよう、終わるまで待つ。失敗しても壊す処理は続ける。
            const auto waited = this->WaitForIdle();
            if (!waited)
            {
                LogError(std::format("デバイスを壊す前の GPU の待ちに失敗した: 0x{:08X}",
                                     static_cast<uint32_t>(waited.error())));
            }
        }
        if (this->info_queue != nullptr)
        {
            this->info_queue->UnregisterMessageCallback(static_cast<DWORD>(this->debug_callback_cookie));
        }
    }

    Result<std::unique_ptr<Device>> Device::Create(const DeviceDesc& desc)
    {
        std::unique_ptr<Device> device(new Device());

        UINT factory_flags = 0;
        if (desc.enable_debug_layer || desc.enable_gpu_based_validation)
        {
            Microsoft::WRL::ComPtr<ID3D12Debug> debug;
            const HRESULT hr = D3D12GetDebugInterface(IID_PPV_ARGS(&debug));
            if (FAILED(hr))
            {
                LogError(std::format("Debug Layer を有効にできない（D3D12SDKLayers.dll が無い）: 0x{:08X}",
                                     static_cast<uint32_t>(hr)));
                return std::unexpected(hr);
            }
            debug->EnableDebugLayer();
            if (desc.enable_gpu_based_validation)
            {
                Microsoft::WRL::ComPtr<ID3D12Debug1> validation;
                const HRESULT validation_hr = debug.As(&validation);
                if (FAILED(validation_hr))
                {
                    return std::unexpected(validation_hr);
                }
                validation->SetEnableGPUBasedValidation(TRUE);
            }
            factory_flags |= DXGI_CREATE_FACTORY_DEBUG;
        }

        HRESULT hr = CreateDXGIFactory2(factory_flags, IID_PPV_ARGS(&device->factory));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }

        auto adapter = FindHighPerformanceAdapter(*device->factory.Get());
        if (!adapter)
        {
            LogError("使える GPU のアダプタが見つからない");
            return std::unexpected(adapter.error());
        }
        device->adapter = std::move(*adapter);

        // DXR（Tier 1.1）を使うので、機能レベル 12_1 を求める。
        hr = D3D12CreateDevice(device->adapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device->device));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }

        LogBindlessSupport(*device->device.Get());
        device->supports_enhanced_barriers = QueryEnhancedBarriersSupport(*device->device.Get());
        // Debug Layer のコールバックを付ける前に問い合わせて持つ（後からの問い合わせは警告 989 を数えてしまう）。
        device->raytracing_tier = LogRaytracingTier(*device->device.Get());
        device->shader_execution_reordering = LogShaderExecutionReordering(*device->device.Get());

        DXGI_ADAPTER_DESC1 adapter_desc = {};
        device->adapter->GetDesc1(&adapter_desc);
        device->adapter_name = ToUtf8(adapter_desc.Description);
        device->driver_version = QueryDriverVersion(*device->adapter.Get());
        LogInfo(std::format("GPU: {}、ドライバ: {}", device->adapter_name, device->driver_version));

        if (desc.enable_debug_layer || desc.enable_gpu_based_validation)
        {
            hr = device->device.As(&device->info_queue);
            if (FAILED(hr))
            {
                // 数えられないと Debug Layer のエラー 0を確かめられないので、続けない。
                LogError("ID3D12InfoQueue1 が取れない（Debug Layer のメッセージを数えられない）");
                return std::unexpected(hr);
            }
            DWORD cookie = 0;
            hr = device->info_queue->RegisterMessageCallback(&OnDebugMessage, D3D12_MESSAGE_CALLBACK_FLAG_NONE,
                                                             &device->debug_counters, &cookie);
            if (FAILED(hr))
            {
                return std::unexpected(hr);
            }
            device->debug_callback_cookie = cookie;
        }

        const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
        hr = device->device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&device->direct_queue));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        const D3D12_COMMAND_QUEUE_DESC compute_queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE};
        hr = device->device->CreateCommandQueue(&compute_queue_desc, IID_PPV_ARGS(&device->compute_queue));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        auto fence = Fence::Create(*device->device.Get());
        if (!fence)
        {
            return std::unexpected(fence.error());
        }
        device->fence = std::move(*fence);
        auto memory_allocator = MemoryAllocator::Create(*device->device.Get(), *device->adapter.Get());
        if (!memory_allocator)
        {
            return std::unexpected(memory_allocator.error());
        }
        device->memory_allocator = std::move(*memory_allocator);
        return device;
    }

    ID3D12Device* Device::GetD3D12Device() const noexcept
    {
        return this->device.Get();
    }

    ID3D12CommandQueue* Device::GetDirectQueue() const noexcept
    {
        return this->direct_queue.Get();
    }

    ID3D12CommandQueue* Device::GetComputeQueue() const noexcept
    {
        return this->compute_queue.Get();
    }

    ID3D12CommandQueue* Device::GetQueue(QueueKind kind) const noexcept
    {
        return kind == QueueKind::Compute ? this->compute_queue.Get() : this->direct_queue.Get();
    }

    Result<uint64_t> Device::GetTimestampFrequency(QueueKind kind) const
    {
        uint64_t frequency = 0;
        if (const HRESULT hr = this->GetQueue(kind)->GetTimestampFrequency(&frequency); FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return frequency;
    }

    Result<QueueClockSample> Device::GetClockCalibration(QueueKind kind) const
    {
        QueueClockSample sample;
        const auto frequency = this->GetTimestampFrequency(kind);
        if (!frequency)
        {
            return std::unexpected(frequency.error());
        }
        sample.gpu_frequency = *frequency;
        LARGE_INTEGER cpu_frequency = {};
        QueryPerformanceFrequency(&cpu_frequency);
        sample.cpu_frequency = static_cast<uint64_t>(cpu_frequency.QuadPart);
        if (const HRESULT hr = this->GetQueue(kind)->GetClockCalibration(&sample.gpu_ticks, &sample.cpu_ticks);
            FAILED(hr))
        {
            return std::unexpected(hr);
        }
        if (sample.gpu_frequency == 0 || sample.cpu_frequency == 0)
        {
            return std::unexpected(E_FAIL);
        }
        return sample;
    }

    IDXGIFactory6* Device::GetFactory() const noexcept
    {
        return this->factory.Get();
    }

    Fence& Device::GetFence() noexcept
    {
        return *this->fence;
    }

    MemoryAllocator& Device::GetMemoryAllocator() noexcept
    {
        return *this->memory_allocator;
    }

    bool Device::SupportsEnhancedBarriers() const noexcept
    {
        return this->supports_enhanced_barriers;
    }

    std::string_view Device::GetAdapterName() const noexcept
    {
        return this->adapter_name;
    }

    std::string_view Device::GetDriverVersion() const noexcept
    {
        return this->driver_version;
    }

    uint32_t Device::GetDebugErrorCount() const noexcept
    {
        return this->debug_counters.errors.load(std::memory_order_relaxed);
    }

    uint32_t Device::GetDebugWarningCount() const noexcept
    {
        return this->debug_counters.warnings.load(std::memory_order_relaxed);
    }

    RaytracingTier Device::GetRaytracingTier() const noexcept
    {
        return this->raytracing_tier;
    }

    ShaderExecutionReorderingSupport Device::GetShaderExecutionReorderingSupport() const noexcept
    {
        return this->shader_execution_reordering;
    }

    uint32_t Device::GetDebugMessageCount() const noexcept
    {
        return this->GetDebugErrorCount() + this->GetDebugWarningCount();
    }

    Result<void> Device::ExecuteAndWait(CommandList& commands)
    {
        ID3D12CommandList* lists[] = {commands.GetD3D12CommandList()};
        this->direct_queue->ExecuteCommandLists(1, lists);
        return this->WaitForIdle();
    }

    Result<void> Device::WaitForIdle()
    {
        const auto signaled = this->fence->Signal(*this->direct_queue.Get());
        if (!signaled)
        {
            return std::unexpected(signaled.error());
        }
        if (const auto waited = this->fence->Wait(*signaled); !waited)
        {
            return std::unexpected(waited.error());
        }
        // デバイスが失われていたら、待ちが終わっても結果は使えない。
        const HRESULT hr = this->device->GetDeviceRemovedReason();
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return {};
    }
}
