using FlaUI.Core.AutomationElements;
using FlaUI.Core.Definitions;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 音のアセットの Inspector で試し聞きができる（L2）。本物の Editor.exe が、実際の Runtime.exe につなぐ。
// --null-render も --test-mode も音の装置を開かないので、テストのあいだ音は出ない。
public class AudioClipInspectorUiTests
{
    private const int SampleRate = 48000;
    private const int Seconds = 3;

    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(30);
    // 3 秒の音が終わって、知らせが届くまでの上限。
    private static readonly TimeSpan s_endWait = TimeSpan.FromSeconds(10);

    [DesktopFact]
    public void PreviewButton_ShowsStop_ThenReturnsWhenTheClipEnds()
    {
        PreviewShowsStopThenReturnsWhenTheClipEnds("--runtime-arg", "--null-render");
    }

    [GpuDesktopFact]
    public void PreviewButton_WorksOnTheGpuRuntime()
    {
        PreviewShowsStopThenReturnsWhenTheClipEnds("--runtime-arg", "--debug-layer", "--runtime-arg", "--test-mode");
    }

    private static void PreviewShowsStopThenReturnsWhenTheClipEnds(params string[] arguments)
    {
        using var folder = TempFolder.Create();
        var project = Path.Combine(folder.Path, "project");
        var wav = Path.Combine(project, "Assets", "Audio", "tone.wav");
        Directory.CreateDirectory(Path.GetDirectoryName(wav)!);
        WriteWav(wav);

        using var app = EditorApp.LaunchProject(Path.Combine(folder.Path, "settings"), project, arguments);
        var tree = app.WaitForElementAnywhere("Project_Tree", s_wait);
        Assert.NotNull(tree);
        AutomationElement? audio = null;
        Assert.True(
            SpinWait.SpinUntil(() => (audio = tree.FindFirstDescendant(cf => cf.ByControlType(ControlType.TreeItem).And(cf.ByName("Audio")))) != null, s_wait),
            "Project の木に Audio が出ない");
        audio!.Patterns.SelectionItem.Pattern.Select();
        var item = app.WaitForElementAnywhere("Project_Item:Assets/Audio/tone.wav", s_wait);
        Assert.NotNull(item);
        item.Patterns.SelectionItem.Pattern.Select();

        var preview = app.WaitForElementAnywhere("Inspector.AudioClip.Preview", s_wait);
        Assert.NotNull(preview);
        Assert.NotNull(app.WaitForElementAnywhere("Inspector.AudioClip.Waveform", s_wait));
        // ランタイムが音を読み終えるまで、ボタンは押せない。
        Assert.True(SpinWait.SpinUntil(() => preview.IsEnabled, s_wait), "Play のボタンが押せるようにならない");
        Assert.Equal("Play", preview.Name);

        preview.Patterns.Invoke.Pattern.Invoke();
        Assert.True(SpinWait.SpinUntil(() => preview.Name == "Stop", s_wait), $"ボタンが Stop にならない: {preview.Name}");
        Assert.True(SpinWait.SpinUntil(() => preview.Name == "Play", s_endWait), $"音が終わっても Play に戻らない: {preview.Name}");
        app.CloseNormally();
    }

    // 16 ビット、モノラルの PCM。440 Hz の正弦波。
    private static void WriteWav(string path)
    {
        var dataBytes = SampleRate * Seconds * 2;
        using var writer = new BinaryWriter(File.Create(path));
        writer.Write("RIFF"u8);
        writer.Write(36 + dataBytes);
        writer.Write("WAVEfmt "u8);
        writer.Write(16);
        writer.Write((short)1);
        writer.Write((short)1);
        writer.Write(SampleRate);
        writer.Write(SampleRate * 2);
        writer.Write((short)2);
        writer.Write((short)16);
        writer.Write("data"u8);
        writer.Write(dataBytes);
        for (var i = 0; i < SampleRate * Seconds; i++)
        {
            writer.Write((short)(Math.Sin(2 * Math.PI * 440 * i / SampleRate) * 8000));
        }
    }
}
