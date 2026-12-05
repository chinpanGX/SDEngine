using Xunit;

namespace SDEngine.Editor.UiTests;

// Prefab の作成（L2）:Hierarchy のエンティティを Project の一覧へ落とすと、一覧に Prefab が出る。
// 本物の Editor.exe を --test-drop-hook 付きで起動し、UI 自動化の ValuePattern で入口の欄に「落とし先 entity:名前」を書く。入口は、Hierarchy の行の
// ドラッグが運ぶ DataObject を、Project の一覧の OLE の IDropTarget（DragEnter、DragOver、Drop）へ渡す。本物のマウスは使わない
// （NoRealInputGuardTests が見張る）。ドラッグを始める操作そのもの（HierarchyPanel の DoDragDrop）は、最後の人の確認（L3）で見る。
// Project は、リポジトリの本物の Assets/ を見るので、作られたファイルは終わりに消す。
public class PrefabUiTests
{
    private const string Scene = "Tests/Scenes/inspector_basic.scene";

    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(90);

    [GpuDesktopFact]
    public void AnEntityDroppedOnTheProject_AppearsAsAPrefabInTheList()
    {
        var assets = Path.Combine(BuildOutput.RepositoryRoot, "Assets");
        var before = Directory.GetFiles(assets, "Cube*.prefab*", SearchOption.AllDirectories).ToHashSet();
        Assert.DoesNotContain(Path.Combine(assets, "Cube.prefab"), before);
        try
        {
            using var app = EditorApp.LaunchWithGpuRuntimeAndDropHook(Scene);
            Assert.NotNull(app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Project_Items")));
            Assert.Null(app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Project_Item:Assets/Cube.prefab")));

            // 接続のときの全体送りが終わってから落とす。その前に作ると、インスタンスの入ったシーンが全体送りで行き、ランタイムが断る
            // （ランタイムは、まだ Prefab を展開しない。終わったあとの作成は、エンティティごとの編集として届く）。
            app.ObserveText("Status.Connection", until: "Runtime: Connected", s_wait);

            // シーンを読み終わるまでは、エンティティが無い（NoAsset）。Project のタブが裏にあるあいだは、落とし先が画面に無い（NoTarget）ので、
            // タブを表に出す。そろったら、Project の一覧が受ける。
            var deadline = DateTime.UtcNow + s_wait;
            string effect;
            do
            {
                RenderGraphViewerAppExtensions.ShowPanelTab(app, "Project");
                effect = app.DropCommand("Project_Items entity:Cube");
                Assert.True(DateTime.UtcNow < deadline, $"エンティティを Project に落とせなかった: {effect}");
            }
            while (effect is "effect=NoAsset" or "effect=NoTarget");
            Assert.DoesNotContain(effect, new[] { "effect=None", "effect=NoDropTarget" });

            var item = app.WaitForElementAnywhere("Project_Item:Assets/Cube.prefab", s_wait);
            Assert.True(
                item is not null,
                $"一覧に Prefab が出ない（{effect}）。できたファイル: {string.Join(", ", Directory.GetFiles(assets, "Cube*.prefab*", SearchOption.AllDirectories).Except(before))}");
            Assert.True(File.Exists(Path.Combine(assets, "Cube.prefab")));
            Assert.True(File.Exists(Path.Combine(assets, "Cube.prefab.meta")));
            app.CloseNormally();
        }
        finally
        {
            foreach (var created in Directory.GetFiles(assets, "Cube*.prefab*", SearchOption.AllDirectories).Except(before))
            {
                File.Delete(created);
            }
        }
    }
}
