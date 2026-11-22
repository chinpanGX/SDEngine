using Xunit;

namespace SDEngine.Editor.UiTests;

// 受け入れ条件 3（FR-INS-06）: S-02 の要素（Mode、Weight、Priority、Profile、ALL / NONE、行ごとの override チェック）が存在し、
// チェックが外れた行は IsEnabled が false（画素は判定しない）。
// 本物の Editor.exe を --test-scene Tests/Scenes/volume_inspector.scene --select "Global Volume" で起動する（D-EDT-16、D-EDT-19）。
// シーンの Volume は Tests/Scenes/volume_inspector.volumeprofile を指し、Profile は DummyOverrideA（C++ に登録したオーバーライド。
// Float の strength は override が入り、Bool の flag は外れている）を 1 つ持つ。
public class VolumeInspectorUiTests
{
    private const string Scene = "Tests/Scenes/volume_inspector.scene";

    [DesktopFact]
    public void Volume_inspector_shows_the_S02_elements()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Global Volume");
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
        Assert.Equal(["Strength", "Flag"], inspector.RowLabels("DummyOverrideA"));
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.strength.Override"));
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.strength"));
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.flag.Override"));
        Assert.True(inspector.Exists("Inspector.DummyOverrideA.flag"));
        app.CloseNormally();
    }

    [DesktopFact]
    public void A_row_without_the_override_check_is_not_enabled()
    {
        using var app = EditorApp.Launch(testScene: Scene, select: "Global Volume");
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
        using var app = EditorApp.Launch(testScene: Scene, select: "Global Volume");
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
}
