#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/VrmTestHelpers.h"
#include "Scene/Animation/AnimatorBones.h"
#include "Scene/Animation/VrmConstraint.h"
#include "Scene/AnimatorControllerTestHelpers.h"
#include "Scene/SceneHolder.h"
#include "Scene/SceneLoader.h"
#include "Scene/SceneWriter.h"

namespace
{
    using namespace SDEngine::Scene;
    using namespace SDEngine::Tests::AnimatorTesting;
    using SDEngine::AssetRef;
    using SDEngine::Float3;
    using SDEngine::Float4;
    using SDEngine::Guid;
    using SDEngine::Asset::VrmConstraintType;
    using SDEngine::Tests::TestGuid;
    using Quat = std::array<double, 4>;
    using Vec = std::array<double, 3>;

    constexpr double ANGLE_TOLERANCE = 0.01;
    constexpr Float4 IDENTITY = {0, 0, 0, 1};
    constexpr std::array<float, 3> WEIGHTS = {0.0f, 0.5f, 1.0f};
    const AssetRef ARM_REF{TestGuid(950), 0};

    // 期待値の計算（double）。Mul(a, b) は b を先に当てる。
    Quat Mul(const Quat& a, const Quat& b)
    {
        return {a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1],
                a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0],
                a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3],
                a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2]};
    }

    Quat Inv(const Quat& q)
    {
        return {-q[0], -q[1], -q[2], q[3]};
    }

    Vec Rotate(const Quat& q, const Vec& v)
    {
        const Quat r = Mul(Mul(q, {v[0], v[1], v[2], 0}), Inv(q));
        return {r[0], r[1], r[2]};
    }

    Quat Around(size_t axis, double degrees)
    {
        const double half = degrees * std::numbers::pi / 360.0;
        Quat q = {0, 0, 0, std::cos(half)};
        q[axis] = std::sin(half);
        return q;
    }

    Quat X(double degrees)
    {
        return Around(0, degrees);
    }

    Quat Y(double degrees)
    {
        return Around(1, degrees);
    }

    Quat Z(double degrees)
    {
        return Around(2, degrees);
    }

    Quat ToQuat(const Float4& q)
    {
        return {q.x, q.y, q.z, q.w};
    }

    Quat ToQuat(const SDEngine::Quaternion& q)
    {
        return {q.x, q.y, q.z, q.w};
    }

    Float4 ToFloat4(const Quat& q)
    {
        return {static_cast<float>(q[0]), static_cast<float>(q[1]), static_cast<float>(q[2]), static_cast<float>(q[3])};
    }

    // 差の回転の角度（度）。符号だけが違う四元数は、同じ回転とみなす。
    double AngleBetween(const Quat& a, const Quat& b)
    {
        const Quat d = Mul(Inv(a), b);
        return 2.0 * std::atan2(std::hypot(d[0], d[1], d[2]), std::abs(d[3])) * 180.0 / std::numbers::pi;
    }

    double AngleBetween(const Vec& a, const Vec& b)
    {
        const Vec cross = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        const double dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
        return std::atan2(std::hypot(cross[0], cross[1], cross[2]), dot) * 180.0 / std::numbers::pi;
    }

    void CheckRotation(const Float4& actual, const Quat& expected)
    {
        const Quat q = ToQuat(actual);
        CHECK(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3] == doctest::Approx(1.0).epsilon(1e-5));
        CHECK(AngleBetween(q, expected) <= ANGLE_TOLERANCE);
    }

    VrmConstraintRest MakeRest(VrmConstraintType type, const Float3& axis, float weight, const Quat& rest,
                               const Quat& source_rest)
    {
        return {{.type = type, .node = 0, .source = 1, .axis = axis, .weight = weight},
                ToFloat4(rest),
                ToFloat4(source_rest)};
    }

    // 根から見た、ノードの位置と回転。
    struct NodePose
    {
        Vec position = {0, 0, 0};
        Quat rotation = {0, 0, 0, 1};
    };

    NodePose WorldPose(const SDEngine::Asset::ModelData& model, const std::vector<Transform>& pose, size_t node)
    {
        const int32_t parent = model.nodes[node].parent;
        const NodePose base = parent < 0 ? NodePose{} : WorldPose(model, pose, static_cast<size_t>(parent));
        const Transform& local = pose[node];
        const Vec moved =
            Rotate(base.rotation, {local.local_position.x, local.local_position.y, local.local_position.z});
        return {{base.position[0] + moved[0], base.position[1] + moved[1], base.position[2] + moved[2]},
                Mul(base.rotation, ToQuat(local.local_rotation))};
    }

    size_t FindNode(const std::string& name)
    {
        const auto& nodes = Provider().model.model.nodes;
        const auto found = std::ranges::find(nodes, name, &SDEngine::Asset::NodeData::name);
        REQUIRE(found != nodes.end());
        return static_cast<size_t>(found - nodes.begin());
    }

    // 左の上腕を 70 度下げたまま止まったクリップ。
    SDEngine::Asset::AnimationClip MakeArmDownClip()
    {
        return MakeConstantClip({{"leftUpperArm", ToFloat4(Z(-70))}});
    }

    struct ArmControllerFixture : ControllerFixture
    {
        ArmControllerFixture() : ControllerFixture(MakeSingleStateController(ARM_REF))
        {
            this->controllers.AddClip(ARM_REF, MakeArmDownClip());
        }
    };

    struct ArmClipFixture : ArmControllerFixture
    {
        ArmClipFixture()
        {
            Animator& animator = this->root.Get<Animator>();
            animator.controller = {};
            animator.clips = {ARM_REF};
        }
    };

    void CheckSleeveFollowsArm(const std::vector<Transform>& pose)
    {
        const auto& model = Provider().model.model;
        const size_t sleeve = FindNode("J_Aim_L_TopsUpperArm");
        const NodePose upper = WorldPose(model, pose, FindNode("J_Bip_L_UpperArm"));
        const NodePose lower = WorldPose(model, pose, FindNode("J_Bip_L_LowerArm"));
        REQUIRE(lower.position[1] < upper.position[1] - 0.05);
        const NodePose world = WorldPose(model, pose, sleeve);
        const Vec to_lower = {lower.position[0] - world.position[0], lower.position[1] - world.position[1],
                              lower.position[2] - world.position[2]};
        CHECK(AngleBetween(Rotate(world.rotation, {1, 0, 0}), to_lower) <= 0.1);
        CHECK(std::abs(AngleBetween(ToQuat(model.nodes[sleeve].rotation), ToQuat(pose[sleeve].local_rotation)) -
                       70.0) <= 0.1);
    }

    double LargestDifference(const std::vector<Transform>& a, const std::vector<Transform>& b)
    {
        double largest = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const Quat p = ToQuat(a[i].local_rotation);
            const Quat q = ToQuat(b[i].local_rotation);
            for (size_t k = 0; k < p.size(); ++k)
            {
                largest = std::max(largest, std::abs(p[k] - q[k]));
            }
        }
        return largest;
    }

    // 番号で引く。読み直したシーンでは、ほかの引き方に頼れないため。
    std::vector<Transform> NodeTransforms(Scene& scene)
    {
        std::vector<Transform> pose(Provider().model.model.nodes.size());
        scene.ForEach<VrmNodeReference>([&](Entity entity) {
            pose[static_cast<size_t>(entity.Read<VrmNodeReference>().node_index)] = entity.Read<Transform>();
        });
        return pose;
    }

    // 制約が制約に頼るモデル。order は、ファイルのノードの並び。
    SDEngine::Asset::VrmModel MakeChainModel(const std::vector<std::string>& order)
    {
        using nlohmann::json;
        const auto index = [&](const std::string& name) { return std::ranges::find(order, name) - order.begin(); };
        const auto extension = [](const char* kind, json body) {
            return json{{"VRMC_node_constraint", {{"specVersion", "1.0"}, {"constraint", {{kind, std::move(body)}}}}}};
        };
        std::map<std::string, json> nodes;
        for (const std::string& name : order)
        {
            nodes[name] = {{"name", name}};
        }
        for (const char* child : {"A", "B", "R", "C", "G"})
        {
            nodes["H"]["children"].push_back(index(child));
        }
        nodes["R"]["children"] = {index("E")};
        nodes["E"]["translation"] = {1, 0, 0};
        nodes["G"]["translation"] = {1, 1, 0};
        nodes["A"]["extensions"] = extension("rotation", {{"source", index("B")}, {"weight", 1.0}});
        nodes["B"]["extensions"] = extension("rotation", {{"source", index("C")}, {"weight", 0.5}});
        nodes["E"]["extensions"] =
            extension("aim", {{"source", index("G")}, {"aimAxis", "PositiveX"}, {"weight", 1.0}});
        nodes["R"]["extensions"] = extension("roll", {{"source", index("C")}, {"rollAxis", "Z"}, {"weight", 1.0}});

        json root = {{"asset", {{"version", "2.0"}}}, {"scene", 0}, {"extensionsUsed", {"VRMC_vrm"}}};
        root["scenes"] = json::array({{{"nodes", {index("H")}}}});
        root["extensions"]["VRMC_vrm"] = {{"specVersion", "1.0"},
                                          {"humanoid", {{"humanBones", {{"hips", {{"node", index("H")}}}}}}}};
        for (const std::string& name : order)
        {
            root["nodes"].push_back(nodes[name]);
        }
        auto vrm = SDEngine::Asset::ImportVrmFromMemory(SDEngine::Tests::BuildGlb(root.dump()));
        REQUIRE(vrm.has_value());
        return std::move(*vrm);
    }
}

