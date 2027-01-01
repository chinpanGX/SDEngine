using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Create が作る、アセットの初期の中身。値は 1 か所（このクラスの定数）に置き、変えるときもここだけを直す。
/// </summary>
public static class NewAssetTemplates
{
    public const string SceneName = "New Scene";
    public const string VolumeProfileName = "New Volume Profile";
    public const string MaterialName = "New Material";
    public const string ScriptComponentName = "NewComponent";
    public const string ScriptSystemName = "NewSystem";
    public const string InputManagerName = "InputManager";
    public const string PhysicsManagerName = "PhysicsManager";
    public const string PhysicsMaterialName = "New Physics Material";
    public const string AnimatorControllerName = "New Animator Controller";
    public const string AudioMixerName = "NewAudioMixer";
    public const string AvatarMaskName = "New Avatar Mask";
    public const string EditorBuildSettingsName = "EditorBuildSettings";
    public const string ProjectSettingsName = "ProjectSettings";
    public const string ScriptHeaderExtension = ".h";
    public const string ScriptSourceExtension = ".cpp";

    public const string MainCameraName = "Main Camera";
    public const string MainCameraTag = "MainCamera";
    public static readonly Vector3 MainCameraPosition = new(0f, 1f, -10f);

    public const string DirectionalLightName = "Directional Light";
    public static readonly Vector3 DirectionalLightPosition = new(0f, 3f, 0f);

    /// <summary>向き（度。X、Y、Z）。Unity の新しいシーンと同じ。</summary>
    public static readonly Vector3 DirectionalLightEulerDegrees = new(50f, -30f, 0f);

    /// <summary>色（sRGB の 0 から 255）。Unity の新しいシーンと同じ。</summary>
    public static readonly (byte R, byte G, byte B) DirectionalLightColor = (255, 244, 214);

    /// <summary>物理単位（lux）。晴れた日の太陽。</summary>
    public const double DirectionalLightIntensityLux = 100000;

    /// <summary>種類ごとの初期の名前と拡張子。</summary>
    public static (string Name, string Extension) NameOf(AssetKind kind)
    {
        return kind switch
        {
            AssetKind.Scene => (SceneName, ".scene"),
            AssetKind.VolumeProfile => (VolumeProfileName, ".volumeprofile"),
            AssetKind.Material => (MaterialName, ".mat"),
            AssetKind.ScriptComponent => (ScriptComponentName, ScriptHeaderExtension),
            AssetKind.ScriptSystem => (ScriptSystemName, ScriptSourceExtension),
            AssetKind.InputManager => (InputManagerName, ".asset"),
            AssetKind.PhysicsManager => (PhysicsManagerName, ".asset"),
            AssetKind.PhysicsMaterial => (PhysicsMaterialName, ".physicMaterial"),
            AssetKind.AnimatorController => (AnimatorControllerName, ".controller"),
            AssetKind.AudioMixer => (AudioMixerName, ".mixer"),
            AssetKind.AvatarMask => (AvatarMaskName, ".mask"),
            AssetKind.EditorBuildSettings => (EditorBuildSettingsName, ".asset"),
            AssetKind.ProjectSettings => (ProjectSettingsName, ".asset"),
            _ => throw new ArgumentOutOfRangeException(nameof(kind), kind, null),
        };
    }

    /// <summary>新しいシーン: Main Camera と Directional Light（Unity の新しいシーンと同じ配置）。</summary>
    public static SceneDocument Scene(SchemaDocument schema)
    {
        var scene = new SceneDocument();

        var camera = Basic(schema, MainCameraName, MainCameraPosition, Quaternion.Identity);
        new EntityInfoView(camera[0]).Tag = MainCameraTag;
        camera.Add(ComponentData.CreateDefault(schema, "Camera"));
        camera.Add(ComponentData.CreateDefault(schema, "AudioListener"));
        scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, camera);

