using System.Text;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Sync;

/// <summary>
/// 編集の対象になる状態（シーンのエンティティとコンポーネント、環境、Prefab のつながりと上書き、アセットの中身）の digest。
/// 選択やパネルの配置のような、編集の対象でない状態は含めない。Undo と Redo で状態が戻ったかを、値の一致で確かめるために使う。
/// </summary>
public static class EditorStateDigest
{
    /// <summary>
    /// シーンの digest。Runtime と比べる <see cref="SceneDigest"/> は環境と Prefab の上書きを数えないので、
    /// 保存する YAML の digest も混ぜて、保存で失われない編集をすべて含める。
    /// </summary>
    public static ulong Scene(SceneDocument scene, SchemaDocument schema)
    {
        return Combine(SceneDigest.Compute(scene, schema).Value, Text("Scene", SceneYaml.Write(scene, schema)));
    }

    /// <summary>Volume Profile の digest。Runtime と比べる値に、それが数えない部分（名前など）を含む保存の中身を混ぜる。</summary>
    public static ulong Profile(VolumeProfileDocument document)
    {
        return Combine(
            VolumeProfileDigest.Compute(document, document.Schema),
            Text("VolumeProfile", VolumeProfileSerializer.Write(document)));
    }

    public static ulong Material(MaterialDocument document)
    {
        return Text("Material", MaterialSerializer.Write(document));
    }

    public static ulong RenderPipelineAsset(RenderPipelineAssetDocument document)
    {
        return Text("RenderPipelineAsset", RenderPipelineAssetSerializer.Write(document));
    }

    public static ulong InputManagerAsset(InputManagerAssetDocument document)
    {
        return Text("InputManagerAsset", InputManagerAssetSerializer.Write(document));
    }

    public static ulong PhysicsManagerAsset(PhysicsManagerAssetDocument document)
    {
        return Text("PhysicsManagerAsset", PhysicsManagerAssetSerializer.Write(document));
    }

    public static ulong EditorBuildSettings(EditorBuildSettingsDocument document)
    {
        return Text("EditorBuildSettings", EditorBuildSettingsSerializer.Write(document));
    }

    public static ulong ProjectSettings(ProjectSettingsDocument document)
    {
        return Text("ProjectSettings", ProjectSettingsSerializer.Write(document));
    }

    /// <summary>Physics Material の照合値。保存する YAML と同じ中身から作る。</summary>
    public static ulong PhysicsMaterial(PhysicsMaterialDocument document)
    {
        return Text("PhysicsMaterial", PhysicsMaterialSerializer.Write(document));
    }

    /// <summary>Animator Controller の照合値。保存する YAML と同じ中身から作る。</summary>
    public static ulong AnimatorController(AnimatorControllerDocument document)
    {
        return Text("AnimatorController", AnimatorControllerSerializer.Write(document));
    }

    /// <summary>Audio Mixer の照合値。保存する YAML と同じ中身から作る。</summary>
    public static ulong AudioMixer(AudioMixerDocument document)
    {
        return Text("AudioMixer", AudioMixerSerializer.Write(document));
    }

    /// <summary>VRM のマテリアルの上書きの digest。上書きは <c>.meta</c> に保存するので、保存する <c>.meta</c> の中身で数える。</summary>
    public static ulong VrmMaterialOverrides(VrmMaterialOverrides document)
    {
        return Text("VrmMaterialOverrides", document.MetaText() ?? string.Empty);
    }

    /// <summary>種類の名前付きのテキストの digest（<see cref="DigestBytes.HashDocument"/> と同じハッシュ）。</summary>
    public static ulong Text(string kind, string text)
    {
        return DigestBytes.HashDocument(kind, Encoding.UTF8.GetBytes(text));
    }

    /// <summary>複数の digest を、順番を含めて 1 つにまとめる。</summary>
    public static ulong Combine(params ReadOnlySpan<ulong> digests)
    {
        var bytes = new DigestBytes();
        foreach (var digest in digests)
        {
            bytes.AppendI64(unchecked((long)digest));
        }
        return bytes.Hash();
    }
}
