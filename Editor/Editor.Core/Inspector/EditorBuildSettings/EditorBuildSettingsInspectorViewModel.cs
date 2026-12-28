using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.EditorBuildSettings;

/// <summary>書き出すシーンの一覧の Inspector の 1 行。操作 1 回が Undo 1 回。</summary>
public sealed class BuildSceneRow : ObservableObject
{
    private readonly EditorBuildSettingsInspectorViewModel _owner;

    internal BuildSceneRow(EditorBuildSettingsInspectorViewModel owner, int row)
    {
        _owner = owner;
        Row = row;
        // 行の数が変わると行を作り直すので、押せるかどうかは、この行の寿命の間は変わらない。
        var last = owner.Document.Scenes.Count - 1;
        MoveUpCommand = new RelayCommand(() => owner.Execute(EditorBuildSettingsCommands.Move(owner.Document, row, row - 1)), () => row > 0);
        MoveDownCommand = new RelayCommand(() => owner.Execute(EditorBuildSettingsCommands.Move(owner.Document, row, row + 1)), () => row < last);
        RemoveCommand = new RelayCommand(() => owner.Execute(EditorBuildSettingsCommands.Remove(owner.Document, row)));
    }

    /// <summary>オフの行も数えた 0 からの番号。</summary>
    public int Row { get; }

    /// <summary>UI 自動化の ID。部品は、このあとに <c>.Enabled</c> などを付ける。</summary>
    public string AutomationId => $"Inspector.EditorBuildSettings.Row.{Row}";

    private EditorBuildSettingsScene Scene => _owner.Document.Scenes[Row];

    public bool Enabled
    {
        get => Scene.Enabled;
        set
        {
            if (value != Enabled)
            {
                _owner.Execute(EditorBuildSettingsCommands.SetEnabled(_owner.Document, Row, value));
            }
        }
    }

    public string Path => Scene.Path;

    /// <summary>Runtime が使う番号。オフの行は null。</summary>
    public int? BuildIndex => _owner.Document.BuildIndexOf(Row);

    /// <summary>シーンのファイルが無い。</summary>
    public bool IsMissing => _owner.IsMissing(Path);

    public IRelayCommand MoveUpCommand { get; }

    public IRelayCommand MoveDownCommand { get; }

    public IRelayCommand RemoveCommand { get; }

    internal void Refresh()
    {
        OnPropertyChanged(string.Empty);
    }
}

/// <summary>
/// 書き出すシーンの一覧（<c>EditorBuildSettings.asset</c>）の Inspector。
/// 編集は Undo できるコマンドで行い、ファイルへは保存のときに書く。
/// </summary>
public sealed class EditorBuildSettingsInspectorViewModel : ObservableObject, IDisposable
{
    private readonly UndoStack _undo;
    private readonly AssetReferenceCatalog? _catalog;

    /// <param name="catalog">シーンの選択リストと GUID の表。null のときは、行を足せず、<c>Missing</c> も出さない。</param>
    public EditorBuildSettingsInspectorViewModel(EditorBuildSettingsDocument document, UndoStack undo, AssetReferenceCatalog? catalog)
    {
        Document = document;
        _undo = undo;
        _catalog = catalog;
        RebuildRows();
        Document.Changed += OnDocumentChanged;
        Document.DirtyChanged += OnDirtyChanged;
        if (_catalog is not null)
        {
            _catalog.Database.Refreshed += RefreshRows;
        }
    }

    public EditorBuildSettingsDocument Document { get; }

    /// <summary>見出しの文字（ファイル名。未保存のとき *）。</summary>
    public string Title => Document.DisplayName;

    public ObservableCollection<BuildSceneRow> Rows { get; } = [];

    public bool CanAccept(AssetDragData? data)
    {
        return PathOf(data) is not null;
    }

    /// <summary>落としたシーンを最後に足す。シーンでなければ、何もせずに偽。</summary>
    public bool Drop(AssetDragData? data)
    {
        if (PathOf(data) is not { } path)
        {
            return false;
        }
        Execute(EditorBuildSettingsCommands.Add(Document, path, data!.Guid));
        return true;
    }

    public AssetPickerViewModel CreatePicker()
    {
        return AssetPickerViewModel.ForAssets(AssetTypeResolver.Scene, _catalog, data => Drop(data));
    }

    internal void Execute(IUndoableCommand command)
    {
        _undo.Execute(command);
    }

    internal bool IsMissing(string path)
    {
        return _catalog is not null && !File.Exists(_catalog.Database.FullPath(path));
    }

    private string? PathOf(AssetDragData? data)
    {
        return data is { IsSubAsset: false } && data.Accepts(AssetTypeResolver.Scene)
            && _catalog is not null && _catalog.Database.TryGetPath(data.Guid, out var path) ? path : null;
    }

    // 数が同じなら行を作り直さない（操作したボタンのフォーカスを保つため）。
    private void RebuildRows()
    {
        var count = Document.Scenes.Count;
        if (Rows.Count == count)
        {
            RefreshRows();
            return;
        }
        Rows.Clear();
        for (var row = 0; row < count; row++)
        {
            Rows.Add(new BuildSceneRow(this, row));
        }
    }

    private void RefreshRows()
    {
        foreach (var row in Rows)
        {
            row.Refresh();
        }
    }

    private void OnDocumentChanged(object? sender, EventArgs e)
    {
        RebuildRows();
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
        if (_catalog is not null)
        {
            _catalog.Database.Refreshed -= RefreshRows;
        }
    }
}
