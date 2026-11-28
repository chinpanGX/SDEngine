using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-VOL-03: テスト用のダミーのオーバーライド（DummyOverrideA、DummyOverrideB）。型情報は、ランタイムが書いたリポジトリの
// schema.json（Editor/Editor.Core/Protocol/schema.json）をそのまま使う。
// 受け入れ条件 1（編集と保存。往復は完全一致）、2（Add Override の候補にダミー 2 種）、3（追加 → 編集 → 保存 → 読み込みの往復）。
public sealed class DummyOverrideTests : IDisposable
{
    private const string A = "DummyOverrideA";
    private const string B = "DummyOverrideB";

    private readonly SchemaDocument _schema = SampleScenes.LoadSchema();
    private readonly VolumeTempFolder _folder = new();

    public void Dispose()
    {
        _folder.Dispose();
    }

    // 2 種のパラメータをすべて変えた Profile を、Undo のコマンドで作る。
    private VolumeProfileDocument EditedProfile(string path)
    {
        var document = new VolumeProfileDocument(_schema, path);
        var undo = new UndoStack();
        undo.Execute(VolumeProfileCommands.AddComponent(document, A));
        undo.Execute(VolumeProfileCommands.AddComponent(document, B));
        undo.Execute(VolumeProfileCommands.Set(document, A, "strength", true, JsonValue.Create(2.5)));
        undo.Execute(VolumeProfileCommands.Set(document, A, "flag", true, JsonValue.Create(true)));
        undo.Execute(VolumeProfileCommands.Set(document, A, "amount", true, JsonValue.Create(0.75)));
        undo.Execute(VolumeProfileCommands.Set(document, A, "floorValue", false, JsonValue.Create(3.125)));
        undo.Execute(VolumeProfileCommands.Set(document, A, "tint", true, new JsonArray(0.1, 1.5, 3, 0.25)));
        undo.Execute(VolumeProfileCommands.Set(document, B, "mode", true, JsonValue.Create("Screen")));
        undo.Execute(VolumeProfileCommands.Set(document, B, "mask", true, JsonValue.Create("Assets/Textures/Mask.png")));
        undo.Execute(VolumeProfileCommands.Set(document, B, "response", true, VolumeSamples.Curve((0, 0, 0, 1), (0.5, 0.25, 1.5, -2), (1, 1, 0, 0))));
        undo.Execute(VolumeProfileCommands.Set(document, B, "center", true, new JsonArray(0.1, -0.3)));
        undo.Execute(VolumeProfileCommands.Set(document, B, "tint", true, new JsonArray(0.2, 0.4, 0.6, 0.8)));
        undo.Execute(VolumeProfileCommands.SetActive(document, B, false));
        return document;
    }

    [Fact]
    public void The_add_override_list_has_both_dummy_overrides_in_Post_processing()
    {
        var profile = new VolumeProfileDocument(_schema, path: null);
        using var popup = new AddOverrideViewModel(profile, new UndoStack(), _schema);

        var items = popup.Categories.Single(category => category.Name == "Post-processing").Items;
        Assert.Contains(items, item => item.TypeName == A);
        Assert.Contains(items, item => item.TypeName == B);
        Assert.Equal("Dummy Override B", popup.AllItems.Single(item => item.TypeName == B).DisplayName);
    }

    [Fact]
    public void The_dummy_overrides_are_not_offered_as_components()
    {
        // Add Component の候補（components）には出さない（D-VOL-14）。
        Assert.DoesNotContain(_schema.Components, component => component.TypeName is A or B);
        Assert.NotNull(_schema.FindVolumeOverride(A));
        Assert.NotNull(_schema.FindVolumeOverride(B));
    }

    [Fact]
    public void Together_the_two_dummy_overrides_have_all_ten_parameter_types()
    {
        var fields = new[] { A, B }.SelectMany(type => _schema.FindVolumeOverride(type)!.Fields);
        var kinds = fields.Select(field => field.FieldType switch
        {
            "float" when field.Meta.Range is not null => "ClampedFloat",
            "float" when field.Meta.Min is not null => "MinFloat",
            "float" => "Float",
            "color" => "Color",
            "bool" => "Bool",
            "enum" => "Enum",
            "ref" => "Texture",
            "curve" => "Curve",
            "vec2" => "Vector2",
            "vec4" => "Vector4",
            var other => other,
        }).Order().ToArray();

        Assert.Equal(["Bool", "ClampedFloat", "Color", "Curve", "Enum", "Float", "MinFloat", "Texture", "Vector2", "Vector4"], kinds);
    }

    [Fact]
    public void Add_edit_save_and_load_gives_a_profile_with_no_difference()
    {
        var path = _folder.File("dummy.volumeprofile");
        var original = EditedProfile(path);
        original.Save();
        var bytes = File.ReadAllBytes(path);

        var loaded = VolumeProfileSerializer.Load(path, _schema);

        Assert.Null(VolumeSamples.Difference(original, loaded));
        Assert.Equal(bytes, Encoding.UTF8.GetBytes(VolumeProfileSerializer.Write(loaded)));
        Assert.False(loaded.IsDirty);
        // 値が、書いたとおりに戻っている
        Assert.Equal([A, B], loaded.Components.Select(component => component.TypeName));
        Assert.False(loaded.Components[1].Active);
    }

    [Fact]
    public void A_profile_with_the_defaults_of_both_dummy_overrides_round_trips()
    {
        var path = _folder.File("defaults.volumeprofile");
        var document = new VolumeProfileDocument(_schema, path);
        var undo = new UndoStack();
        undo.Execute(VolumeProfileCommands.AddComponent(document, A));
        undo.Execute(VolumeProfileCommands.AddComponent(document, B));
        document.Save();

        var loaded = VolumeProfileSerializer.Load(path, _schema);

        Assert.Null(VolumeSamples.Difference(document, loaded));
    }
}