TEST_CASE("vrm constraint: rotation copies the change of the source")
{
    for (const float weight : WEIGHTS)
    {
        CAPTURE(weight);
        const auto rest = MakeRest(VrmConstraintType::Rotation, {1, 0, 0}, weight, ToQuat(IDENTITY), X(30));
        CheckRotation(SolveRotationConstraint(rest, ToFloat4(Mul(X(30), Y(90)))), Y(90.0 * weight));
    }
}

TEST_CASE("vrm constraint: rotation uses the rest rotation of the bone")
{
    const std::array<Quat, 3> expected = {
        {{0, 0, 0.707107, 0.707107}, {-0.270598, 0.270598, 0.653281, 0.653281}, {-0.5, 0.5, 0.5, 0.5}}};
    for (size_t i = 0; i < WEIGHTS.size(); ++i)
    {
        CAPTURE(WEIGHTS[i]);
        const auto rest = MakeRest(VrmConstraintType::Rotation, {1, 0, 0}, WEIGHTS[i], Z(90), X(30));
        CheckRotation(SolveRotationConstraint(rest, ToFloat4(Mul(X(30), Y(90)))), expected[i]);
    }
}

TEST_CASE("vrm constraint: roll keeps only the twist")
{
    for (const float weight : WEIGHTS)
    {
        CAPTURE(weight);
        const auto rest = MakeRest(VrmConstraintType::Roll, {1, 0, 0}, weight, ToQuat(IDENTITY), ToQuat(IDENTITY));
        CheckRotation(SolveRollConstraint(rest, ToFloat4(Mul(Y(90), X(60)))), X(60.0 * weight));
    }
}

