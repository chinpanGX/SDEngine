using FlaUI.Core.AutomationElements;
using Xunit;

namespace SDEngine.Editor.UiTests;

// Audio Mixer のパネルのつまみが、アセットを変える（L2）。本物の Editor.exe が、実際の Runtime.exe（--null-render）につなぐ。
// 操作は UI Automation のパターンだけ（本物のマウスとキーボードは使わない）。
public sealed class AudioMixerPanelUiTests
{
    private const string MasterVolumeKey = "b0000000000000000000000000000001";
    private const string MasterId = "AudioMixer.Group.24300002";

    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(30);

    [DesktopFact]
    public void Slider_ChangesTheAsset()
    {
        using var folder = TempFolder.Create();
        var project = Path.Combine(folder.Path, "project");
        var mixer = Path.Combine(project, "Assets", "Main.mixer");
        // 保存の確認の窓を出さないために、ファイルのあるシーンを開く。
        var scene = Path.Combine(project, "Assets", "Scenes", "inspector_basic.scene");
        CopyFromRepository(Path.Combine("Tests", "Data", "AudioMixer", "editor_sample.mixer"), mixer);
        CopyFromRepository(Path.Combine("Tests", "Scenes", "inspector_basic.scene"), scene);
        Assert.DoesNotContain(MasterVolumeKey + ": -12", MixerLines(mixer));

        using var app = EditorApp.LaunchProject(
            Path.Combine(folder.Path, "settings"), project,
            "--runtime-arg", "--null-render", "--test-scene", scene, "--select-asset", "Assets/Main.mixer");
        app.WaitForElementAnywhere("Menu.Window", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Audio", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Audio Mixer", s_wait)!.AsMenuItem().Invoke();

        var slider = app.WaitForElementAnywhere(MasterId + ".Volume", s_wait);
        Assert.NotNull(slider);
        slider.Patterns.RangeValue.Pattern.SetValue(-12);

        var box = app.WaitForElementAnywhere(MasterId + ".VolumeBox", s_wait);
        Assert.NotNull(box);
        Assert.True(SpinWait.SpinUntil(() => box.Patterns.Value.Pattern.Value.Value == "-12", s_wait), $"欄が -12 にならない: {box.Patterns.Value.Pattern.Value.Value}");

        app.WaitForElementAnywhere("Menu.File", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Save", s_wait)!.AsMenuItem().Invoke();
        Assert.True(
            SpinWait.SpinUntil(() => MixerLines(mixer).Contains(MasterVolumeKey + ": -12"), s_wait),
            "保存した .mixer の m_FloatValues が -12 にならない");
        app.CloseNormally();
    }

    [DesktopFact]
    public void AddingAnEffect_IsSaved()
    {
        using var folder = TempFolder.Create();
        var project = Path.Combine(folder.Path, "project");
        var mixer = Path.Combine(project, "Assets", "Main.mixer");
        // 保存の確認の窓を出さないために、ファイルのあるシーンを開く。
        var scene = Path.Combine(project, "Assets", "Scenes", "inspector_basic.scene");
        CopyFromRepository(Path.Combine("Tests", "Data", "AudioMixer", "editor_sample.mixer"), mixer);
        CopyFromRepository(Path.Combine("Tests", "Scenes", "inspector_basic.scene"), scene);
        Assert.DoesNotContain("m_EffectName: Lowpass", MixerLines(mixer));
        Assert.DoesNotContain(MixerLines(mixer), line => line.EndsWith(": 1000", StringComparison.Ordinal));

        using var app = EditorApp.LaunchProject(
            Path.Combine(folder.Path, "settings"), project,
            "--runtime-arg", "--null-render", "--test-scene", scene, "--select-asset", "Assets/Main.mixer");
        app.WaitForElementAnywhere("Menu.Window", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Audio", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Audio Mixer", s_wait)!.AsMenuItem().Invoke();

        var add = app.WaitForElementAnywhere(MasterId + ".AddEffect", s_wait);
        Assert.NotNull(add);
        add.AsButton().Invoke();
        var item = app.WaitForElementAnywhere(MasterId + ".AddEffect.Lowpass", s_wait);
        Assert.NotNull(item);
        item.AsMenuItem().Invoke();

        // 足した加工の番号は、エディタが決める。欄は、ID の終わりで探す。
        var panel = app.WaitForElementAnywhere("Panel_AudioMixer", s_wait);
        Assert.NotNull(panel);
        AutomationElement? box = null;
        Assert.True(
            SpinWait.SpinUntil(
                () =>
                {
                    box = panel.FindAllDescendants().FirstOrDefault(element =>
                        element.Properties.AutomationId.ValueOrDefault is { } id
                        && id.StartsWith("AudioMixer.Effect.", StringComparison.Ordinal) && id.EndsWith(".Cutoff freq", StringComparison.Ordinal));
                    return box is not null;
                },
                s_wait),
            "足した Lowpass の Cutoff freq の欄が出ない");
        Assert.Equal("5000", box!.Patterns.Value.Pattern.Value.Value);
        box.Patterns.Value.Pattern.SetValue("1000");

        app.WaitForElementAnywhere("Menu.File", s_wait)!.AsMenuItem().Expand();
        app.WaitForElementAnywhere("Menu.Save", s_wait)!.AsMenuItem().Invoke();
        Assert.True(
            SpinWait.SpinUntil(
                () => MixerLines(mixer) is var lines && lines.Contains("m_EffectName: Lowpass")
                    && lines.Any(line => line.EndsWith(": 1000", StringComparison.Ordinal)),
                s_wait),
            "保存した .mixer に、Lowpass と Cutoff freq の 1000 が無い");
        app.CloseNormally();
    }

    private static List<string> MixerLines(string path)
    {
        try
        {
            return [.. File.ReadLines(path).Select(line => line.Trim())];
        }
        catch (IOException)
        {
            // エディタが書いている途中。
            return [];
        }
    }

    private static void CopyFromRepository(string source, string target)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(target)!);
        File.Copy(Path.Combine(BuildOutput.RepositoryRoot, source), target);
    }
}
