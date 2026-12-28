#pragma once

#include <array>
#include <filesystem>
#include <memory>
#include <string>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"
#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/MaterialCache.h"
#include "RenderPipeline/Particles/ParticleMaterialCache.h"

namespace SDEngine::Tests
{
    // Lit の表と粒の表を、Tests/Data の Particles と Material の .mat で作る。描画はしない。
    // 後ろのものが前のものを使うので、この順に宣言し、逆順に壊す。
    class ParticleMaterialFixture
    {
      public:
        ParticleMaterialFixture()
        {
            auto created_device = RenderHardwareInterface::Device::Create(
                {.enable_debug_layer = true, .enable_gpu_based_validation = true});
            REQUIRE(created_device.has_value());
            this->device = std::move(*created_device);
            auto created_heap = RenderHardwareInterface::DescriptorHeap::Create(*this->device);
            REQUIRE(created_heap.has_value());
            this->heap = std::move(*created_heap);
            auto created_frames = RenderHardwareInterface::FrameResources::Create(*this->device);
            REQUIRE(created_frames.has_value());
            this->frames = std::move(*created_frames);
            this->textures =
                std::make_unique<RenderPipeline::TextureUploader>(*this->device, *this->heap, *this->frames);
            const std::filesystem::path root = FindRepositoryRoot();
            const std::array<std::string, 2> folders = {"Tests/Data/Particles", "Tests/Data/Material"};
            this->registry.Scan(root, folders);
            auto created_materials = RenderPipeline::MaterialCache::Create(*this->textures, this->registry, root);
            REQUIRE(created_materials.has_value());
            this->materials = std::move(*created_materials);
            this->particles =
                std::make_unique<RenderPipeline::ParticleMaterialCache>(*this->materials, this->registry, root);
        }
        ~ParticleMaterialFixture()
        {
            // 記録済みのコマンドを GPU が終えてから、リソースを壊す。
            (void)this->frames->WaitIdle();
            this->particles.reset();
            this->materials.reset();
        }
        ParticleMaterialFixture(const ParticleMaterialFixture&) = delete;
        ParticleMaterialFixture& operator=(const ParticleMaterialFixture&) = delete;

        // 画像を送れるように、フレームの中で f を呼ぶ。
        template <typename Function> void InFrame(Function f)
        {
            REQUIRE(this->frames->BeginFrame().has_value());
            this->textures->Collect();
            f(*this->materials, *this->particles);
            REQUIRE(this->frames->EndFrame().has_value());
            REQUIRE(this->frames->WaitIdle().has_value());
        }

        std::unique_ptr<RenderHardwareInterface::Device> device;
        std::unique_ptr<RenderHardwareInterface::DescriptorHeap> heap;
        std::unique_ptr<RenderHardwareInterface::FrameResources> frames;
        std::unique_ptr<RenderPipeline::TextureUploader> textures;
        Asset::AssetRegistry registry;
        std::unique_ptr<RenderPipeline::MaterialCache> materials;
        std::unique_ptr<RenderPipeline::ParticleMaterialCache> particles;
    };

    // 生きているあいだの、警告のログの数を数える。
    class ParticleWarningCounter
    {
      public:
        ParticleWarningCounter()
            : handle(AddLogSink([this](const LogEntry& entry) {
                  if (entry.level == LogLevel::Warning)
                  {
                      ++this->count;
                  }
              }))
        {
        }
        ~ParticleWarningCounter()
        {
            RemoveLogSink(this->handle);
        }
        ParticleWarningCounter(const ParticleWarningCounter&) = delete;
        ParticleWarningCounter& operator=(const ParticleWarningCounter&) = delete;

        uint32_t count = 0;

      private:
        LogSinkHandle handle;
    };

    // Tests/Data の見本の .mat の GUID（横の .meta）。
    inline constexpr const char* UNLIT_ALPHA_GUID = "7f1b0000000000000000000000000001";
    inline constexpr const char* UNLIT_MULTIPLY_GUID = "7f1b0000000000000000000000000004";
    inline constexpr const char* KNOWN_LIT_GUID = "6a0000000000000000000000000000f1";

    [[nodiscard]] inline AssetRef MaterialFileRef(const char* guid)
    {
        return AssetRef{.guid = *Guid::Parse(guid), .file_id = 2100000};
    }
}
