using System.Diagnostics;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.UiTests.Playback;

// 本物のランタイム（Runtime.exe。--null-render）に ClearPlayerPrefs を送ると、保存のフォルダの PlayerPrefs.json だけが消える。
// 保存のフォルダは一時のフォルダにする。利用者の本物のフォルダには触らない。
public sealed class ClearPlayerPrefsIntegrationTests
{
    private static readonly TimeSpan s_connectWait = TimeSpan.FromSeconds(20);
    private static readonly TimeSpan s_clearWait = TimeSpan.FromSeconds(15);

    [Fact]
    public async Task Clear_EmptiesTheFileOfTheRealRuntime()
    {
        var root = Directory.CreateTempSubdirectory("sdengine-clear-prefs-").FullName;
        try
        {
            var prefs = Path.Combine(root, "PlayerPrefs.json");
            var save = Path.Combine(root, "Saves", "a.json");
            File.WriteAllText(prefs, """{"a":{"int":1}}""");
            Directory.CreateDirectory(Path.GetDirectoryName(save)!);
            File.WriteAllText(save, "{}");

            using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, "--null-render", "--persistent-data-dir", root);
            manager.Start();
            await manager.WaitForStateAsync(ConnectionState.Connected, s_connectWait);
            Assert.True(File.Exists(prefs));

            var result = manager.Channel.Send(Envelope.Create(EnvelopeKind.Command, ClearPlayerPrefs.MessageType, new ClearPlayerPrefs()));
            Assert.Equal(SendResult.Sent, result);

            var watch = Stopwatch.StartNew();
            while (File.Exists(prefs) && watch.Elapsed < s_clearWait)
            {
                await Task.Delay(50);
            }
            Assert.False(File.Exists(prefs));
            Assert.True(File.Exists(save));
        }
        finally
        {
            Directory.Delete(root, recursive: true);
        }
    }
}
