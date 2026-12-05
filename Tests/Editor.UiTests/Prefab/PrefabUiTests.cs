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

    private static string Assets => Path.Combine(BuildOutput.RepositoryRoot, "Assets");

    [GpuDesktopFact]
    public void AnEntityDroppedOnTheProject_AppearsAsAPrefabInTheList()
    {
        var before = ExistingCubePrefabs();
        try
        {
            using var app = EditorApp.LaunchWithGpuRuntimeAndDropHook(Scene);
            CreateCubePrefab(app, before);
            app.CloseNormally();
        }
        finally
        {
            DeleteCreated(before);
        }
    }

    // インスタンスの表示（L2）:Prefab を Hierarchy へ落とすと、置いたインスタンスの根が選ばれ、Inspector に Prefab の行が出る。
    [GpuDesktopFact]
    public void SelectingAnInstance_ShowsOpenSelectOverridesInTheInspector()
    {
        var before = ExistingCubePrefabs();
        try
        {
            using var app = EditorApp.LaunchWithGpuRuntimeAndDropHook(Scene);
            CreateCubePrefab(app, before);
            Assert.Null(app.MainWindow.FindFirstDescendant(cf => cf.ByAutomationId("Inspector_Prefab_Open")));

            var effect = DropCubePrefabOnHierarchy(app);

            var open = app.WaitForElementAnywhere("Inspector_Prefab_Open", s_wait);
            var select = app.WaitForElementAnywhere("Inspector_Prefab_Select", s_wait);
            var overrides = app.WaitForElementAnywhere("Inspector_Prefab_Overrides", s_wait);
            Assert.True(open is not null, $"Inspector に Open が出ない（{effect}）");
            Assert.NotNull(select);
            Assert.NotNull(overrides);
            // Open、Select、Overrides は、どれも押せる。
            Assert.True(open.IsEnabled);
            Assert.True(select.IsEnabled);
            Assert.True(overrides.IsEnabled);
            app.CloseNormally();
        }
        finally
        {
            DeleteCreated(before);
        }
    }

    // 上書きの太字（L2）:インスタンスの値を Inspector で変えると、その行の名前が太字になる。UI 自動化は文字の太さを読めないので、
    // 太字と同じ状態から出す ItemStatus（Overridden）で確かめる。値を変えていない行は、そのまま。
    [GpuDesktopFact]
    public void EditingAnInstanceValue_MarksTheRowAsOverridden()
    {
        const string ScaleLabel = "Inspector.Transform.localScale.Label";
        var before = ExistingCubePrefabs();
        try
        {
            using var app = EditorApp.LaunchWithGpuRuntimeAndDropHook(Scene);
            CreateCubePrefab(app, before);
            var effect = DropCubePrefabOnHierarchy(app);
            Assert.True(app.WaitForElementAnywhere("Inspector_Prefab_Open", s_wait) is not null, $"インスタンスが選ばれない（{effect}）");
            Assert.NotNull(app.WaitForElementAnywhere(ScaleLabel, s_wait));
            Assert.NotEqual("Overridden", ItemStatus(app, ScaleLabel));

            // 欄に値を書き、フォーカスを隣の欄へ移して確定する（本物のキーボードは使わない）。
            var box = app.Inspector().TextBox("Inspector.Transform.localScale.X");
            box.Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
            box.Text = "2";
            app.Inspector().TextBox("Inspector.Transform.localScale.Y").Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）

            Assert.True(
                SpinWait.SpinUntil(() => ItemStatus(app, ScaleLabel) == "Overridden", TimeSpan.FromSeconds(15)),
                $"Scale の行が太字にならない（ItemStatus: {ItemStatus(app, ScaleLabel)}）");
            Assert.NotEqual("Overridden", ItemStatus(app, "Inspector.Transform.localRotation.Label"));
            app.CloseNormally();
        }
        finally
        {
            DeleteCreated(before);
        }
    }

    // 上書きの一覧（L2）:インスタンスの値を変えてから Overrides を押すと、一覧に、変えたコンポーネントが出る。
    // 変える前の一覧には出ない。
    [GpuDesktopFact]
    public void OverridesList_ShowsTheChangedComponent()
    {
        const string Item = "Overrides_Item_Transform";
        var before = ExistingCubePrefabs();
        try
        {
            using var app = EditorApp.LaunchWithGpuRuntimeAndDropHook(Scene);
            CreateCubePrefab(app, before);
            var effect = DropCubePrefabOnHierarchy(app);
            Assert.True(app.WaitForElementAnywhere("Inspector_Prefab_Overrides", s_wait) is not null, $"インスタンスが選ばれない（{effect}）");
            Assert.NotNull(app.WaitForElementAnywhere("Inspector.Transform.localScale.Label", s_wait));

            var box = app.Inspector().TextBox("Inspector.Transform.localScale.X");
            box.Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
            box.Text = "2";
            app.Inspector().TextBox("Inspector.Transform.localScale.Y").Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
            Assert.True(
                SpinWait.SpinUntil(() => ItemStatus(app, "Inspector.Transform.localScale.Label") == "Overridden", TimeSpan.FromSeconds(15)),
                "Scale の上書きが記録されない");
            Assert.Null(app.FindElementAnywhere(Item));

            // 行を作り直したあとのボタンを引き直して押す（本物のマウスは使わない）。
            app.WaitForElementAnywhere("Inspector_Prefab_Overrides", s_wait)!.Patterns.Invoke.Pattern.Invoke();

            var item = app.WaitForElementAnywhere(Item, TimeSpan.FromSeconds(15));
            Assert.True(item is not null, "Overrides の一覧に Transform が出ない");
            Assert.Contains("Transform", item.Name);
            Assert.NotNull(app.FindElementAnywhere("Overrides_ApplyAll"));
            Assert.NotNull(app.FindElementAnywhere("Overrides_RevertAll"));
            app.CloseNormally();
        }
        finally
        {
            DeleteCreated(before);
        }
    }

    // Prefab Mode（L2）:Inspector の Open で Prefab Mode になり、Scene View の上にパンくずリスト、Hierarchy に戻るボタンが出る。
    // 戻るボタンで、どちらも消える。
    [GpuDesktopFact]
    public void InspectorOpen_EntersPrefabMode_WithBreadcrumbsAndBackButton()
    {
        const string Breadcrumbs = "PrefabMode_Breadcrumbs";
        const string Back = "Hierarchy_PrefabBack";
        var before = ExistingCubePrefabs();
        try
        {
            using var app = EditorApp.LaunchWithGpuRuntimeAndDropHook(Scene);
            CreateCubePrefab(app, before);
            var effect = DropCubePrefabOnHierarchy(app);
            var open = app.WaitForElementAnywhere("Inspector_Prefab_Open", s_wait);
            Assert.True(open is not null, $"インスタンスが選ばれない（{effect}）");
            Assert.Null(app.FindElementAnywhere(Breadcrumbs));
            Assert.Null(app.FindElementAnywhere(Back));

            // 本物のマウスは使わない。
            open.Patterns.Invoke.Pattern.Invoke();

            Assert.True(app.WaitForElementAnywhere(Breadcrumbs, TimeSpan.FromSeconds(15)) is not null, "パンくずリストが出ない");
            var back = app.WaitForElementAnywhere(Back, TimeSpan.FromSeconds(15));
            Assert.True(back is not null, "戻るボタンが出ない");
            Assert.NotNull(app.FindElementAnywhere("PrefabMode_Crumb_1"));
            Assert.NotNull(app.FindElementAnywhere("PrefabMode_AutoSave"));
            Assert.NotNull(app.FindElementAnywhere("PrefabMode_Save"));

            back.Patterns.Invoke.Pattern.Invoke();

            Assert.True(
                SpinWait.SpinUntil(() => app.FindElementAnywhere(Breadcrumbs) is null, TimeSpan.FromSeconds(15)),
                "戻っても Prefab Mode のまま");
            Assert.Null(app.FindElementAnywhere(Back));
            app.CloseNormally();
        }
        finally
        {
            DeleteCreated(before);
        }
    }

    private static string? ItemStatus(EditorApp app, string automationId)
    {
        return app.FindElementAnywhere(automationId)?.Properties.ItemStatus.ValueOrDefault;
    }

    // Assets/Cube.prefab を Hierarchy の一覧へ落として、インスタンスを置く。受けられるまでくり返す。
    private static string DropCubePrefabOnHierarchy(EditorApp app)
    {
        var deadline = DateTime.UtcNow + s_wait;
        string effect;
        do
        {
            effect = app.DropCommand("HierarchyList Assets/Cube.prefab");
            Assert.True(DateTime.UtcNow < deadline, $"Prefab を Hierarchy に落とせなかった: {effect}");
        }
        while (effect is "effect=None" or "effect=NoAsset" or "effect=NoTarget");
        Assert.NotEqual("effect=NoDropTarget", effect);
        return effect;
    }

    private static HashSet<string> ExistingCubePrefabs()
    {
        var before = Directory.GetFiles(Assets, "Cube*.prefab*", SearchOption.AllDirectories).ToHashSet();
        Assert.DoesNotContain(Path.Combine(Assets, "Cube.prefab"), before);
        return before;
    }

    private static void DeleteCreated(HashSet<string> before)
    {
        foreach (var created in Directory.GetFiles(Assets, "Cube*.prefab*", SearchOption.AllDirectories).Except(before))
        {
            File.Delete(created);
        }
    }

    // エンティティ Cube を Project の一覧へ落として、Assets/Cube.prefab を作る。一覧に出るまで待つ。
    private static void CreateCubePrefab(EditorApp app, HashSet<string> before)
    {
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
            $"一覧に Prefab が出ない（{effect}）。できたファイル: {string.Join(", ", Directory.GetFiles(Assets, "Cube*.prefab*", SearchOption.AllDirectories).Except(before))}");
        Assert.True(File.Exists(Path.Combine(Assets, "Cube.prefab")));
        Assert.True(File.Exists(Path.Combine(Assets, "Cube.prefab.meta")));
    }
}
