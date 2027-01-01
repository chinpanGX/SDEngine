using System.Text.RegularExpressions;
using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Particle System の Inspector で色の変化を編集して保存すると、ファイルに同じ値が書かれる。
// シーンは、既定の Particle System（Color over Lifetime だけオン）を持つ Particles 1 つ。
public class ParticleInspectorUiTests
{
    private const string Scene = "Tests/Scenes/particle_inspector.scene";
    private const string Gradient = "Inspector.ParticleSystem.colorOverLifetime.maxGradient";
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(15);

    [DesktopFact]
    public void An_edited_gradient_is_saved_to_the_scene_file()
    {
        using var folder = TempFolder.Create();
        var project = Path.Combine(folder.Path, "project");
        var scene = Path.Combine(project, "Assets", "Scenes", "particle_inspector.scene");
        Directory.CreateDirectory(Path.GetDirectoryName(scene)!);
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, Scene), scene);
        using var app = EditorApp.LaunchProject(
            Path.Combine(folder.Path, "settings"), project, "--no-spawn", "--test-scene", scene, "--select", "Particles");
        Assert.NotNull(app.WaitForElementAnywhere(Gradient + ".Color1", s_wait));
        var inspector = app.Inspector();

        // sizeOverLifetime の行に、Volume と同じ曲線の部品が出る。曲線の部品は UI 自動化の窓口を持たないので、
        // ひな形を引けなかったときに出る値の文字（ID は項目の名前まで）が無いことで見分ける。
        Assert.True(inspector.Exists("Inspector.ParticleSystem.sizeOverLifetime.maxCurve.Label"));
        Assert.False(inspector.Exists("Inspector.ParticleSystem.sizeOverLifetime.maxCurve"));

        inspector.Invoke(Gradient + ".Color1");
        Enter(inspector, "Time", "0.25", "R");
        Enter(inspector, "R", "0.25", "G");
        Enter(inspector, "G", "0.5", "B");
        Enter(inspector, "B", "0.75", "Time");
        inspector.Invoke(Gradient + ".Alpha0");
        Enter(inspector, "A", "0.5", "Time");

        // 当たる面の並びに、要素を足せる。
        inspector.Invoke("Inspector.ParticleSystem.collisionPlanes.Add");
        Assert.NotNull(app.WaitForElementAnywhere("Inspector.ParticleSystem.collisionPlanes.Element0.Pick", s_wait));

        app.WaitForElementAnywhere("Menu.File", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Save", s_wait)!.AsMenuItem().Invoke();

        string[] expected =
        [
            "key0: {r: 1, g: 1, b: 1, a: 0.5}", "key1: {r: 0.25, g: 0.5, b: 0.75, a: 1}", "ctime0: 0", "ctime1: 16384",
            "atime0: 0", "atime1: 65535", "m_NumColorKeys: 2", "m_NumAlphaKeys: 2",
        ];
        Assert.True(
            SpinWait.SpinUntil(() => expected.All(Saved(scene).Contains), s_wait), $"保存した色の変化が違う: {Saved(scene)}");
        Assert.Contains("m_CollisionPlanes:\n  - {fileID: 0}\n", File.ReadAllText(scene));
        app.CloseNormally();
    }

    // 欄に値を書き、フォーカスを別の欄へ移して確定する（本物のキーボードは使わない）。
    private static void Enter(InspectorElements inspector, string field, string value, string next)
    {
        var box = inspector.TextBox($"{Gradient}.{field}");
        box.Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
        box.Text = value;
        inspector.TextBox($"{Gradient}.{next}").Focus(); // 本物の入力: 欄を確定するための UIA の SetFocus（カーソルは動かさない。窓は --no-activate で前面に出さない）
    }

    // colorOverLifetime の maxGradient の部分。
    private static string Saved(string scene)
    {
        try
        {
            return Regex.Match(File.ReadAllText(scene), "m_ColorOverLifetime: .*?maxGradient: (.*?), minGradient:").Groups[1].Value;
        }
        catch (IOException)
        {
            // 保存の途中。
            return "";
        }
    }
}