        var rotation = Quaternion.CreateFromYawPitchRoll(
            DegreesToRadians(DirectionalLightEulerDegrees.Y), DegreesToRadians(DirectionalLightEulerDegrees.X), DegreesToRadians(DirectionalLightEulerDegrees.Z));
        var sun = Basic(schema, DirectionalLightName, DirectionalLightPosition, rotation);
        var light = ComponentData.CreateDefault(schema, "Light");
        light.Set("type", JsonValue.Create("Directional"));
        light.Set("color", new JsonArray(
            JsonValue.Create(DirectionalLightColor.R / 255.0), JsonValue.Create(DirectionalLightColor.G / 255.0),
            JsonValue.Create(DirectionalLightColor.B / 255.0), JsonValue.Create(1.0)));
        light.Set("intensity", JsonValue.Create(DirectionalLightIntensityLux));
        sun.Add(light);
        scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, sun);
        return scene;
    }

    /// <summary>空の Volume Profile（<c>components</c> が空）。</summary>
    public static VolumeProfileDocument VolumeProfile(SchemaDocument schema, string fullPath)
    {
        return new VolumeProfileDocument(schema, fullPath);
    }

    /// <summary>Lit の既定値の Material。</summary>
    public static MaterialDocument Material(string name, string fullPath)
    {
        return MaterialDocument.CreateLit(name, fullPath);
    }

    /// <summary>既定の値の Physics Material。名前は、ファイルの名前から決まる。</summary>
    public static PhysicsMaterialDocument PhysicsMaterial(string fullPath)
    {
        return new PhysicsMaterialDocument(fullPath);
    }

    /// <summary>Base Layer が 1 つで、状態の無い Animator Controller。</summary>
    public static AnimatorControllerDocument AnimatorController(string fullPath)
    {
        return new AnimatorControllerDocument(fullPath);
    }

    /// <summary>
    /// Master のグループと Snapshot を 1 つずつ持つ Audio Mixer。ドキュメントの並びと fileID は、Unity が新しく作るファイルと同じ。
    /// グループ、音量、Snapshot などを見分ける GUID は、作るたびに新しくする（写したファイルどうしで重ならないように）。
    /// </summary>
    public static AudioMixerDocument AudioMixer(string fullPath)
    {
        static string NewId() => Guid.NewGuid().ToString("N");
        var yaml = $$"""
            %YAML 1.1
            %TAG !u! tag:unity3d.com,2011:
            --- !u!241 &24100000
            AudioMixerController:
              m_ObjectHideFlags: 0
              m_CorrespondingSourceObject: {fileID: 0}
              m_PrefabInstance: {fileID: 0}
              m_PrefabAsset: {fileID: 0}
              m_Name: {{Path.GetFileNameWithoutExtension(fullPath)}}
              m_OutputGroup: {fileID: 0}
              m_MasterGroup: {fileID: 24300002}
              m_Snapshots:
              - {fileID: 24500006}
              m_StartSnapshot: {fileID: 24500006}
              m_SuspendThreshold: -80
              m_EnableSuspend: 1
              m_UpdateMode: 0
              m_ExposedParameters: []
              m_AudioMixerGroupViews: []
              m_CurrentViewIndex: 0
              m_TargetSnapshot: {fileID: 24500006}
            --- !u!243 &24300002
            AudioMixerGroupController:
              m_ObjectHideFlags: 0
              m_CorrespondingSourceObject: {fileID: 0}
              m_PrefabInstance: {fileID: 0}
              m_PrefabAsset: {fileID: 0}
              m_Name: Master
              m_AudioMixer: {fileID: 24100000}
              m_GroupID: {{NewId()}}
              m_Children: []
              m_Volume: {{NewId()}}
              m_Pitch: {{NewId()}}
              m_Send: 00000000000000000000000000000000
              m_Effects:
              - {fileID: 24400004}
              m_UserColorIndex: 0
              m_Mute: 0
              m_Solo: 0
              m_BypassEffects: 0
            --- !u!244 &24400004
            AudioMixerEffectController:
              m_ObjectHideFlags: 3
              m_CorrespondingSourceObject: {fileID: 0}
              m_PrefabInstance: {fileID: 0}
              m_PrefabAsset: {fileID: 0}
              m_Name: ""
              m_EffectID: {{NewId()}}
              m_EffectName: Attenuation
              m_MixLevel: {{NewId()}}
              m_Parameters: []
              m_SendTarget: {fileID: 0}
              m_EnableWetMix: 0
              m_Bypass: 0
            --- !u!245 &24500006
            AudioMixerSnapshotController:
              m_ObjectHideFlags: 0
              m_CorrespondingSourceObject: {fileID: 0}
              m_PrefabInstance: {fileID: 0}
              m_PrefabAsset: {fileID: 0}
              m_Name: Snapshot
              m_AudioMixer: {fileID: 24100000}
              m_SnapshotID: {{NewId()}}
              m_FloatValues: {}
              m_TransitionOverrides: {}

            """;
        return AudioMixerSerializer.Read(yaml.ReplaceLineEndings("\n"), fullPath);
    }

    /// <summary>
    /// スクリプトのコンポーネントの <c>.h</c>。型の名前とファイルの名前を同じにする（シーンは <c>.h</c> で型を指す）。
    /// 例のフィールドは、Inspector に出る形を見せるためのもの。
    /// </summary>
    public static string ScriptComponentHeader(string typeName) => $$"""
        #pragma once

        struct {{typeName}}
        {
            float value = 1.0f;
        };

        """;

    /// <summary>スクリプトのコンポーネントの <c>.cpp</c>。<c>.h</c> の型を登録する。</summary>
    public static string ScriptComponentSource(string typeName) => $$"""
        #include "{{typeName}}.h"

        #include "Core/Reflection/ClassId.h"
        #include "Core/Reflection/Reflect.h"
        #include "Scene/ComponentRegistration.h"

        SDENGINE_COMPONENT({{typeName}}, "Script", SDEngine::ClassId::Script, SDENGINE_FIELD(value))

        """;

    /// <summary>スクリプトのシステムの <c>.cpp</c>。登録と、空の Update。</summary>
    public static string ScriptSystemSource(string typeName) => $$"""
        #include "Core/FrameTiming.h"
        #include "Scene/System.h"
        #include "Scene/SystemRegistry.h"

        struct {{typeName}} final : SDEngine::Scene::ISystem
        {
            void Update([[maybe_unused]] SDEngine::Scene::SystemContext& context) override
            {
            }
        };

        SDENGINE_SYSTEM({{typeName}}, SDEngine::FrameTiming::Simulation)

        """;

    private static List<ComponentData> Basic(SchemaDocument schema, string name, Vector3 position, Quaternion rotation)
    {
        var info = ComponentData.CreateDefault(schema, EntityInfoView.TypeName);
        new EntityInfoView(info).Name = name;
        var transform = ComponentData.CreateDefault(schema, TransformView.TypeName);
        var view = new TransformView(transform) { LocalPosition = position, LocalRotation = rotation };
        _ = view;
        return [info, transform];
    }

    private static float DegreesToRadians(float degrees) => degrees * MathF.PI / 180f;
}
