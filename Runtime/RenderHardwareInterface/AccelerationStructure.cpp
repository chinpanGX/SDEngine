#include "pch.h"

#include "RenderHardwareInterface/AccelerationStructure.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "Core/Assert.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        constexpr uint64_t AS_ALIGNMENT = 256;

        uint64_t AlignUp(uint64_t value, uint64_t alignment)
        {
            return (value + alignment - 1) / alignment * alignment;
        }

        // 1 つのスロットのインスタンス表の大きさ（スロットごとに 256 バイトの境目から並べる）。
        uint64_t InstanceSlotBytes(uint32_t max_instances)
        {
            return AlignUp(uint64_t{max_instances} * sizeof(D3D12_RAYTRACING_INSTANCE_DESC), AS_ALIGNMENT);
        }

        // 構築に要る大きさから、結果とスクラッチのバッファを作る。
        Result<void> CreateAsBuffers(Device& device, const D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO& info,
                                     std::unique_ptr<Buffer>& result, std::unique_ptr<Buffer>& scratch)
        {
            auto result_buffer =
                Buffer::Create(device, {.size_bytes = AlignUp(info.ResultDataMaxSizeInBytes, AS_ALIGNMENT),
                                        .heap = BufferHeap::Default,
                                        .allow_unordered_access = true,
                                        .acceleration_structure = true});
            if (!result_buffer)
            {
                return std::unexpected(result_buffer.error());
            }
            // ALLOW_UPDATE の BLAS は、refit のスクラッチ（UpdateScratchDataSizeInBytes）も同じバッファでまかなう。
            const uint64_t scratch_bytes =
                std::max<uint64_t>({info.ScratchDataSizeInBytes, info.UpdateScratchDataSizeInBytes, 4});
            auto scratch_buffer = Buffer::Create(device, {.size_bytes = AlignUp(scratch_bytes, AS_ALIGNMENT),
                                                          .heap = BufferHeap::Default,
                                                          .allow_unordered_access = true});
            if (!scratch_buffer)
            {
                return std::unexpected(scratch_buffer.error());
            }
            result = std::move(*result_buffer);
            scratch = std::move(*scratch_buffer);
            return {};
        }

        Microsoft::WRL::ComPtr<ID3D12Device5> GetDevice5(Device& device)
        {
            Microsoft::WRL::ComPtr<ID3D12Device5> device5;
            Check(SUCCEEDED(device.GetD3D12Device()->QueryInterface(IID_PPV_ARGS(&device5))),
                  "ID3D12Device5 が無い（DXR が使えない）");
            return device5;
        }

        D3D12_RAYTRACING_GEOMETRY_DESC MakeGeometry(const BlasDesc& desc)
        {
            D3D12_RAYTRACING_GEOMETRY_DESC geometry = {};
            geometry.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
            geometry.Flags = desc.opaque ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
            auto& triangles = geometry.Triangles;
            triangles.VertexBuffer.StartAddress = desc.vertices->GetGpuAddress() + desc.vertex_offset;
            triangles.VertexBuffer.StrideInBytes = desc.vertex_stride;
            triangles.VertexCount = desc.vertex_count;
            triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
            triangles.IndexBuffer = desc.indices->GetGpuAddress() + desc.index_offset;
            triangles.IndexCount = desc.index_count;
            triangles.IndexFormat = DXGI_FORMAT_R32_UINT;
            return geometry;
        }

        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS MakeInputs(
            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE type, uint32_t count)
        {
            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
            inputs.Type = type;
            inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
            inputs.NumDescs = count;
            inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
            return inputs;
        }

        using GeometryArray = std::array<D3D12_RAYTRACING_GEOMETRY_DESC, BottomLevelAS::MAX_GEOMETRY_COUNT>;

        // BLAS の構築の入力。ジオメトリの配列は storage（スタック）に置く。構築と refit で、フラグ
        // （PERFORM_UPDATE を除く）とジオメトリの並びを同じにする。
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS MakeBlasInputs(std::span<const BlasDesc> geometries,
                                                                            bool allow_update, GeometryArray& storage)
        {
            for (size_t index = 0; index < geometries.size(); ++index)
            {
                storage[index] = MakeGeometry(geometries[index]);
            }
            auto inputs = MakeInputs(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
                                     static_cast<uint32_t>(geometries.size()));
            if (allow_update)
            {
                inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE |
                               D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
            }
            inputs.pGeometryDescs = storage.data();
            return inputs;
        }
    }

    BottomLevelAS::~BottomLevelAS() = default;

    Result<std::unique_ptr<BottomLevelAS>> BottomLevelAS::Create(Device& device, const BlasDesc& desc)
    {
        return Create(device, std::span<const BlasDesc>(&desc, 1), false);
    }

    Result<std::unique_ptr<BottomLevelAS>> BottomLevelAS::Create(Device& device, std::span<const BlasDesc> geometries,
                                                                 bool allow_update)
    {
        Check(!geometries.empty() && geometries.size() <= MAX_GEOMETRY_COUNT, "BLAS のジオメトリの数が正しくない");
        for (const BlasDesc& desc : geometries)
        {
            Check(desc.vertices != nullptr && desc.indices != nullptr, "BLAS の頂点かインデックスのバッファが無い");
            Check(desc.vertex_count > 0 && desc.index_count >= 3 && desc.index_count % 3 == 0,
                  "BLAS の頂点かインデックスの数が正しくない");
            Check(desc.vertex_stride >= 12, "BLAS の頂点の大きさが float3 より小さい");
        }

        GeometryArray storage = {};
        const auto inputs = MakeBlasInputs(geometries, allow_update, storage);
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
        GetDevice5(device)->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);

        std::unique_ptr<BottomLevelAS> blas(new BottomLevelAS());
        blas->geometries.assign(geometries.begin(), geometries.end());
        blas->allow_update = allow_update;
        if (auto created = CreateAsBuffers(device, info, blas->result, blas->scratch); !created)
        {
            return std::unexpected(created.error());
        }
        return blas;
    }

    uint64_t BottomLevelAS::GetGpuAddress() const noexcept
    {
        return this->result->GetGpuAddress();
    }

    Buffer& BottomLevelAS::GetResultBuffer() noexcept
    {
        return *this->result;
    }

    Buffer& BottomLevelAS::GetScratchBuffer() noexcept
    {
        return *this->scratch;
    }

    void BottomLevelAS::RecordBuild(ID3D12GraphicsCommandList4& list) const
    {
        GeometryArray storage = {};
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {};
        build.DestAccelerationStructureData = this->result->GetGpuAddress();
        build.ScratchAccelerationStructureData = this->scratch->GetGpuAddress();
        build.Inputs = MakeBlasInputs(this->geometries, this->allow_update, storage);
        list.BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    }

    void BottomLevelAS::SetVertexBuffer(uint32_t geometry, Buffer& vertices)
    {
        Check(geometry < this->geometries.size(), "BLAS のジオメトリの番号が範囲外");
        this->geometries[geometry].vertices = &vertices;
    }

    void BottomLevelAS::RecordUpdate(ID3D12GraphicsCommandList4& list) const
    {
        Check(this->allow_update, "allow_update で作っていない BLAS は refit できない");
        GeometryArray storage = {};
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {};
        // 結果のバッファを、その場で更新する（入力と出力が同じ）。
        build.SourceAccelerationStructureData = this->result->GetGpuAddress();
        build.DestAccelerationStructureData = this->result->GetGpuAddress();
        build.ScratchAccelerationStructureData = this->scratch->GetGpuAddress();
        build.Inputs = MakeBlasInputs(this->geometries, true, storage);
        build.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
        list.BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    }

    TopLevelAS::~TopLevelAS() = default;

    Result<std::unique_ptr<TopLevelAS>> TopLevelAS::Create(Device& device, uint32_t max_instances, uint32_t slot_count)
    {
        Check(max_instances > 0 && slot_count > 0, "TLAS のインスタンス数かスロット数が 0");

        const auto inputs = MakeInputs(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, max_instances);
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info = {};
        GetDevice5(device)->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &info);

        std::unique_ptr<TopLevelAS> tlas(new TopLevelAS());
        tlas->max_instances = max_instances;
        tlas->slot_count = slot_count;
        tlas->instance_counts.assign(slot_count, 0);
        if (auto created = CreateAsBuffers(device, info, tlas->result, tlas->scratch); !created)
        {
            return std::unexpected(created.error());
        }
        auto instances = Buffer::Create(
            device, {.size_bytes = InstanceSlotBytes(max_instances) * slot_count, .heap = BufferHeap::Upload});
        if (!instances)
        {
            return std::unexpected(instances.error());
        }
        tlas->instance_buffer = std::move(*instances);
        return tlas;
    }

    void TopLevelAS::SetInstances(uint32_t slot, std::span<const TlasInstance> instances)
    {
        Check(slot < this->slot_count, "TLAS のスロットが範囲外");
        Check(instances.size() <= this->max_instances, "TLAS のインスタンスが上限を超えた");
        std::byte* base = this->instance_buffer->Map().data() + InstanceSlotBytes(this->max_instances) * slot;
        for (size_t index = 0; index < instances.size(); ++index)
        {
            const TlasInstance& source = instances[index];
            Check(source.blas != nullptr, "TLAS のインスタンスに BLAS が無い");
            D3D12_RAYTRACING_INSTANCE_DESC desc = {};
            std::memcpy(desc.Transform, source.transform, sizeof(desc.Transform));
            desc.InstanceID = source.instance_id;
            desc.InstanceMask = source.mask;
            desc.AccelerationStructure = source.blas->GetGpuAddress();
            std::memcpy(base + index * sizeof(desc), &desc, sizeof(desc));
        }
        this->instance_counts[slot] = static_cast<uint32_t>(instances.size());
    }

    uint32_t TopLevelAS::GetInstanceCount(uint32_t slot) const noexcept
    {
        return this->instance_counts[slot];
    }

    uint32_t TopLevelAS::GetMaxInstances() const noexcept
    {
        return this->max_instances;
    }

    Result<void> TopLevelAS::CreateSrv(DescriptorHeap& heap)
    {
        Check(!this->has_srv, "TLAS の SRV を 2 回作った");
        const auto index = heap.AllocateResourceIndex();
        if (!index)
        {
            return std::unexpected(index.error());
        }
        D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
        srv.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.RaytracingAccelerationStructure.Location = this->result->GetGpuAddress();
        Microsoft::WRL::ComPtr<ID3D12Device> d3d12_device;
        Check(SUCCEEDED(this->result->GetResource()->GetDevice(IID_PPV_ARGS(&d3d12_device))), "GetDevice に失敗した");
        // 加速構造の SRV は、リソースを渡さず GPU アドレスで指す。
        d3d12_device->CreateShaderResourceView(nullptr, &srv, heap.GetResourceCpuHandle(*index));
        this->srv_index = *index;
        this->has_srv = true;
        return {};
    }

    DescriptorIndex TopLevelAS::GetSrvIndex() const noexcept
    {
        return this->srv_index;
    }

    Buffer& TopLevelAS::GetResultBuffer() noexcept
    {
        return *this->result;
    }

    Buffer& TopLevelAS::GetScratchBuffer() noexcept
    {
        return *this->scratch;
    }

    void TopLevelAS::RecordBuild(ID3D12GraphicsCommandList4& list, uint32_t slot) const
    {
        Check(slot < this->slot_count, "TLAS のスロットが範囲外");
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC build = {};
        build.DestAccelerationStructureData = this->result->GetGpuAddress();
        build.ScratchAccelerationStructureData = this->scratch->GetGpuAddress();
        build.Inputs = MakeInputs(D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, this->instance_counts[slot]);
        build.Inputs.InstanceDescs =
            this->instance_buffer->GetGpuAddress() + InstanceSlotBytes(this->max_instances) * slot;
        list.BuildRaytracingAccelerationStructure(&build, 0, nullptr);
    }
}