TEST_CASE("vrm constraint: roll uses the rest rotation of the source")
{
    const auto rest = MakeRest(VrmConstraintType::Roll, {0, 1, 0}, 1.0f, ToQuat(IDENTITY), Z(90));
    CheckRotation(SolveRollConstraint(rest, ToFloat4(Mul(Z(90), X(40)))), Y(40));
}

TEST_CASE("vrm constraint: roll uses the rest rotation of both bones")
{
    const std::array<Quat, 3> expected = {{{0.707107, 0, 0, 0.707107},
                                           {0.696364, 0.122788, -0.122788, 0.696364},
                                           {0.664463, 0.241845, -0.241845, 0.664463}}};
    for (size_t i = 0; i < WEIGHTS.size(); ++i)
    {
        CAPTURE(WEIGHTS[i]);
        const auto rest = MakeRest(VrmConstraintType::Roll, {0, 0, 1}, WEIGHTS[i], X(90), Z(90));
        CheckRotation(SolveRollConstraint(rest, ToFloat4(Mul(Z(90), X(40)))), expected[i]);
    }
}

TEST_CASE("vrm constraint: aim points the axis at the source")
{
    for (const float weight : WEIGHTS)
    {
        CAPTURE(weight);
        const auto rest = MakeRest(VrmConstraintType::Aim, {1, 0, 0}, weight, ToQuat(IDENTITY), ToQuat(IDENTITY));
        CheckRotation(SolveAimConstraint(rest, IDENTITY, {0, 0, 0}, {0, 1, 0}), Z(90.0 * weight));
    }
}

