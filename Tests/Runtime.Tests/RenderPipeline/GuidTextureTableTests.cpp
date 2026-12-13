#include <cstdint>
#include <memory>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetGuid.h"
#include "Asset/TextureImage.h"
#include "RenderHardwareInterface/DescriptorHeap.h"
#include "RenderHardwareInterface/Device.h"
#include "RenderHardwareInterface/FrameResources.h"
#include "RenderPipeline/GuidTextureTable.h"
#include "RenderPipeline/TextureUploader.h"

namespace
{
    namespace Rhi = SDEngine::RenderHardwareInterface;

    SDEngine::Asset::TextureImage SolidImage(uint8_t value)
    {
        SDEngine::Asset::TextureImage image;
        image.format = SDEngine::Asset::TextureFormat::Rgba8Unorm;
        image.width = 4;
        image.height = 4;
        image.mips.push_back({4, 4, std::vector<uint8_t>(4 * 4 * 4, value)});
        return image;
    }

    // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
    struct TableFixture
    {
        TableFixture()
        {
            auto created_device =
                Rhi::Device::Create({.enable_debug_layer = true, .enable_gpu_based_validation = true});
            REQUIRE(created_device.has_value());
            this->device = std::move(*created_device);
            auto created_heap = Rhi::DescriptorHeap::Create(*this->device);
            REQUIRE(created_heap.has_value());
            this->heap = std::move(*created_heap);
            auto created_frames = Rhi::FrameResources::Create(*this->device);
            REQUIRE(created_frames.has_value());
            this->frames = std::move(*created_frames);
            this->uploader =
                std::make_unique<SDEngine::RenderPipeline::TextureUploader>(*this->device, *this->heap, *this->frames);
            this->table = std::make_unique<SDEngine::RenderPipeline::GuidTextureTable>(*this->uploader);
        }

        ~TableFixture()
        {
            (void)this->frames->WaitIdle();
            this->table.reset();
            this->uploader->Collect();
            // どのテストも同じ後始末を通るので、Debug Layer のエラーと警告をここで見る。
            CHECK(this->device->GetDebugMessageCount() == 0);
        }

        // 1 フレーム分のコマンドを記録して出す。
        void RunFrame(const auto& record)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->uploader->Collect();
            record();
            REQUIRE(this->frames->EndFrame().has_value());
        }

        std::unique_ptr<Rhi::Device> device;
        std::unique_ptr<Rhi::DescriptorHeap> heap;
        std::unique_ptr<Rhi::FrameResources> frames;
        std::unique_ptr<SDEngine::RenderPipeline::TextureUploader> uploader;
        std::unique_ptr<SDEngine::RenderPipeline::GuidTextureTable> table;
    };
}

TEST_CASE("GuidTextureTable replaces the texture of a GUID and hands the old one to the uploader")
{
    TableFixture fixture;
    const auto guid = *SDEngine::Asset::AssetGuid::Parse("0123456789abcdef0123456789abcdef");
    CHECK(fixture.table->Find(guid) == nullptr);

    fixture.RunFrame([&] { CHECK(fixture.table->Replace(guid, SolidImage(10)).has_value()); });
    REQUIRE(fixture.table->Find(guid) != nullptr);
    const auto first_index = fixture.table->Find(guid)->GetSrvIndex();
    CHECK(fixture.table->GetCount() == 1);

    fixture.RunFrame([&] { CHECK(fixture.table->Replace(guid, SolidImage(20)).has_value()); });

    REQUIRE(fixture.table->Find(guid) != nullptr);
    CHECK(fixture.table->GetCount() == 1);
    CHECK(fixture.table->Find(guid)->GetSrvIndex() != first_index);
    CHECK(fixture.uploader->GetPendingReleaseCount() == 1);
}

TEST_CASE("GuidTextureTable keeps the old texture when the new image cannot be uploaded")
{
    TableFixture fixture;
    const auto guid = *SDEngine::Asset::AssetGuid::Parse("0123456789abcdef0123456789abcdef");
    fixture.RunFrame([&] { CHECK(fixture.table->Replace(guid, SolidImage(10)).has_value()); });
    const auto index = fixture.table->Find(guid)->GetSrvIndex();

    SDEngine::Asset::TextureImage broken = SolidImage(1);
    broken.mips.clear();
    fixture.RunFrame([&] { CHECK_FALSE(fixture.table->Replace(guid, broken).has_value()); });

    REQUIRE(fixture.table->Find(guid) != nullptr);
    CHECK(fixture.table->Find(guid)->GetSrvIndex() == index);
}
