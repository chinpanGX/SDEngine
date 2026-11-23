using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests;

// FR-PRJ-02 の受け入れ条件 3（L2）: Project の一覧からのドロップを、Hierarchy と Inspector のアセット欄へ落として確かめる。
// 本物の Editor.exe を --test-drop-hook 付きで起動し（実際の Runtime.exe も GPU で起動する。モデルのノード構成を問い合わせるため）、UI 自動化の
// ValuePattern で入口の欄に落とし先を書く。入口は、Project のドラッグが運ぶ DataObject を、落とし先のウィンドウの OLE の IDropTarget
// （DragEnter、DragOver、Drop）へ渡す。本物のマウスは使わない（docs/rules/build-and-test.md の NoRealInputGuardTests）。ドラッグを始める操作そのもの
// （ProjectPanel の DoDragDrop）は、最後の人の確認（L3）で見る。
public class ProjectDragDropUiTests
{
    private const string Scene = "Tests/Scenes/inspector_basic.scene";
    private const string Model = "Assets/Environment/KayKit/CityBuilderBits/bench.gltf";
    private const string Texture = "Assets/Environment/KayKit/CityBuilderBits/citybits_texture.png";

    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(90);

    [GpuDesktopFact]
    public void ADroppedModel_AppearsInTheHierarchy_AndATexture_IsRefused()
    {
        using var app = EditorApp.LaunchWithGpuRuntimeAndDropHook(Scene);
        var list = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("HierarchyList"));
        Assert.NotNull(list);
        Assert.False(HasRow(list, "bench"));

        // モデル以外は落とせない表示（効果が None）。
        Assert.Equal("effect=None", app.DropCommand($"HierarchyList {Texture}"));

        // ランタイムがつながる前は、モデルも落とせない表示になる。つながったら受けて、エンティティが作られる。
        var deadline = DateTime.UtcNow + s_wait;
        string effect;
        do
        {
            effect = app.DropCommand($"HierarchyList {Model}");
            Assert.True(DateTime.UtcNow < deadline, $"モデルが Hierarchy に受け入れられなかった: {effect}");
        }
        while (effect == "effect=None");
        Assert.NotEqual("effect=NoDropTarget", effect);

        var found = false;
        while (!found && DateTime.UtcNow < deadline)
        {
            found = HasRow(list, "bench");
            Thread.Sleep(100);
        }
        Assert.True(found, "落としたモデルの行が Hierarchy に出なかった");
        app.CloseNormally();
    }

    [GpuDesktopFact]
    public void ADroppedAsset_IsAssignedToTheInspectorField_AndAWrongKindIsRefused()
    {
        using var app = EditorApp.LaunchWithGpuRuntimeAndDropHook(Scene, select: "Cube");
        var inspector = app.Inspector();
        Assert.True(inspector.Exists("Inspector.MeshFilter.mesh"));
        var before = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Inspector.MeshFilter.mesh"))!.Name;
        Assert.StartsWith("None", before);

        // 種類の違うもの（テクスチャ）は受けない。
        Assert.Equal("effect=None", app.DropCommand($"Inspector.MeshFilter.mesh {Texture}"));
        Assert.Equal(before, app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Inspector.MeshFilter.mesh"))!.Name);

        // Mesh（モデルのサブアセット）は受けて、割り当たる（名前の欄が None でなくなる）。
        var effect = app.DropCommand($"Inspector.MeshFilter.mesh {Model} 4300000 Mesh");
        Assert.NotEqual("effect=None", effect);
        var after = app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Inspector.MeshFilter.mesh"))!.Name;
        Assert.DoesNotContain("None", after);
        app.CloseNormally();
    }

    private static bool HasRow(AutomationElement list, string name)
    {
        return list.FindAllDescendants().Any(element => element.Name?.Contains(name, StringComparison.Ordinal) == true);
    }
}