TEST_CASE("vrm constraint: aim uses the parent and the rest rotation")
{
    const std::array<Quat, 3> expected = {
        {{0, 0, 0.707107, 0.707107}, {0.270598, -0.270598, 0.653281, 0.653281}, {0.5, -0.5, 0.5, 0.5}}};
    for (size_t i = 0; i < WEIGHTS.size(); ++i)
    {
        CAPTURE(WEIGHTS[i]);
        const auto rest = MakeRest(VrmConstraintType::Aim, {1, 0, 0}, WEIGHTS[i], Z(90), ToQuat(IDENTITY));
        CheckRotation(SolveAimConstraint(rest, ToFloat4(Y(90)), {0, 0, 0}, {1, 0, 0}), expected[i]);
    }
}

TEST_CASE("vrm constraint: aim handles opposite and equal positions")
{
    // 軸ごとに確かめる。X 軸は、垂直な軸を選ぶときの 2 つ目の候補を通る。
    for (const Float3& axis : {Float3{1, 0, 0}, Float3{0, 1, 0}, Float3{0, 0, 1}})
    {
        CAPTURE(axis.x);
        CAPTURE(axis.y);
        const auto rest = MakeRest(VrmConstraintType::Aim, axis, 1.0f, ToQuat(IDENTITY), ToQuat(IDENTITY));
        const Quat opposite = ToQuat(SolveAimConstraint(rest, IDENTITY, {0, 0, 0}, {-axis.x, -axis.y, -axis.z}));
        CHECK(std::hypot(std::hypot(opposite[0], opposite[1]), std::hypot(opposite[2], opposite[3])) ==
              doctest::Approx(1.0).epsilon(1e-5));
        CHECK(AngleBetween(Rotate(opposite, {axis.x, axis.y, axis.z}), Vec{-axis.x, -axis.y, -axis.z}) <=
              ANGLE_TOLERANCE);
        CheckRotation(SolveAimConstraint(rest, IDENTITY, {1, 2, 3}, {1, 2, 3}), ToQuat(IDENTITY));
    }
}

