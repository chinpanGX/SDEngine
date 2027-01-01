#pragma once

#include <cstdint>
#include <vector>

#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::Scene
{
    enum class ParticleSimulationSpace : int32_t
    {
        Local,
        World,
    };

    enum class ParticleDeltaTime : int32_t
    {
        Scaled,
        Unscaled,
    };

    enum class ParticleScalingMode : int32_t
    {
        Hierarchy,
        Local,
        Shape,
    };

    enum class ParticleStopAction : int32_t
    {
        None,
        Disable,
        Destroy,
    };

    // 番号は、Unity のファイルの形の番号と同じ。Edge は、Unity の SingleSidedEdge に当たる。
    enum class ParticleShapeType : int32_t
    {
        Sphere = 0,
        Hemisphere = 2,
        Cone = 4,
        Box = 5,
        Circle = 10,
        Edge = 12,
    };

    enum class ParticleCollisionType : int32_t
    {
        Planes,
        World,
    };

    // 決めた時刻に、まとめて粒を出す。
    struct ParticleBurst
    {
        float time = 0.0f;
        MinMaxCurve count{.scalar = 30.0f};
        // 0 は、周のあいだ、くり返し続ける。
        int32_t cycles = 1;
        float interval = 0.01f;
        float probability = 1.0f;
    };

    enum class ParticleSubEmitterType : uint8_t
    {
        Birth = 0,
        Collision = 1,
        Death = 2,
    };

    // 粒の誕生、当たり、消滅のときに、ほかの Particle System の粒を出す。
    struct ParticleSubEmitter
    {
        // 出す Particle System を持つエンティティ。見つからなければ、この行を使わない。
        EntityRef system;
        ParticleSubEmitterType type = ParticleSubEmitterType::Birth;
        // 親の粒の今の値を、出す粒の Start の値に掛ける。回転だけは足す。
        bool inherit_color = false;
        bool inherit_size = false;
        bool inherit_rotation = false;
        // 残りの寿命の秒数を掛ける。
        bool inherit_lifetime = false;
        // 親の粒 1 つにつき、1 度だけ決まる。
        float emit_probability = 1.0f;
    };

    // 粒を出す部品（データだけ）。角度は度で持つ。
    // 範囲の外の値は、使うときに ParticleLimits で止める。部品の値は変えない。
    struct ParticleSystem
    {
        bool enabled = true;
        float duration = 5.0f;
        bool looping = true;
        bool prewarm = false;
        MinMaxCurve start_delay;
        MinMaxCurve start_lifetime{.scalar = 5.0f};
        MinMaxCurve start_speed{.scalar = 5.0f};
        MinMaxCurve start_size{.scalar = 1.0f};
        MinMaxCurve start_rotation;
        MinMaxGradient start_color;
        MinMaxCurve gravity_modifier;
        ParticleSimulationSpace simulation_space = ParticleSimulationSpace::Local;
        float simulation_speed = 1.0f;
        ParticleDeltaTime delta_time = ParticleDeltaTime::Scaled;
        ParticleScalingMode scaling_mode = ParticleScalingMode::Local;
        bool play_on_awake = true;
        int32_t max_particles = 1000;
        ParticleStopAction stop_action = ParticleStopAction::None;
        bool auto_random_seed = true;
        // auto_random_seed がオフのときだけ使う。
        int32_t random_seed = 0;

        bool emission_enabled = true;
        MinMaxCurve rate_over_time{.scalar = 10.0f};
        MinMaxCurve rate_over_distance;
        std::vector<ParticleBurst> bursts;

        bool shape_enabled = true;
        ParticleShapeType shape_type = ParticleShapeType::Cone;
        float shape_angle = 25.0f;
        float shape_radius = 1.0f;
        float shape_radius_thickness = 1.0f;
        float shape_arc = 360.0f;
        Vector3 shape_position;
        Vector3 shape_rotation;
        Vector3 shape_scale{1.0f, 1.0f, 1.0f};

        bool color_over_lifetime_enabled = false;
        // 0〜1 で白、不透明度 1。
        MinMaxGradient color_over_lifetime{.min_max_state = MinMaxGradientMode::Gradient,
                                           .max_gradient = {.color_keys = {{.time = 0.0f}, {.time = 1.0f}},
                                                            .alpha_keys = {{.time = 0.0f}, {.time = 1.0f}}}};
        bool size_over_lifetime_enabled = false;
        // 倍率 1 の、0 から 1 への直線。
        MinMaxCurve size_over_lifetime{
            .min_max_state = MinMaxCurveMode::Curve,
            .scalar = 1.0f,
            .max_curve = {.keys = {{.time = 0.0f, .value = 0.0f, .in_slope = 0.0f, .out_slope = 1.0f},
                                   {.time = 1.0f, .value = 1.0f, .in_slope = 1.0f, .out_slope = 0.0f}}}};
        bool rotation_over_lifetime_enabled = false;
        MinMaxCurve rotation_over_lifetime{.scalar = 45.0f};

        bool texture_sheet_animation_enabled = false;
        // 絵を分ける数。使うときに 1〜511 に収める。
        int32_t texture_sheet_tiles_x = 1;
        int32_t texture_sheet_tiles_y = 1;
        // 全部のコマに対する割合。使うときに 0〜0.9999 に収める。1 のままだと、最初のコマへ戻るため。
        MinMaxCurve texture_sheet_frame_over_time{
            .min_max_state = MinMaxCurveMode::Curve,
            .scalar = 0.9999f,
            .max_curve = {.keys = {{.time = 0.0f, .value = 0.0f, .in_slope = 0.0f, .out_slope = 1.0f},
                                   {.time = 1.0f, .value = 1.0f, .in_slope = 1.0f, .out_slope = 0.0f}}}};
        // 全部のコマに対する割合。
        MinMaxCurve texture_sheet_start_frame;
        // 寿命のあいだに、全部のコマを繰り返す回数。
        int32_t texture_sheet_cycles = 1;

        bool velocity_over_lifetime_enabled = false;
        // m/s。X、Y、Z の決め方が違うと、3 軸とも 0 になる。
        MinMaxCurve velocity_over_lifetime_x;
        MinMaxCurve velocity_over_lifetime_y;
        MinMaxCurve velocity_over_lifetime_z;
        ParticleSimulationSpace velocity_over_lifetime_space = ParticleSimulationSpace::Local;

        bool force_over_lifetime_enabled = false;
        // 1 秒あたりに速度へ足す量。X の決め方を、Y と Z にも使う。
        MinMaxCurve force_over_lifetime_x;
        MinMaxCurve force_over_lifetime_y;
        MinMaxCurve force_over_lifetime_z;
        ParticleSimulationSpace force_over_lifetime_space = ParticleSimulationSpace::Local;
        // 2 つの値か 2 つの曲線の間の値を、粒ごとに 1 度ではなく、更新のたびに引き直す。
        bool force_over_lifetime_randomized = false;

        bool limit_velocity_over_lifetime_enabled = false;
        // 速さの上限。
        MinMaxCurve limit_velocity_speed{.scalar = 1.0f};
        // 上限を超えた分を、1/30 秒ごとに減らす割合。
        float limit_velocity_dampen = 0.0f;
        MinMaxCurve limit_velocity_drag;
        bool limit_velocity_multiply_drag_by_size = true;
        bool limit_velocity_multiply_drag_by_velocity = true;

        bool noise_enabled = false;
        // ゆれの速さ。負なら、向きが逆になる。
        MinMaxCurve noise_strength{.scalar = 1.0f};
        // ゆれの細かさ。1 m あたりの格子の数。
        float noise_frequency = 0.5f;
        // 細かさの違うゆれを重ねる数。
        int32_t noise_octaves = 1;
        // オンなら、速さは Frequency によらない。オフなら、速さに Frequency を掛ける。
        bool noise_damping = true;

        bool collision_enabled = false;
        ParticleCollisionType collision_type = ParticleCollisionType::Planes;
        // 面のエンティティ。位置を通り、+Y を表とする。見つからないものは飛ばす。
        std::vector<EntityRef> collision_planes;
        // 当たったときに、全体の速さから減らす割合。
        MinMaxCurve collision_dampen;
        // 面に垂直な速さに掛ける。
        MinMaxCurve collision_bounce{.scalar = 1.0f};
        // 当たったときに減らす、元の寿命に対する割合。
        MinMaxCurve collision_lifetime_loss;
        // 当たりの半径に掛ける倍率。1 なら、粒の大きさの半分。
        float collision_radius_scale = 1.0f;
        LayerMask collision_collides_with;
        // GetParticleCollisionEvents で読める知らせをためる。
        bool collision_send_messages = false;

        // 登録された Particle System は、自分では粒を出さない。
        bool sub_emitters_enabled = false;
        std::vector<ParticleSubEmitter> sub_emitters;
    };
}
