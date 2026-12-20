using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Shell;
using SDEngine.Editor.UiTests;
using SDEngine.Editor.Windows.Tests.Theme;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Shell;

/// <summary>入力欄では修飾キーの無いショートカットがキーを受け取らず、入力欄の外では今と同じに動く。</summary>
[Collection(PlayTintBrushTests.AvalonDockThemeCollection)]
public sealed class ShortcutTextInputTests
{
    private const byte VkLeftShift = 0xA0;
    private const byte VkLeftControl = 0xA2;

    // before は、そのキーが選ぶツールと違うもの。同じだと、コマンドが実行されても値が変わらず、誤りに気づけない。
    [Theory]
    [InlineData(Key.Q, TransformTool.Move)]
    [InlineData(Key.W, TransformTool.Rotate)]
    [InlineData(Key.E, TransformTool.Move)]
    [InlineData(Key.R, TransformTool.Move)]
    [InlineData(Key.F, TransformTool.Move)]
    [InlineData(Key.F2, TransformTool.Move)]
    public void PlainKeyInSearchBoxIsNotHandled(Key key, TransformTool before) => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        var tools = ((MainWindowViewModel)host.Window.DataContext).Tools;
        tools.SelectTool(before);

        var e = Send(host, host.FindByAutomationId<TextBox>("Project_Search"), key);

        Assert.False(e.Handled);
        Assert.Equal(before, tools.Current);
    });

    [Fact]
    public void PlainKeyOutsideTextInputSwitchesTool() => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        var tools = ((MainWindowViewModel)host.Window.DataContext).Tools;
        tools.SelectTool(TransformTool.Rotate);

        var e = Send(host, host.FindByAutomationId<ListBox>("Project_Items"), Key.W);

        Assert.True(e.Handled);
        Assert.Equal(TransformTool.Move, tools.Current);
    });

    [Fact]
    public void CtrlSInSearchBoxSavesScene() => StaTest.Run(() =>
    {
        using var folder = TempFolder.Create();
        using var host = MainWindowTestHost.Show();
        // 保存先が空だと、保存先を聞くダイアログが開いてテストが止まる。
        var path = Path.Combine(folder.Path, "shortcut.scene");
        host.Window.Scene.SetFilePath(path);
        // 未保存のアセットがあると、Ctrl+S がリポジトリの Assets/ を書き換える。
        Assert.Empty(host.Window.DirtyAssets.DirtyAssets);

        var e = Send(host, host.FindByAutomationId<TextBox>("Project_Search"), Key.S, VkLeftControl);

        Assert.True(e.Handled);
        Assert.True(File.Exists(path));
    });

    [Theory]
    [InlineData(Key.F2)]
    [InlineData(Key.Delete)]
    public void GestureMatchesOnlyOutsideTextInput(Key key) => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        var gesture = new PlainKeyGesture(key);

        Assert.True(Matches(gesture, host, new ListBox(), key));
        Assert.True(Matches(gesture, host, new ComboBox(), key));
        Assert.False(Matches(gesture, host, new TextBox(), key));
        Assert.False(Matches(gesture, host, new PasswordBox(), key));
        Assert.False(Matches(gesture, host, new ComboBox { IsEditable = true }, key));
        Assert.False(Matches(gesture, host, new ListBox(), Key.A));
        Assert.False(Matches(gesture, host, new ListBox(), key, VkLeftShift));
        Assert.False(Matches(gesture, host, new ListBox(), key, VkLeftControl));
    });

    [Fact]
    public void EditableComboBoxSendsKeyFromInnerTextBox() => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        // エディタのテーマの ComboBox は、編集する欄を持たない。WPF の既定の見た目に戻して、中の TextBox を作る。
        // 窓に入れない部品は、BeginInit と EndInit を呼ばないと、既定の見た目が当たらない。
        var combo = new ComboBox();
        combo.BeginInit();
        combo.IsEditable = true;
        combo.Style = null;
        combo.EndInit();
        combo.ApplyTemplate();
        var inner = Assert.IsType<TextBox>(combo.Template.FindName("PART_EditableTextBox", combo));
        var gesture = new PlainKeyGesture(Key.W);
        bool? matched = null;
        combo.AddHandler(Keyboard.KeyDownEvent, new KeyEventHandler((_, e) => matched = gesture.Matches(combo, e)), handledEventsToo: true);

        Send(host, inner, Key.W);

        Assert.False(matched);
    });

    [Fact]
    public void GestureMatchesKeyProcessedByIme() => StaTest.Run(() =>
    {
        using var host = MainWindowTestHost.Show();
        var gesture = new PlainKeyGesture(Key.W);

        Assert.True(Matches(gesture, host, new ListBox(), Key.W, ime: true));
        Assert.False(Matches(gesture, host, new TextBox(), Key.W, ime: true));
    });

    private static KeyEventArgs Send(MainWindowTestHost host, UIElement target, Key key, byte? modifier = null)
    {
        var e = CreateKeyDown(host, key);
        WithKeyboardState(modifier, () => target.RaiseEvent(e));
        return e;
    }

    private static bool Matches(PlainKeyGesture gesture, MainWindowTestHost host, UIElement source, Key key, byte? modifier = null, bool ime = false)
    {
        var e = CreateKeyDown(host, key);
        e.Source = source; // 最初に入れた Source が、OriginalSource にもなる。
        if (ime)
        {
            // IME が受けたキーの形（Key が ImeProcessed）を作る公開の API は無い。
            typeof(KeyEventArgs).GetMethod("MarkImeProcessed", BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(e, null);
            Assert.Equal(Key.ImeProcessed, e.Key);
        }
        var matched = false;
        WithKeyboardState(modifier, () => matched = gesture.Matches(source, e));
        return matched;
    }

    private static KeyEventArgs CreateKeyDown(MainWindowTestHost host, Key key) =>
        new(Keyboard.PrimaryDevice, PresentationSource.FromVisual(host.Window)!, 0, key) { RoutedEvent = Keyboard.KeyDownEvent };

    // Keyboard.Modifiers が読む、このスレッドだけのキーの表を差し替える。本物のキーボードには触れない。
    private static void WithKeyboardState(byte? pressed, Action action)
    {
        var previous = new byte[256];
        Assert.True(GetKeyboardState(previous));
        var state = new byte[256];
        if (pressed is { } key)
        {
            state[key] = 0x80;
        }
        Assert.True(SetKeyboardState(state));
        try
        {
            action();
        }
        finally
        {
            SetKeyboardState(previous);
        }
    }

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool GetKeyboardState(byte[] state);

    [DllImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool SetKeyboardState(byte[] state);
}
