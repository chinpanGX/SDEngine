#include "pch.h"

#include "RenderHardwareInterface/RaytracingPipeline.h"

#include <cstring>
#include <span>
#include <string>

#include "RenderHardwareInterface/Buffer.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/RootSignature.h"
#include "RenderHardwareInterface/ShaderCompiler.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        constexpr wchar_t HIT_GROUP_NAME[] = L"SDEngineEmptyHitGroup";
        constexpr uint32_t RECORD_COUNT = 3;
        static_assert(RaytracingPipeline::RECORD_STRIDE == D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT);
        static_assert(D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES <= RaytracingPipeline::RECORD_STRIDE);
    }

    Result<std::unique_ptr<RaytracingPipeline>> RaytracingPipeline::Create(Device& device, const RootSignature& root,
                                                                           const ShaderBinary& library,
                                                                           std::wstring_view ray_generation,
                                                                           std::wstring_view miss,
                                                                           uint32_t payload_bytes)
    {
        Microsoft::WRL::ComPtr<ID3D12Device5> device5;
        HRESULT hr = device.GetD3D12Device()->QueryInterface(IID_PPV_ARGS(&device5));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        const std::wstring ray_generation_name(ray_generation);
        const std::wstring miss_name(miss);

        D3D12_EXPORT_DESC exports[] = {{ray_generation_name.c_str(), nullptr, D3D12_EXPORT_FLAG_NONE},
                                       {miss_name.c_str(), nullptr, D3D12_EXPORT_FLAG_NONE}};
        D3D12_DXIL_LIBRARY_DESC library_desc = {};
        library_desc.DXILLibrary = {library.bytes.data(), library.bytes.size()};
        library_desc.NumExports = static_cast<UINT>(std::size(exports));
        library_desc.pExports = exports;

        D3D12_HIT_GROUP_DESC hit_group = {};
        hit_group.HitGroupExport = HIT_GROUP_NAME;
        hit_group.Type = D3D12_HIT_GROUP_TYPE_TRIANGLES;

        D3D12_RAYTRACING_SHADER_CONFIG shader_config = {};
        shader_config.MaxPayloadSizeInBytes = payload_bytes;
        shader_config.MaxAttributeSizeInBytes = D3D12_RAYTRACING_MAX_ATTRIBUTE_SIZE_IN_BYTES;

        D3D12_GLOBAL_ROOT_SIGNATURE global_root = {root.Get()};
        D3D12_RAYTRACING_PIPELINE_CONFIG pipeline_config = {};
        pipeline_config.MaxTraceRecursionDepth = 1;

        const D3D12_STATE_SUBOBJECT subobjects[] = {
            {D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &library_desc},
            {D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &hit_group},
            {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &shader_config},
            {D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, &global_root},
            {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG, &pipeline_config},
        };
        D3D12_STATE_OBJECT_DESC desc = {};
        desc.Type = D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE;
        desc.NumSubobjects = static_cast<UINT>(std::size(subobjects));
        desc.pSubobjects = subobjects;

        std::unique_ptr<RaytracingPipeline> self(new RaytracingPipeline());
        hr = device5->CreateStateObject(&desc, IID_PPV_ARGS(&self->handle));
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        Microsoft::WRL::ComPtr<ID3D12StateObjectProperties> properties;
        hr = self->handle.As(&properties);
        if (FAILED(hr))
        {
            return std::unexpected(hr);
        }
        const void* identifiers[RECORD_COUNT] = {properties->GetShaderIdentifier(ray_generation_name.c_str()),
                                                 properties->GetShaderIdentifier(miss_name.c_str()),
                                                 properties->GetShaderIdentifier(HIT_GROUP_NAME)};
        auto table =
            Buffer::Create(device, {.size_bytes = uint64_t{RECORD_STRIDE} * RECORD_COUNT, .heap = BufferHeap::Upload});
        if (!table)
        {
            return std::unexpected(table.error());
        }
        const std::span<std::byte> records = (*table)->Map();
        std::memset(records.data(), 0, records.size());
        for (uint32_t index = 0; index < RECORD_COUNT; ++index)
        {
            if (identifiers[index] == nullptr)
            {
                return std::unexpected(E_FAIL);
            }
            std::memcpy(records.data() + index * RECORD_STRIDE, identifiers[index],
                        D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);
        }
        self->shader_table = std::move(*table);
        return self;
    }

    RaytracingPipeline::~RaytracingPipeline() = default;

    uint64_t RaytracingPipeline::GetShaderTableAddress() const noexcept
    {
        return this->shader_table->GetGpuAddress();
    }
}
