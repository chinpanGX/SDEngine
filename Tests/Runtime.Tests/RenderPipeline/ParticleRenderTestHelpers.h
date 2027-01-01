#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

#include "RenderPipeline/DeferredTestFixture.h"
#include "RenderPipeline/ParticleMaterialTestFixture.h"
#include "RenderPipeline/Particles/ParticleDraw.h"
#include "RenderPipeline/RenderScene.h"

// 粒を描いて、画素を調べるテストの準備。
namespace SDEngine::Tests
{
    inline constexpr const char* SOLID_GUID = "7b0200000000000000000000000002a5";
    inline constexpr const char* QUADRANTS_GUID = "7b0200000000000000000000000002a6";
    inline constexpr Color RED = {1.0f, 0.0f, 0.0f, 1.0f};
    inline constexpr Color GREEN = {0.0f, 1.0f, 0.0f, 1.0f};
    inline constexpr Color WHITE = {1.0f, 1.0f, 1.0f, 1.0f};
    // カメラ (0, 0, -10)、画角 60 度で、原点の面の高さの半分。
    inline const float HALF_HEIGHT = 10.0f * std::tan(0.5235988f);

    // カメラは (0, 0, -10) から +Z を向く。画角は 60 度。
    inline RenderPipeline::RenderScene MakeScene()
    {
        RenderPipeline::RenderScene scene;
        RenderPipeline::RenderCamera camera;
        camera.camera.position = {0.0f, 0.0f, -10.0f};
        scene.camera = camera;
        return scene;
    }

    inline RenderPipeline::ParticleDrawData MakeParticle(const Vector3& position, float width, float height,
                                                         const Color& color = RED)
    {
        RenderPipeline::ParticleDrawData particle;
        particle.position = position;
        particle.width = width;
        particle.height = height;
        particle.color = color;
        return particle;
    }

    inline void AddBatch(RenderPipeline::RenderScene& scene,
                         std::span<const RenderPipeline::ParticleDrawData> particles, const char* material,
                         float minimum = 0.0f, float maximum = 1.0f,
                         RenderPipeline::ParticleSortMode sort = RenderPipeline::ParticleSortMode::None)
    {
        RenderPipeline::ParticleBatch batch;
        batch.first_particle = static_cast<uint32_t>(scene.particles.size());
        batch.particle_count = static_cast<uint32_t>(particles.size());
        batch.material = MaterialFileRef(material);
        batch.sort_mode = sort;
        batch.min_screen_size = minimum;
        batch.max_screen_size = maximum;
        scene.particles.insert(scene.particles.end(), particles.begin(), particles.end());
        scene.particle_batches.push_back(batch);
    }

    struct Box
    {
        int left = 100000;
        int top = 100000;
        int right = -1;
        int bottom = -1;
        [[nodiscard]] int Width() const
        {
            return this->right - this->left + 1;
        }
        [[nodiscard]] int Height() const
        {
            return this->bottom - this->top + 1;
        }
    };

    // channel の値が 0.5 より大きい画素を囲む箱。
    inline Box Measure(const FloatImage& image, uint32_t channel = 0)
    {
        Box box;
        for (uint32_t y = 0; y < image.height; ++y)
        {
            for (uint32_t x = 0; x < image.width; ++x)
            {
                if (image.At(x, y, channel) > 0.5f)
                {
                    box.left = std::min(box.left, static_cast<int>(x));
                    box.right = std::max(box.right, static_cast<int>(x));
                    box.top = std::min(box.top, static_cast<int>(y));
                    box.bottom = std::max(box.bottom, static_cast<int>(y));
                }
            }
        }
        return box;
    }

    // 0 が赤、1 が緑、2 が青、3 が白、-1 がほか。
    inline int Classify(const FloatImage& image, uint32_t x, uint32_t y)
    {
        const bool r = image.At(x, y, 0) > 0.5f;
        const bool g = image.At(x, y, 1) > 0.5f;
        const bool b = image.At(x, y, 2) > 0.5f;
        return r && g && b ? 3 : r && !g && !b ? 0 : !r && g && !b ? 1 : !r && !g && b ? 2 : -1;
    }
}
