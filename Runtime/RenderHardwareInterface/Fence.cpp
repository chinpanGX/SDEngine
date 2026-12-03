#include "pch.h"

#include "RenderHardwareInterface/Fence.h"

namespace SDEngine::RenderHardwareInterface
{
    Fence::~Fence()
    {
        if (this->event != nullptr)
        {
            CloseHandle(this->event);
        }
    }

    Result<std::unique_ptr<Fence>> Fence::Create(ID3D12Device& device)
    {
        std::unique_ptr<Fence> fence(new Fence());
        const HRESULT hr = device.CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence->fence));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        fence->event = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        if (fence->event == nullptr)
        {
            return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
        }
        return fence;
    }

    Result<uint64_t> Fence::Signal(ID3D12CommandQueue& queue)
    {
        const uint64_t value = this->last_signaled_value + 1;
        const HRESULT hr = queue.Signal(this->fence.Get(), value);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        this->last_signaled_value = value;
        return value;
    }

    Result<void> Fence::Wait(uint64_t value)
    {
        if (this->fence->GetCompletedValue() >= value)
        {
            return {};
        }
        const HRESULT hr = this->fence->SetEventOnCompletion(value, this->event);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        if (WaitForSingleObject(this->event, INFINITE) != WAIT_OBJECT_0)
        {
            return std::unexpected(HRESULT_FROM_WIN32(GetLastError()));
        }
        return {};
    }

    Result<void> Fence::GpuWait(ID3D12CommandQueue& queue, uint64_t value)
    {
        if (const HRESULT hr = queue.Wait(this->fence.Get(), value); FAILED(hr))
        {
            return std::unexpected(hr);
        }
        return {};
    }

    uint64_t Fence::GetCompletedValue() const
    {
        return this->fence->GetCompletedValue();
    }
}
