using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Volume の Inspector: 決まった要素（Mode、Weight、Priority、Profile、ALL / NONE、行ごとの override チェック）が存在し、
// チェックが外れた行は IsEnabled が false（画素は判定しない）。
// 本物の Editor.exe を --test-scene Tests/Scenes/volume_inspector.scene --select "Global Volume" で起動する。
// シーンは Profile をプロジェクトの根からのパスで指すので、どちらも一時のプロジェクトに写して開く。
// シーンの Volume は Tests/Scenes/volume_inspector.volumeprofile を指し、Profile は DummyOverrideA（C++ に登録したオーバーライド。
// Float の strength は override が入り、Bool の flag は外れている）を 1 つ持つ。
public class VolumeInspectorUiTests
{
    internal const string Scene = "Tests/Scenes/volume_inspector.scene";
    internal const string Profile = "Tests/Scenes/volume_inspector.volumeprofile";

    [DesktopFact]
    public void Volume_inspector_shows_the_S02_elements()
    {
        using var app = EditorApp.LaunchSceneInTempProject(Scene, "Global Volume", Profile);
        var inspector = app.Inspector();

        Assert.Equal(["Transform", "Volume", "Dummy Override A"], inspector.ComponentHeaders());
        // Global のとき、Local だけの行（Shape など）は出ない
        Assert.Equal(["Mode", "Weight", "Priority", "Profile"], inspector.RowLabels("Volume"));
        Assert.True(inspector.Exists("Inspector.Volume.mode"));
        Assert.True(inspector.Exists("Inspector.Volume.weight"));
        Assert.True(inspector.Exists("Inspector.Volume.priority"));
        Assert.True(inspector.Exists("Inspector.Volume.profile"));
        Assert.True(inspector.Exists("Inspector.Volume.profile.New"));
        Assert.True(inspector.Exists("Inspector.Volume.profile.Clone"));
        Assert.True(inspector.Exists("Inspector.Volume.AddOverride"));
        // オーバーライド: ヘッダ、active のチェック、ALL / NONE、行ごとの override チェックと値
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.Active"));
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.All"));
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.None"));
        Assert.Equal(["Strength", "Flag", "Amount", "Floor Value", "Tint"], inspector.RowLabels("DummyOverrideA"));
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.strength.Override"));
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.strength"));
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.flag.Override"));
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.flag"));
        app.CloseNormally();
    }

    [DesktopFact]
    public void A_row_without_the_override_check_is_not_enabled()
    {
        using var app = EditorApp.LaunchSceneInTempProject(Scene, "Global Volume", Profile);
        var inspector = app.Inspector();

        // strength は override が入っている、flag は外れている
        Assert.True(inspector.IsChecked("Inspector.DummyOverrideA.strength.Override"));
        Assert.True(inspector.IsEnabled("Inspector.DummyOverrideA.strength"));
        Assert.False(inspector.IsChecked("Inspector.DummyOverrideA.flag.Override"));
        Assert.False(inspector.IsEnabled("Inspector.DummyOverrideA.flag"));
        // override のチェックそのものは、いつも操作できる
        Assert.True(inspector.IsEnabled("Inspector.DummyOverrideA.flag.Override"));
        app.CloseNormally();
    }

    [DesktopFact]
    public void Checking_the_override_of_a_row_enables_its_value_and_NONE_disables_every_row()
    {
        using var app = EditorApp.LaunchSceneInTempProject(Scene, "Global Volume", Profile);
        var inspector = app.Inspector();

        inspector.Toggle("Inspector.DummyOverrideA.flag.Override");
        Assert.True(inspector.IsEnabled("Inspector.DummyOverrideA.flag"));

        inspector.Invoke("Inspector.DummyOverrideA.None");
        Assert.False(inspector.IsEnabled("Inspector.DummyOverrideA.strength"));
        Assert.False(inspector.IsEnabled("Inspector.DummyOverrideA.flag"));

        inspector.Invoke("Inspector.DummyOverrideA.All");
        Assert.True(inspector.IsEnabled("Inspector.DummyOverrideA.strength"));
        Assert.True(inspector.IsEnabled("Inspector.DummyOverrideA.flag"));
        app.CloseNormally();
    }

    // テスト用ダミーオーバーライド:Add Override のメニューに、ダミーの 2 種（AutomationId と名前）が出る。画素は見ない。
    [DesktopFact]
    public void The_add_override_menu_lists_both_dummy_overrides()
    {
        using var app = EditorApp.LaunchSceneInTempProject(Scene, "Global Volume", Profile);
        var inspector = app.Inspector();
        var timeout = TimeSpan.FromSeconds(10);

        inspector.Invoke("Inspector.Volume.AddOverride");
        // ポップアップはカテゴリの一覧から始まる。Post-processing を開くと、その中の型が出る
        var category = app.WaitForElementAnywhere("AddOverride_Category_Post-processing", timeout);
        Assert.NotNull(category);
        category.AsButton().Invoke();

        var itemA = app.WaitForElementAnywhere("AddOverride_Item_DummyOverrideA", timeout);
        var itemB = app.WaitForElementAnywhere("AddOverride_Item_DummyOverrideB", timeout);
        Assert.NotNull(itemA);
        Assert.NotNull(itemB);
        Assert.Contains("Dummy Override A", TextsOf(itemA));
        Assert.Contains("Dummy Override B", TextsOf(itemB));
        // A は Profile に入っていて押せない（(added)）。B を押すと、追加してポップアップが閉じる
        Assert.False(itemA.IsEnabled);
        Assert.True(itemB.IsEnabled);
        itemB.AsButton().Invoke();
        Thread.Sleep(500);
        app.CloseNormally();
    }

    // ボタンの中身は StackPanel なので、ボタンの Name は空になる。中の文字（TextBlock）の Name を読む。
    private static IEnumerable<string> TextsOf(AutomationElement button)
    {
        return button.FindAllDescendants().Select(element => element.Name).Where(name => !string.IsNullOrEmpty(name));
    }
}
