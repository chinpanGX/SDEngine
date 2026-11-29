using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Schema;
using Xunit;

namespace SDEngine.Editor.Tests;

// SCGI のオーバーライド（FR-GI-05 の受け入れ条件 (b)）。型情報は、ランタイムが書いたリポジトリの schema.json の
// SurfaceCacheGlobalIllumination をそのまま使う。
public sealed class SurfaceCacheOverrideViewModelTests
{
    private const string TypeName = "SurfaceCacheGlobalIllumination";
    private static readonly string[] PresetFields = ["size", "distanceFallback", "sampleCount"];

    // 見本の型情報に、リポジトリの schema.json の SurfaceCacheGlobalIllumination を足す。
    private static SchemaDocument CreateSchema()
    {
        var repository = JsonNode.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"))!;
        var surfaceCache = repository["volumeOverrides"]!.AsArray()
            .Single(item => (string?)item!["type"] == TypeName)!;
        return VolumeFixtures.CreateSchema(overrides => overrides.Add(surfaceCache.DeepClone()));
    }

    [Fact]
    public void SurfaceCacheOverrideListsNineItemsAndDisablesPresetFieldsUnlessCustom()
    {
        using var rig = new VolumeFixtures.Rig(VolumeFixtures.ProfilePath, schema: CreateSchema());
        rig.Undo.Execute(VolumeProfileCommands.AddComponent(rig.Profile, TypeName));
        var component = rig.Editor.Overrides.Component(TypeName);

        // 表示名は型情報の名前から作る（FR-INS-03 の決まり。displayName の meta は無い）。
        Assert.Equal(["State", "Intensity", "Quality", "Size", "Distance Fallback", "Sample Count",
                      "Warm Up Sample Multiplier", "Temporal Smoothing", "Patch Budget"],
                     component.Parameters.Select(parameter => parameter.Label));

        // override のチェックを入れても、Quality が Custom でなければ 3 つの欄は編集できない。
        foreach (var name in PresetFields)
        {
            component.Parameter(name).IsOverridden = true;
        }
        Assert.All(PresetFields, name => Assert.False(component.Parameter(name).IsEnabled));

        rig.Undo.Execute(VolumeProfileCommands.Set(rig.Profile, TypeName, "quality", true, JsonValue.Create("Custom")));
        component = rig.Editor.Overrides.Component(TypeName);
        Assert.All(PresetFields, name => Assert.True(component.Parameter(name).IsEnabled));

        rig.Undo.Execute(VolumeProfileCommands.Set(rig.Profile, TypeName, "quality", true, JsonValue.Create("High")));
        component = rig.Editor.Overrides.Component(TypeName);
        Assert.All(PresetFields, name => Assert.False(component.Parameter(name).IsEnabled));
    }
}
