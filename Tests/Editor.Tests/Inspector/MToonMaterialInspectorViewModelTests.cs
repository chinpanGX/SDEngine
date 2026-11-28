using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// MToon の Inspector の行と、変更 1 回で Undo 1 つ
public sealed class MToonMaterialInspectorViewModelTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("mtoonvm").FullName;

    public void Dispose() => Directory.Delete(_dir, true);

    private (MToonMaterialInspectorViewModel View, VrmMaterialOverrides Doc, UndoStack Undo) Create()
    {
        var doc = new VrmMaterialOverrides(VrmMaterialOverridesTests.CreateVrm(_dir));
        var undo = new UndoStack();
        return (new MToonMaterialInspectorViewModel(doc, 0, undo), doc, undo);
    }

    // MToon の Inspector の図と表を、実装の表（MToonMaterialProperties）とは別に写した期待。既定値の null は表で「—」（確かめるのは行があることだけ）。
    // 表示は、スライダーとチェックは値、選択肢は選んでいる名前、色は #RRGGBB、テクスチャだけの行は文字。
    private static readonly (string Section, string Label, string? Default)[] S11 =
    [
        ("Rendering", "Alpha Mode", "Opaque"),
        ("Rendering", "Cutoff", "0.5"),
        ("Rendering", "Double Sided", "False"),
        ("Rendering", "Transparent ZWrite", "False"),
        ("Rendering", "Render Queue Offset", "0"),
        ("Lighting", "Lit Color", null),
        ("Lighting", "Shade Color", "#000000"),
        ("Lighting", "Shading Shift", "0"),
        ("Lighting", "Shading Toony", "0.9"),
        ("Lighting", "Normal Map", "None"),
        ("Global Illumination", "GI Equalization", "0.9"),
        ("Emission", "Emission", null),
        ("Rim", "MatCap", "#FFFFFF"),
        ("Rim", "Parametric Rim Color", "#000000"),
        ("Rim", "Rim Fresnel Power", "5"),
        ("Rim", "Rim Lift", "0"),
        ("Rim", "Rim Multiply Texture", "None"),
        ("Rim", "Rim Lighting Mix", "1"),
        ("Outline", "Outline Width Mode", "None"),
        ("Outline", "Outline Width", "0"),
        ("Outline", "Outline Color", "#000000"),
        ("Outline", "Outline Lighting Mix", "1"),
    ];

    private static string Display(MaterialRowViewModel row) => row switch
    {
        MToonSliderRowViewModel r => r.Value.ToString("G6", System.Globalization.CultureInfo.InvariantCulture),
        MToonIntegerRowViewModel r => r.Value.ToString(System.Globalization.CultureInfo.InvariantCulture),
        MToonToggleRowViewModel r => r.IsChecked.ToString(),
        MToonChoiceRowViewModel r => r.Choices[r.SelectedIndex],
        MToonColorRowViewModel r => r.ColorText,
        MToonTextRowViewModel r => r.Guid ?? "None",
        _ => throw new InvalidOperationException(row.GetType().Name),
    };

    [Fact]
    public void Rows_match_the_s11_layout_and_defaults()
    {
        var doc = new VrmMaterialOverrides(VrmMaterialOverridesTests.CreateVrm(_dir, withMToonFields: false));
        var view = new MToonMaterialInspectorViewModel(doc, 0, new UndoStack());

        var actual = view.Sections.SelectMany(s => s.Rows.Select(r => (Section: s.Title, r.Label, Value: Display(r)))).ToList();

        Assert.Equal(S11.Select(e => (e.Section, e.Label)), actual.Select(a => (a.Section, a.Label)));
        for (var i = 0; i < S11.Length; i++)
        {
            if (S11[i].Default is { } expected)
            {
                Assert.True(expected == actual[i].Value, $"{S11[i].Label}: 期待 {expected}、実際 {actual[i].Value}");
            }
        }
        Assert.Equal("Face (Material, MToon)", view.Header);
        Assert.Equal("MToon", view.Shader.SelectedShader);
        Assert.Equal(["MToon"], view.Shader.Choices);
        Assert.Contains("later", view.UvAnimationNote);
    }

    [Fact]
    public void One_change_sends_one_doc_patch_and_undo_sends_the_restore()
    {
        var path = VrmMaterialOverridesTests.CreateVrm(_dir);
        var doc = new VrmMaterialOverrides(path);
        var undo = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        using var bridge = new VrmMaterialSyncBridge(doc, channel);
        var view = new MToonMaterialInspectorViewModel(doc, 0, undo);
        var row = view.Sections.SelectMany(s => s.Rows).OfType<MToonSliderRowViewModel>().First(r => r.Id == "ShadingToony");

        row.Value = 0.2f;

        var sent = Assert.Single(channel.SentEnvelopes);
        Assert.Equal(DocPatch.MessageType, sent.Type);
        var patch = sent.ReadBody<DocPatch>();
        Assert.Equal(doc.Guid, patch.Guid);
        Assert.Equal("vrmMaterialOverrides/0/shadingToonyFactor", patch.Path);
        Assert.Equal(0.2f, patch.Value!.GetValue<float>());

        undo.Undo();

        Assert.Equal(2, channel.SentEnvelopes.Count);
        Assert.Equal(0.5f, channel.SentEnvelopes[1].ReadBody<DocPatch>().Value!.GetValue<float>());
    }

    [Fact]
    public void Texture_row_assign_sends_a_guid_reference_and_none_clears_it_with_a_null_patch()
    {
        const string guid = "fedcba9876543210fedcba9876543210";
        var doc = new VrmMaterialOverrides(VrmMaterialOverridesTests.CreateVrm(_dir));
        var undo = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        using var bridge = new VrmMaterialSyncBridge(doc, channel);
        var view = new MToonMaterialInspectorViewModel(doc, 0, undo);
        var row = view.Sections.SelectMany(s => s.Rows).OfType<MToonTextRowViewModel>().First(r => r.Spec.Key == "normalTexture");
        var data = new AssetDragData(AssetGuid.Parse(guid), AssetDragData.MainAssetFileId, row.AssetType);

        Assert.True(row.CanAccept(data));
        Assert.False(row.CanAccept(data with { AssetType = "Mesh" }));
        row.Assign(data);

        var patch = Assert.Single(channel.SentEnvelopes).ReadBody<DocPatch>();
        Assert.Equal("vrmMaterialOverrides/0/normalTexture", patch.Path);
        Assert.Equal(guid, patch.Value!["guid"]!.GetValue<string>());
        Assert.Equal(0, patch.Value["fileID"]!.GetValue<int>());
        Assert.Equal(3, patch.Value["type"]!.GetValue<int>());
        Assert.Equal(guid, row.Guid);

        row.Assign(null);

        Assert.Equal(2, channel.SentEnvelopes.Count);
        Assert.Null(channel.SentEnvelopes[1].ReadBody<DocPatch>().Value);
        Assert.Null(row.Guid);
        undo.Undo();
        Assert.Equal(guid, row.Guid);
    }

    [Fact]
    public void Undo_of_the_first_texture_set_sends_a_null_patch_to_restore_the_original()
    {
        const string guid = "fedcba9876543210fedcba9876543210";
        var doc = new VrmMaterialOverrides(VrmMaterialOverridesTests.CreateVrm(_dir));
        var undo = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        using var bridge = new VrmMaterialSyncBridge(doc, channel);
        undo.Execute(new SetVrmMaterialTextureCommand(doc, 0, "normalTexture", "Set Normal Map", guid));

        undo.Undo();

        Assert.Equal(2, channel.SentEnvelopes.Count);
        var patch = channel.SentEnvelopes[1].ReadBody<DocPatch>();
        Assert.Equal("vrmMaterialOverrides/0/normalTexture", patch.Path);
        Assert.Null(patch.Value);
    }

    [Fact]
    public void Render_queue_offset_is_an_integer_row()
    {
        var doc = new VrmMaterialOverrides(VrmMaterialOverridesTests.CreateVrm(_dir));
        var view = new MToonMaterialInspectorViewModel(doc, 0, new UndoStack());
        var row = view.Sections.SelectMany(s => s.Rows).OfType<MToonIntegerRowViewModel>().Single();

        row.Value = 99;

        Assert.Equal("RenderQueueOffset", row.Id);
        Assert.Equal(9, row.Value);
        Assert.Equal([9f], doc.Get(0, "renderQueueOffsetNumber"));
    }

    [Fact]
    public void One_change_is_one_undo_and_one_document_event()
    {
        var (view, doc, undo) = Create();
        var events = 0;
        doc.ValueChanged += (_, _) => events++;
        var row = view.Sections.SelectMany(s => s.Rows).OfType<MToonSliderRowViewModel>().First(r => r.Id == "ShadingToony");

        row.Value = 0.2f;

        Assert.Equal(1, events);
        Assert.Equal(1, undo.UndoCount);
        Assert.Equal(0.2f, row.Value);
        undo.Undo();
        Assert.Equal(0.5f, row.Value);
        Assert.False(row.IsOverridden);
    }

    [Fact]
    public void Color_row_keeps_alpha_and_choice_row_clamps()
    {
        var (view, doc, _) = Create();
        var rows = view.Sections.SelectMany(s => s.Rows).ToList();
        var color = rows.OfType<MToonColorRowViewModel>().First(r => r.Id == "ShadeColor");
        var choice = rows.OfType<MToonChoiceRowViewModel>().First(r => r.Id == "AlphaMode");

        color.ColorText = "#FF0000";
        choice.SelectedIndex = 9;
        choice.SelectedIndex = 2;

        Assert.Equal([1f, 0f, 0f, 1f], doc.Get(0, "shadeColorFactor"));
        Assert.Equal([2f], doc.Get(0, "alphaMode"));
    }
}
