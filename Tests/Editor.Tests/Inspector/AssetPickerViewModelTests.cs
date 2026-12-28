using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests;

// アセット参照フィールドの選択リスト。Unity の Object Picker と同じ形: 検索欄、None、合う種類の一覧、ダブルクリックで割り当てて閉じる。
public sealed class AssetPickerViewModelTests : IDisposable
{
    private const string Fields = """
        [{"name":"mesh","ftype":"ref","ref":{"kind":"asset","assetType":"Mesh"},"default":null,"meta":{}},
         {"name":"albedo","ftype":"ref","ref":{"kind":"asset","assetType":"Texture"},"default":null,"meta":{}}]
        """;

    private readonly ReferenceRig _rig = new(Fields);

    public void Dispose() => _rig.Dispose();

    private AssetReferenceFieldViewModel Field(string name) => _rig.Component.Field<AssetReferenceFieldViewModel>(name);

    [Fact]
    public void The_list_starts_with_none_and_has_only_matching_types_with_sub_assets_on_their_own_rows()
    {
        var picker = Field("mesh").CreatePicker();

        Assert.Equal("None", picker.Items[0].Name);
        Assert.True(picker.Items[0].IsNone);
        // 内蔵の Mesh、続いてモデルの中の Mesh（親のモデルとは別の行）。モデル本体、Material のサブアセット、テクスチャは出ない。
        Assert.Equal(["None", "Cube", "Sphere", "Plane", "Hall_Pillar", "Hall_Arch"], picker.Items.Select(item => item.Name));
        Assert.Equal(ReferenceRig.ModelPath, picker.Items.Single(item => item.Name == "Hall_Arch").Detail);

        Assert.Equal(["None", "Rounded Rect", "Default Particle", "Brick"], Field("albedo").CreatePicker().Items.Select(item => item.Name));
    }

    [Fact]
    public void Search_narrows_the_rows_and_keeps_none()
    {
        var picker = Field("mesh").CreatePicker();

        picker.SearchText = "ARCH";
        Assert.Equal(["None", "Hall_Arch"], picker.Items.Select(item => item.Name));
        picker.SearchText = "pillar arch";   // 名前の語はすべてを含む（and）
        Assert.Equal(["None"], picker.Items.Select(item => item.Name));
        picker.SearchText = "";
        Assert.Equal(6, picker.Items.Count);
    }

    [Fact]
    public void Choosing_a_row_assigns_it_closes_the_picker_and_undo_restores()
    {
        var mesh = Field("mesh");
        var picker = mesh.CreatePicker();
        var closed = 0;
        picker.CloseRequested += (_, _) => closed++;

        picker.Choose(picker.Items.Single(item => item.Name == "Hall_Pillar"));

        Assert.Equal(1, closed);
        Assert.Equal("Hall_Pillar", mesh.DisplayText);
        Assert.Equal(1, _rig.Undo.UndoCount);
        _rig.Undo.Undo();
        Assert.True(mesh.IsNone);
    }

    [Fact]
    public void Choosing_none_removes_the_assignment_and_choosing_nothing_does_not_close()
    {
        var mesh = Field("mesh");
        mesh.Drop(_rig.Drag(ReferenceRig.ModelPath, "Hall_Arch"));
        var picker = mesh.CreatePicker();
        var closed = 0;
        picker.CloseRequested += (_, _) => closed++;

        picker.Choose(null);
        Assert.Equal(0, closed);
        Assert.Equal("Hall_Arch", mesh.DisplayText);

        picker.ChooseCommand.Execute(picker.Items[0]);   // None の行のダブルクリック
        Assert.Equal(1, closed);
        Assert.True(mesh.IsNone);
        _rig.Undo.Undo();
        Assert.Equal("Hall_Arch", mesh.DisplayText);
    }
}
