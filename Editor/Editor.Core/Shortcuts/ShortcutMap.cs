using System.Windows.Input;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Shell;

namespace SDEngine.Editor.Core.Shortcuts;

/// <summary>
/// Unity 互換の 11 個のショートカット（Q / W / E / R、F、F2、Ctrl+D、Delete、Ctrl+Z、Ctrl+Y、Ctrl+S）から、行き先の <see cref="ICommand"/> への表（FR-EDT-07）。
/// ランタイムから届いた <c>Shortcut</c>（<see cref="ShortcutDispatcher"/>）と、WPF のキー入力（<c>MainWindow</c> の InputBindings）の両方が、ここを通る。
/// ショートカットの変更は作らない（D-SCOPE-10）ので、表は固定。
/// </summary>
public sealed class ShortcutMap
{
    private readonly Dictionary<KeyChord, ICommand> _commands;

    private ShortcutMap(Dictionary<KeyChord, ICommand> commands)
    {
        _commands = commands;
    }

    /// <summary>決まった 11 個の <c>chord</c>。</summary>
    public static IReadOnlyList<string> Chords { get; } =
        ["Q", "W", "E", "R", "F", "F2", "Ctrl+D", "Delete", "Ctrl+Z", "Ctrl+Y", "Ctrl+S"];

    public IReadOnlyDictionary<KeyChord, ICommand> Commands => _commands;

    /// <param name="tools">Q / W / E / R が切り替えるツール。</param>
    /// <param name="shell">Undo、Redo、Save（FR-EDT-08、FR-EDT-09）と Rename、Duplicate、Delete（FR-HIE-04）の行き先。Edit、File メニューと同じものを使う。</param>
    /// <param name="focusSelection">F の行き先（<see cref="FocusSelectionCommand"/>）。</param>
    public static ShortcutMap Create(ToolState tools, IShellCommands shell, ICommand focusSelection)
    {
        ArgumentNullException.ThrowIfNull(tools);
        ArgumentNullException.ThrowIfNull(shell);
        ArgumentNullException.ThrowIfNull(focusSelection);
        var map = new Dictionary<KeyChord, ICommand>
        {
            [KeyChord.Parse("Q")] = new RelayCommand(() => tools.SelectTool(TransformTool.Hand)),
            [KeyChord.Parse("W")] = new RelayCommand(() => tools.SelectTool(TransformTool.Move)),
            [KeyChord.Parse("E")] = new RelayCommand(() => tools.SelectTool(TransformTool.Rotate)),
            [KeyChord.Parse("R")] = new RelayCommand(() => tools.SelectTool(TransformTool.Scale)),
            [KeyChord.Parse("F")] = focusSelection,
            [KeyChord.Parse("F2")] = shell.Rename,
            [KeyChord.Parse("Ctrl+D")] = shell.Duplicate,
            [KeyChord.Parse("Delete")] = shell.Delete,
            [KeyChord.Parse("Ctrl+Z")] = shell.Undo,
            [KeyChord.Parse("Ctrl+Y")] = shell.Redo,
            [KeyChord.Parse("Ctrl+S")] = shell.Save,
        };
        return new ShortcutMap(map);
    }

    /// <summary>表に無い <paramref name="chord"/> は false。</summary>
    public bool TryGet(KeyChord chord, out ICommand command)
    {
        return _commands.TryGetValue(chord, out command!);
    }
}
