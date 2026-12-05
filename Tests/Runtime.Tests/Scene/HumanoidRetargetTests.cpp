#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/Vrm/VrmImporter.h"
#include "Asset/Vrm/VrmaImporter.h"
#include "Common/TestData.h"
#include "Scene/Animation/ClipSampler.h"
#include "Scene/Animation/HumanoidRetarget.h"

namespace
{
    using namespace SDEngine::Scene;
    using Quat = std::array<double, 4>;

    constexpr double ROTATION_TOLERANCE = 1e-5;    // tolerances.json の animation_pose_rotation
    constexpr double TRANSLATION_TOLERANCE = 1e-5; // 同 animation_pose_translation

    // 基準実装（double）。ハミルトン積で、列ベクトルの規約（Mul(a, b) は b を先に当てる）。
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

    Quat ToQuat(const SDEngine::Float4& q)
    {
        return {q.x, q.y, q.z, q.w};
    }

    // q と -q を同一視した、成分の差の最大。
    double RotationError(const SDEngine::Float4& actual, const Quat& expected)
    {
        double same = 0;
        double flipped = 0;
        const Quat a = ToQuat(actual);
        for (int i = 0; i < 4; ++i)
        {
            same = std::max(same, std::abs(a[i] - expected[i]));
            flipped = std::max(flipped, std::abs(a[i] + expected[i]));
        }
        return std::min(same, flipped);
    }

    // モデルのノードの、レストのワールド回転（double。親の回転 · 自分の回転）。
    Quat RestWorldRotation(const SDEngine::Asset::ModelData& model, int32_t node)
    {
        Quat result = {0, 0, 0, 1};
        for (int32_t i = node; i >= 0; i = model.nodes[static_cast<size_t>(i)].parent)
            result = Mul(ToQuat(model.nodes[static_cast<size_t>(i)].rotation), result);
        return result;
    }
}

TEST_CASE("HumanoidRetarget: the walk on the demo character matches the VRM Animation formula in double")
{
    const auto model = SDEngine::Asset::ImportVrm(
        SDEngine::Tests::AssetsPath("Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm"));
    const auto clip = SDEngine::Asset::ImportVrma(SDEngine::Tests::AssetsPath("Motions/Walk/walk_normal_002.vrma"));
    REQUIRE(model.has_value());
    REQUIRE(clip.has_value());

    const HumanoidRestPose rest = MakeHumanoidRestPose(*model);
    REQUIRE(!rest.bones.empty());

    // 腰の高さの比は、ファイルから計算する（数値を埋め込まない）。
    const auto hips_node = std::find_if(model->humanoid_bones.begin(), model->humanoid_bones.end(),
                                        [](const auto& b) { return b.name == "hips"; });
    REQUIRE(hips_node != model->humanoid_bones.end());
    const auto world = model->model.ComputeWorldMatrices();
    const double model_hips_height = world[hips_node->node].m[3][1];
    const auto hips_track =
        std::find_if(clip->tracks.begin(), clip->tracks.end(), [](const auto& t) { return t.bone == "hips"; });
    REQUIRE(hips_track != clip->tracks.end());
    const double vrma_hips_height = hips_track->rest_translation.y;
    REQUIRE(vrma_hips_height > 0);
    const double hips_scale = model_hips_height / vrma_hips_height;
    MESSAGE("hips scale: " << hips_scale << " (model " << model_hips_height << " / vrma " << vrma_hips_height << ")");
    CHECK(std::abs(ComputeHipsScale(rest, *clip) - hips_scale) <= 1e-6);

    std::vector<SampledTrackPose> poses(clip->tracks.size());
    double max_error = 0;
    size_t checked = 0;
    for (const double t : {0.0, 0.5})
    {
        SampleClip(*clip, t, poses);
        for (size_t i = 0; i < clip->tracks.size(); ++i)
        {
            const auto& track = clip->tracks[i];
            const HumanoidBoneRest* bone = rest.Find(track.bone);
            if (bone == nullptr)
                continue;
            if (poses[i].has_rotation)
            {
                const auto& node = model->model.nodes[bone->node];
                const Quat wp = node.parent >= 0 ? RestWorldRotation(model->model, node.parent) : Quat{0, 0, 0, 1};
                const Quat l = ToQuat(node.rotation);
                // 列ベクトル: W⁻¹ · N · W · L
                const Quat expected = Mul(Mul(Mul(Inv(wp), ToQuat(poses[i].rotation)), wp), l);
                const double error = RotationError(RetargetRotation(*bone, poses[i].rotation), expected);
                max_error = std::max(max_error, error);
                CHECK(error <= ROTATION_TOLERANCE);
                ++checked;
            }
            if (track.bone == "hips" && poses[i].has_translation)
            {
                const auto actual = RetargetHipsTranslation(poses[i].translation, ComputeHipsScale(rest, *clip));
                CHECK(std::abs(actual.x - poses[i].translation.x * hips_scale) <= TRANSLATION_TOLERANCE);
                CHECK(std::abs(actual.y - poses[i].translation.y * hips_scale) <= TRANSLATION_TOLERANCE);
                CHECK(std::abs(actual.z - poses[i].translation.z * hips_scale) <= TRANSLATION_TOLERANCE);
            }
        }
    }
    CHECK(checked > 10);
    MESSAGE("max rotation error: " << max_error << " over " << checked << " bones");
}

