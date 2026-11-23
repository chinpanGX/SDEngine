using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.UiTests.SceneView;
using SDEngine.Editor.UiTests;
using Xunit;

namespace SDEngine.Editor.UiTests.Shortcuts;

// FR-EDT-07 の受け入れ条件 2（L2-i。D-TST-09）。実際の Runtime.exe を --null-render --test-mode で起動し、InjectInput（Win32 の入力と同じ InputQueue に入る。D-EDT-16）で
// 入力を送る。ショートカットは同じ chord の Shortcut として順に返り、カメラのキー（右ドラッグ中の WASD）は返らない。
public sealed class ShortcutIntegrationTests
{
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);

    private static InputEventMessage Key(char key, bool ctrl = false) => new() { Kind = InputEventKind.KeyDown, Key = key, Ctrl = ctrl };

    private static InputEventMessage Mouse(InputEventKind kind, InputMouseButton button) => new() { Kind = kind, Button = button };

    private static async Task<(RuntimeConnectionManager Manager, RuntimeQueryClient Client)> StartAsync()
    {
        var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--null-render", "--test-mode"]);
        var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        return (manager, client);
    }

    private static async Task WaitUntilAsync(Func<bool> condition, string what)
    {
        var deadline = DateTime.UtcNow + s_wait;
        while (!condition())
        {
            Assert.True(DateTime.UtcNow < deadline, what);
            await Task.Delay(20);
        }
    }

    [Fact]
    public async Task EveryShortcutKeyIsReturnedAsAShortcut_InTheSameOrder()
    {
        var (manager, client) = await StartAsync();
        using var _ = manager;
        using var __ = client;

        // Q / W / E / R、F、F2、Ctrl+D、Delete、Ctrl+Z、Ctrl+Y、Ctrl+S。
        client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput
        {
            Events =
            [
                Key('Q'), Key('W'), Key('E'), Key('R'), Key('F'),
                new InputEventMessage { Kind = InputEventKind.KeyDown, Key = 0x71 },
                Key('D', ctrl: true),
                new InputEventMessage { Kind = InputEventKind.KeyDown, Key = 0x2E },
                Key('Z', ctrl: true), Key('Y', ctrl: true), Key('S', ctrl: true),
            ],
        });

        string[] expected = ["Q", "W", "E", "R", "F", "F2", "Ctrl+D", "Delete", "Ctrl+Z", "Ctrl+Y", "Ctrl+S"];
        await WaitUntilAsync(() => client.Events<Shortcut>(Shortcut.MessageType).Count >= expected.Length, "Shortcut が 11 個届かなかった");
        Assert.Equal(expected, client.Events<Shortcut>(Shortcut.MessageType).Select(shortcut => shortcut.Chord));
    }

    [Fact]
    public async Task CameraKeysDuringARightDragAreNotReturned()
    {
        var (manager, client) = await StartAsync();
        using var _ = manager;
        using var __ = client;

        // 右ボタンを押したまま W / A / S / D（と Q / E）を送る。そのあとの F は返る（右ボタンを離したので）。F が届いた時点で、先の入力は処理済み。
        client.Send(EnvelopeKind.Command, InjectInput.MessageType, new InjectInput
        {
            Events =
            [
                Mouse(InputEventKind.MouseDown, InputMouseButton.Right),
                Key('W'), Key('A'), Key('S'), Key('D'), Key('Q'), Key('E'),
                Mouse(InputEventKind.MouseUp, InputMouseButton.Right),
                Key('F'),
            ],
        });

        await WaitUntilAsync(() => client.Events<Shortcut>(Shortcut.MessageType).Count >= 1, "Shortcut{F} が届かなかった");
        await Task.Delay(200);
        Assert.Equal(["F"], client.Events<Shortcut>(Shortcut.MessageType).Select(shortcut => shortcut.Chord));
    }
}