TEST_CASE("vrm constraint: chained constraints finish in one pass")
{
    std::vector<std::string> order = {"H", "A", "B", "E", "R", "C", "G"};
    for (int pass = 0; pass < 2; ++pass)
    {
        CAPTURE(pass);
        const SDEngine::Asset::VrmModel model = MakeChainModel(order);
        REQUIRE(model.node_constraints.size() == 4);
        const HumanoidRestPose rest = MakeHumanoidRestPose(model);

        Scene scene;
        Entity root = *scene.CreateEntity(TestGuid(1));
        root.Add(Transform{});
        std::map<std::string, Entity> entities;
        for (size_t i = 0; i < model.model.nodes.size(); ++i)
        {
            const auto& node = model.model.nodes[i];
            Entity entity = *scene.CreateEntity(TestGuid(100 + static_cast<uint32_t>(i)));
            Transform transform;
            transform.local_position = {node.translation.x, node.translation.y, node.translation.z};
            entity.Add(transform);
            entity.Add(VrmNodeReference{VRM_REF, static_cast<int32_t>(i)});
            entities.emplace(node.name, entity);
        }
        REQUIRE(scene.SetParent(entities.at("H"), root, 0).has_value());
        uint32_t slot = 0;
        for (const char* child : {"A", "B", "R", "C", "G"})
        {
            REQUIRE(scene.SetParent(entities.at(child), entities.at("H"), slot++).has_value());
        }
        REQUIRE(scene.SetParent(entities.at("E"), entities.at("R"), 0).has_value());

        std::vector<AnimatorBone> bones;
        CollectAnimatorBones(scene, root, bones);
        std::vector<VrmConstraintTarget> targets;
        BindVrmConstraints(bones, VRM_REF, rest.constraints, targets);
        REQUIRE(targets.size() == 4);
        const Float4 turned = ToFloat4(Z(90));
        entities.at("C").Get<Transform>().local_rotation = {turned.x, turned.y, turned.z, turned.w};
        ApplyVrmConstraints(scene, root, rest.constraints, targets);

        for (const auto& [name, degrees] :
             std::map<std::string, double>{{"B", 45.0}, {"A", 45.0}, {"R", 90.0}, {"E", -90.0}})
        {
            CAPTURE(name);
            CHECK(AngleBetween(ToQuat(entities.at(name).Read<Transform>().local_rotation), Z(degrees)) <=
                  ANGLE_TOLERANCE);
        }
        std::ranges::reverse(order);
    }
}

TEST_CASE("vrm constraint: the rest pose does not move the bones")
{
    ClipSwitchFixture f;
    std::vector<AnimatorBone> bones;
    CollectAnimatorBones(f.scene, f.root, bones);
    const auto& constraints = Provider().rest.constraints;
    std::vector<VrmConstraintTarget> targets;
    BindVrmConstraints(bones, VRM_REF, constraints, targets);
    REQUIRE(targets.size() == 14);
    const std::vector<Transform> before = f.CapturePose();
    ApplyVrmConstraints(f.scene, f.root, constraints, targets);
    const std::vector<Transform> after = f.CapturePose();
    for (size_t i = 0; i < before.size(); ++i)
    {
        CAPTURE(i);
        CHECK(AngleBetween(ToQuat(before[i].local_rotation), ToQuat(after[i].local_rotation)) <= ANGLE_TOLERANCE);
        CHECK(before[i].local_position == after[i].local_position);
    }
}

TEST_CASE("vrm constraint: the sleeve follows the arm")
{
    ArmClipFixture clip;
    clip.Update(1);
    CheckSleeveFollowsArm(clip.CapturePose());

    ArmControllerFixture controller;
    controller.Update(1);
    CheckSleeveFollowsArm(controller.CapturePose());

    CHECK(LargestDifference(clip.CapturePose(), controller.CapturePose()) <= 1e-4);
}

TEST_CASE("vrm constraint: the result does not accumulate")
{
    const auto check = [](auto& fixture) {
        fixture.Update(1);
        const std::vector<Transform> first = fixture.CapturePose();
        fixture.Update(99);
        CHECK(LargestDifference(first, fixture.CapturePose()) <= 1e-5);
    };
    ArmClipFixture clip;
    check(clip);
    ArmControllerFixture controller;
    check(controller);
}

TEST_CASE("vrm constraint: stopping returns to the saved pose")
{
    ArmControllerFixture f;
    const auto saved = WriteSceneYaml(f.scene);
    REQUIRE(saved.has_value());
    const auto load = [&saved]() {
        auto scene = std::make_unique<Scene>();
        REQUIRE(LoadSceneYaml(*scene, *saved).has_value());
        return scene;
    };
    SceneHolder holder(load());
    const std::vector<Transform> saved_pose = NodeTransforms(holder.Get());
    SetAnimationProvider(&f.controllers);
    RunAnimator(holder.Get(), 10);
    const size_t sleeve = FindNode("J_Aim_L_TopsUpperArm");
    CHECK(AngleBetween(ToQuat(NodeTransforms(holder.Get())[sleeve].local_rotation),
                       ToQuat(saved_pose[sleeve].local_rotation)) >= 1.0);

    holder.Replace(load());
    CHECK(SamePose(NodeTransforms(holder.Get()), saved_pose));
}