TEST_CASE("HumanoidRetarget: a model with rotated rest bones gets a non-identity result")
{
    // 親（Y に 90 度）の下の子: W が単位でないとき、N を当てた結果は N と変わる。
    SDEngine::Asset::VrmModel model;
    SDEngine::Asset::NodeData parent;
    parent.rotation = {0, 0.70710678f, 0, 0.70710678f};
    SDEngine::Asset::NodeData child;
    child.parent = 0;
    model.model.nodes = {parent, child};
    model.humanoid_bones = {{"hips", 0}, {"spine", 1}};
    const HumanoidRestPose rest = MakeHumanoidRestPose(model);
    const HumanoidBoneRest* spine = rest.Find("spine");
    REQUIRE(spine != nullptr);
    const SDEngine::Float4 n = {0.38268343f, 0, 0, 0.92387953f}; // X 軸まわり 45 度
    const Quat wp = {0, 0.70710678, 0, 0.70710678};
    const Quat expected = Mul(Mul(Inv(wp), {n.x, n.y, n.z, n.w}), wp);
    CHECK(RotationError(RetargetRotation(*spine, n), expected) <= ROTATION_TOLERANCE);
    CHECK(RotationError(RetargetRotation(*spine, n), {n.x, n.y, n.z, n.w}) > 0.1);
}

TEST_CASE("HumanoidRetarget: a child with a non-identity rest rotation gets the rest applied first")
{
    // 親（Y に 90 度）の下の、レストが X に 90 度の子: L が単位でないと、L を掛ける側で結果が変わる。
    SDEngine::Asset::VrmModel model;
    SDEngine::Asset::NodeData parent;
    parent.rotation = {0, 0.70710678f, 0, 0.70710678f};
    SDEngine::Asset::NodeData child;
    child.parent = 0;
    child.rotation = {0.70710678f, 0, 0, 0.70710678f};
    model.model.nodes = {parent, child};
    model.humanoid_bones = {{"hips", 0}, {"spine", 1}};
    const HumanoidRestPose rest = MakeHumanoidRestPose(model);
    const HumanoidBoneRest* spine = rest.Find("spine");
    REQUIRE(spine != nullptr);
    const SDEngine::Float4 n = {0.38268343f, 0, 0, 0.92387953f}; // X 軸まわり 45 度
    const Quat wp = {0, 0.70710678, 0, 0.70710678};
    const Quat l = {0.70710678, 0, 0, 0.70710678};
    const Quat delta = Mul(Mul(Inv(wp), {n.x, n.y, n.z, n.w}), wp);
    // 列ベクトル: W⁻¹ · N · W · L（L が右）。L を左に掛けた L · W⁻¹ · N · W とは別の回転になる。
    CHECK(RotationError(RetargetRotation(*spine, n), Mul(delta, l)) <= ROTATION_TOLERANCE);
    CHECK(RotationError(RetargetRotation(*spine, n), Mul(l, delta)) > 0.1);
}

TEST_CASE("HumanoidRetarget: the bundled walk has identity rest rotations and the hips scale is about 0.9081 / 0.9399")
{
    const auto model = SDEngine::Asset::ImportVrm(
        SDEngine::Tests::AssetsPath("Characters/VRM1_Constraint_Twist_Sample/VRM1_Constraint_Twist_Sample.vrm"));
    const auto clip = SDEngine::Asset::ImportVrma(SDEngine::Tests::AssetsPath("Motions/Walk/walk_normal_002.vrma"));
    REQUIRE(model.has_value());
    REQUIRE(clip.has_value());

    // RetargetRotation は .vrma のレストの回転を単位と仮定する。
    for (const auto& track : clip->tracks)
    {
        INFO("ボーン: ", track.bone);
        CHECK(RotationError(track.rest_rotation, {0, 0, 0, 1}) <= ROTATION_TOLERANCE);
    }

    // 計画に書いた実測（モデル 0.9081 / .vrma 0.9399）との突き合わせ。
    const HumanoidRestPose rest = MakeHumanoidRestPose(*model);
    CHECK(ComputeHipsScale(rest, *clip) == doctest::Approx(0.9081 / 0.9399).epsilon(1e-3));
}
