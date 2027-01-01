#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"
#include "RenderHardwareInterface/Format.h"
#include "RenderPipeline/EditorOverlay/EditorOverlayColors.h"

namespace SDEngine::RenderHardwareInterface
{
    class DescriptorHeap;
    class Device;
    class FrameResources;
    class GraphicsPipelineState;
    class RootSignature;
    class Texture;
}

namespace SDEngine::RenderPipeline
{
    // RenderScene.h がこのヘッダを読むので、ここでは前方宣言だけにする。
    struct RenderScene;

    enum class ColliderGizmoShape : uint32_t
    {
        Box,
        Sphere,
        Capsule,
        // 線分の並びをそのまま描く。
        Mesh,
    };

    // 拡大を掛けたあとの形。長さはメートル。
    struct ColliderGizmoInput
    {
        ColliderGizmoShape shape = ColliderGizmoShape::Box;
        // 形の中心と向き（ワールド）。カプセルの長い向きは、回す前の Y。rotation は、長さ 1 のものを入れる。
        Float3 position;
        Quaternion rotation;
        // 箱だけが使う。
        Float3 half_extents;
        // 球とカプセルが使う。
        float radius = 0.0f;
        // カプセルの円筒の部分の長さの半分。半球を含まない。0 以下のカプセルは、球として描く。
        float half_height = 0.0f;
        // Mesh だけが使う。線分の両端を 2 点ずつ、形のローカルの位置で持つ。空なら描かない。
        // 物理の形と持ち主を共有する。点を写さないので、集めるたびのヒープの確保が無い。
        std::shared_ptr<const std::vector<Float3>> line_points;
    };

    // 線分の両端を 2 点ずつ、ワールドの位置で足す。描くクラスは、この関数の点だけを描く。
    // 箱は 12 本。球は 3 つの円で 192 本。カプセルは 260 本。円の点は、軸の上の 4 点を必ず通る。
    void AppendColliderLines(const ColliderGizmoInput& input, std::vector<Float3>& points);

    // 選んだエンティティの Collider の線（Editor Overlay の一部）。シーンの物の裏に隠れる部分は、薄く描く。
    // 深度には書かない。点はアップロードのリングに写し、頂点はシェーダが SV_VertexID から作る。
    // 点の配列は使い回すので、定常の状態ではヒープを確保しない。
    // 呼ぶのは、コマンドを記録するスレッド 1 本だけ。device、heap、frames より先に壊す。
    class ColliderGizmoRenderer
    {
      public:
        // 線の太さ（画素）。
        static constexpr float LINE_WIDTH = 1.5f;
        // 1 つのビューで描く線分の数。Collider の線、音の範囲の線、粒の出る形の線で、別々に数える。
        // 超えた形から先は描かず、線の種類ごとに警告を 1 回出す。
        static constexpr uint32_t MAX_SEGMENT_COUNT = 65536;
        // 点の成分（ワールド）の絶対値の上限（メートル）。
        // 線のシェーダは、画面の上の 2 点の差の 2 乗の和を float で求める。垂直の視野角 1 度、描く先 16384 画素でも、
        // この上限までの点なら、その値が float に入る。
        static constexpr double MAX_POINT_EXTENT = 1'000'000'000.0;

        [[nodiscard]] static Result<std::unique_ptr<ColliderGizmoRenderer>> Create(
            RenderHardwareInterface::Device& device, RenderHardwareInterface::DescriptorHeap& heap,
            RenderHardwareInterface::FrameResources& frames, RenderHardwareInterface::Format color_format);

        ~ColliderGizmoRenderer();
        ColliderGizmoRenderer(const ColliderGizmoRenderer&) = delete;
        ColliderGizmoRenderer& operator=(const ColliderGizmoRenderer&) = delete;

        // 今のフレームのコマンドリストに記録する。カメラが無いときと、Collider が無いときは何もしない。
        // depth は、シーンを描いた深度（target と同じ大きさ）。
        void Render(const RenderScene& scene, RenderHardwareInterface::Texture& target,
                    RenderHardwareInterface::Texture& depth);

        // 選んだ Audio Source の距離の球を、Collider の線と同じ描き方で、音の線の色で記録する。
        // カメラが無いときと、球が無いときは何もしない。
        void RenderAudioRanges(const RenderScene& scene, RenderHardwareInterface::Texture& target,
                               RenderHardwareInterface::Texture& depth);

        // 選んだ Particle System の粒の出る形を、Collider の線と同じ描き方で、粒の形の線の色で記録する。
        // カメラが無いときと、形が無いときは何もしない。
        void RenderParticleShapes(const RenderScene& scene, RenderHardwareInterface::Texture& target,
                                  RenderHardwareInterface::Texture& depth);

      private:
        ColliderGizmoRenderer(RenderHardwareInterface::DescriptorHeap& heap,
                              RenderHardwareInterface::FrameResources& frames,
                              RenderHardwareInterface::Format color_format);

        // scene からは、カメラだけを読む。lines_name は警告の文に入れる名前。
        // has_warned は、その種類の警告を出したかの印（超えたら真にする）。
        void DrawLines(const RenderScene& scene, std::span<const ColliderGizmoInput> inputs, const OverlayColor8& color,
                       float alpha, std::string_view lines_name, bool& has_warned,
                       RenderHardwareInterface::Texture& target, RenderHardwareInterface::Texture& depth);

        RenderHardwareInterface::DescriptorHeap& heap;
        RenderHardwareInterface::FrameResources& frames;
        RenderHardwareInterface::Format color_format;
        std::unique_ptr<RenderHardwareInterface::RootSignature> root;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> visible_pipeline;
        std::unique_ptr<RenderHardwareInterface::GraphicsPipelineState> hidden_pipeline;
        uint32_t ring_srv_index = 0;
        std::vector<Float3> points;
        bool has_warned_limit = false;
        // ほかの種類の警告が先に出ても、その種類の警告が出るように、別に持つ。
        bool has_warned_audio_limit = false;
        bool has_warned_particle_limit = false;
    };
}
