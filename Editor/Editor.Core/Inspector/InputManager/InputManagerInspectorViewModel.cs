using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.InputManager;

/// <summary>入力の設定の Inspector の軸の 1 つ。値の変更は 1 回が Undo 1 回。</summary>
public sealed class InputAxisItem : ObservableObject
{
    private readonly InputManagerInspectorViewModel _owner;

    internal InputAxisItem(InputManagerInspectorViewModel owner, int index)
    {
        _owner = owner;
        Index = index;
        RemoveCommand = new RelayCommand(() => _owner.Remove(Index));
    }

    public int Index { get; }

    /// <summary>UI 自動化の ID（<c>Inspector.InputManager.Axis.&lt;番号&gt;</c>。項目は <c>.&lt;項目名&gt;</c>）。</summary>
    public string AutomationId => $"Inspector.InputManager.Axis.{Index}";

    public IRelayCommand RemoveCommand { get; }

    private InputAxis Axis => _owner.Document.Axes[Index];

    public string Name { get => Axis.Name; set => Set("Name", Axis.Name, value, a => a with { Name = value }); }

    public string DescriptiveName { get => Axis.DescriptiveName; set => Set("Descriptive Name", Axis.DescriptiveName, value, a => a with { DescriptiveName = value }); }

    public string DescriptiveNegativeName
    {
        get => Axis.DescriptiveNegativeName;
        set => Set("Descriptive Negative Name", Axis.DescriptiveNegativeName, value, a => a with { DescriptiveNegativeName = value });
    }

    public string NegativeButton { get => Axis.NegativeButton; set => Set("Negative Button", Axis.NegativeButton, value, a => a with { NegativeButton = value }); }

    public string PositiveButton { get => Axis.PositiveButton; set => Set("Positive Button", Axis.PositiveButton, value, a => a with { PositiveButton = value }); }

    public string AltNegativeButton
    {
        get => Axis.AltNegativeButton;
        set => Set("Alt Negative Button", Axis.AltNegativeButton, value, a => a with { AltNegativeButton = value });
    }

    public string AltPositiveButton
    {
        get => Axis.AltPositiveButton;
        set => Set("Alt Positive Button", Axis.AltPositiveButton, value, a => a with { AltPositiveButton = value });
    }

    public float Gravity { get => Axis.Gravity; set => Set("Gravity", Axis.Gravity, value, a => a with { Gravity = value }); }

    public float Dead { get => Axis.Dead; set => Set("Dead", Axis.Dead, value, a => a with { Dead = value }); }

    public float Sensitivity { get => Axis.Sensitivity; set => Set("Sensitivity", Axis.Sensitivity, value, a => a with { Sensitivity = value }); }

    public bool Snap { get => Axis.Snap; set => Set("Snap", Axis.Snap, value, a => a with { Snap = value }); }

    public bool Invert { get => Axis.Invert; set => Set("Invert", Axis.Invert, value, a => a with { Invert = value }); }

    /// <summary><see cref="InputAxisOptions.Types"/> の番号。</summary>
    public int Type { get => Axis.Type; set => Set("Type", Axis.Type, value, a => a with { Type = value }); }

    public int AxisNumber { get => Axis.Axis; set => Set("Axis", Axis.Axis, value, a => a with { Axis = value }); }

    /// <summary><see cref="InputAxisOptions.JoyNums"/> の番号。</summary>
    public int JoyNum { get => Axis.JoyNum; set => Set("Joy Num", Axis.JoyNum, value, a => a with { JoyNum = value }); }

    public IReadOnlyList<string> TypeOptions => InputAxisOptions.Types;

    public IReadOnlyList<string> JoyNumOptions => InputAxisOptions.JoyNums;

    internal void Refresh()
    {
        OnPropertyChanged(string.Empty);
    }

    private void Set<T>(string label, T current, T value, Func<InputAxis, InputAxis> change)
    {
        if (!EqualityComparer<T>.Default.Equals(current, value))
        {
            _owner.Execute(InputManagerAssetCommands.SetAxis(_owner.Document, Index, $"Change {label}", change));
        }
    }
}

/// <summary>
/// 入力の設定（<c>InputManager.asset</c>）の Inspector。軸の数と、軸ごとの項目を出す。
/// 編集、追加、削除は Undo できるコマンドで行い、ファイルへは保存のときに書く。
/// </summary>
public sealed class InputManagerInspectorViewModel : ObservableObject, IDisposable
{
    private readonly UndoStack _undo;

    public InputManagerInspectorViewModel(InputManagerAssetDocument document, UndoStack undo)
    {
        Document = document;
        _undo = undo;
        AddCommand = new RelayCommand(() => Execute(InputManagerAssetCommands.Add(Document)));
        RebuildAxes();
        Document.Changed += OnDocumentChanged;
        Document.DirtyChanged += OnDirtyChanged;
    }

    public InputManagerAssetDocument Document { get; }

    public ObservableCollection<InputAxisItem> Axes { get; } = [];

    /// <summary>軸の数（Unity の Size）。</summary>
    public int Size => Document.Axes.Count;

    /// <summary>見出しの文字（ファイル名。未保存のとき *）。</summary>
    public string Title => Document.DisplayName;

    public IRelayCommand AddCommand { get; }

    internal void Execute(IUndoableCommand command)
    {
        _undo.Execute(command);
    }

    internal void Remove(int index)
    {
        Execute(InputManagerAssetCommands.Remove(Document, index));
    }

    // 数が同じなら行を作り直さない（画面の折りたたみと入力中の欄を保つため）。
    private void RebuildAxes()
    {
        if (Axes.Count == Document.Axes.Count)
        {
            foreach (var item in Axes)
            {
                item.Refresh();
            }
            return;
        }
        Axes.Clear();
        for (var index = 0; index < Document.Axes.Count; index++)
        {
            Axes.Add(new InputAxisItem(this, index));
        }
        OnPropertyChanged(nameof(Size));
    }

    private void OnDocumentChanged(object? sender, EventArgs e)
    {
        RebuildAxes();
        OnPropertyChanged(nameof(Title));
    }

    private void OnDirtyChanged(object? sender, EventArgs e)
    {
        OnPropertyChanged(nameof(Title));
    }

    public void Dispose()
    {
        Document.Changed -= OnDocumentChanged;
        Document.DirtyChanged -= OnDirtyChanged;
    }
}
