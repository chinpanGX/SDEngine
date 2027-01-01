#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"
#include "Physics/PhysicsWorld.h"

namespace SDEngine::Physics
{
    // メッシュから作る、三角形の形か凸の形。作ったあとは変えない。複数の体が 1 つを共有する。
    // Jolt の型は .cpp に隠す。
    class MeshShape
    {
      public:
        // 中身は MeshShapeImpl.h。物理の層の .cpp だけが読む。
        class Impl;

        explicit MeshShape(std::unique_ptr<const Impl> impl);
        // Impl の定義が見える .cpp に置く。
        ~MeshShape();
        MeshShape(const MeshShape&) = delete;
        MeshShape& operator=(const MeshShape&) = delete;

        // indices は、三角形ごとに 3 つ。左手系で、表から見て時計回り。scale は符号を含む。
        // 物理の世界より先に、どのスレッドからも呼んでよい。形を作れないときは InvalidShape を返す。
        [[nodiscard]] static Result<std::shared_ptr<const MeshShape>, PhysicsError> Create(
            std::span<const Float3> vertices, std::span<const uint32_t> indices, const Vector3& scale, bool is_convex);
        // このスレッドで Create が呼ばれた回数。どのスレッドで形を作ったかを、テストで確かめるため。
        [[nodiscard]] static uint32_t GetCreateCountOnThisThread() noexcept;
        [[nodiscard]] bool IsConvex() const noexcept;
        // 拡大を掛けたあとの、形のローカルの外接の箱。
        [[nodiscard]] const Bounds& GetBounds() const noexcept;
        // 線分の両端を 2 点ずつ。拡大を掛けたあとの、形のローカルの位置。
        [[nodiscard]] const std::vector<Float3>& GetLinePoints() const noexcept;
        [[nodiscard]] const Impl& GetImpl() const noexcept;

      private:
        std::unique_ptr<const Impl> impl;
    };
}
