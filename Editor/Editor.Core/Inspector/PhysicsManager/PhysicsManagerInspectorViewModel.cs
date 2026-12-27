using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.PhysicsManager;

/// <summary>当たるレイヤーの組の表の 1 行。<paramref name="Cells"/> は、列（番号の大きい順）の並び。</summary>
public sealed record LayerCollisionRow(LayerOption Layer, IReadOnlyList<LayerCollisionCell> Cells);

/// <summary>当たるレイヤーの組の表のマス（2 つのレイヤーが当たるか）。</summary>
public sealed class LayerCollisionCell : ObservableObject
{
    private readonly PhysicsManagerInspectorViewModel _owner;

    internal LayerCollisionCell(PhysicsManagerInspectorViewModel owner, LayerOption row, LayerOption column)
    {
        _owner = owner;
        Row = row;
        Column = column;
    }

    /// <summary>番号の小さいほう。</summary>
    public LayerOption Row { get; }

    /// <summary>番号の大きいほう。対角のマスでは <see cref="Row"/> と同じ。</summary>
    public LayerOption Column { get; }

    public string Name => $"{Row.Name} / {Column.Name}";

    public string AutomationId => $"Inspector.PhysicsManager.Matrix.{Row.Index}.{Column.Index}";

    public bool Collides
    {
        get => _owner.Document.Settings.CanLayersCollide(Row.Index, Column.Index);
        set
        {
            if (value != Collides)
            {
                _owner.Set("Change Layer Collision Matrix", settings => settings.WithLayerCollision(Row.Index, Column.Index, value));
            }
        }
    }

    internal void Refresh()
    {
        OnPropertyChanged(nameof(Collides));
    }
}

/// <summary>レイヤーの名前の欄 1 つ。</summary>
public sealed class LayerNameItem : ObservableObject
{
    private readonly PhysicsManagerInspectorViewModel _owner;

    internal LayerNameItem(PhysicsManagerInspectorViewModel owner, int index)
    {
        _owner = owner;
        Index = index;
    }

    public int Index { get; }

    /// <summary>欄の左の文字。Unity と同じ。</summary>
    public string Label => (IsReadOnly ? "Builtin Layer " : "User Layer ") + Index;

    /// <summary>組み込みのレイヤーは、名前を変えられない。</summary>
    public bool IsReadOnly => LayerNames.IsBuiltin(Index);

    /// <summary>前後の空白を除いて入れる。見えない名前を一覧に作らないため。</summary>
    public string Name
    {
        get => IsReadOnly
            ? TagLayerDefaults.NamedLayers.Single(layer => layer.Index == Index).Name
            : _owner.Document.Settings.LayerNames[Index];
        set
        {
            var name = value.Trim();
            if (IsReadOnly || name == Name)
            {
                // 欄に残った空白を消す。
                Refresh();
                return;
            }
            _owner.Set("Change Layer Name", settings => settings.WithLayerName(Index, name));
        }
    }

    public string AutomationId => $"Inspector.PhysicsManager.Layer.{Index}";

    internal void Refresh()
    {
        OnPropertyChanged(nameof(Name));
    }
}

/// <summary>
/// 物理の設定（<c>PhysicsManager.asset</c>）の Inspector。編集は Undo できるコマンドで行い、ファイルへは保存のときに書く。
/// </summary>
public sealed class PhysicsManagerInspectorViewModel : ObservableObject, IDisposable
{
    private readonly UndoStack _undo;

    public PhysicsManagerInspectorViewModel(PhysicsManagerAssetDocument document, UndoStack undo)
    {
        Document = document;
        _undo = undo;
        LayerNameItems = [.. Enumerable.Range(0, PhysicsManagerSettings.LayerCount).Select(index => new LayerNameItem(this, index))];
        RebuildMatrix();
        Document.Changed += OnDocumentChanged;
        Document.DirtyChanged += OnDirtyChanged;
    }

    public PhysicsManagerAssetDocument Document { get; }

    /// <summary>見出しの文字（ファイル名。未保存のとき *）。</summary>
    public string Title => Document.DisplayName;

    public float GravityX
    {
        get => Document.Settings.Gravity.X;
        set => SetNumber(nameof(GravityX), "Change Gravity", GravityX, value, s => s with { Gravity = s.Gravity with { X = value } });
    }

    public float GravityY
    {
        get => Document.Settings.Gravity.Y;
        set => SetNumber(nameof(GravityY), "Change Gravity", GravityY, value, s => s with { Gravity = s.Gravity with { Y = value } });
    }

    public float GravityZ
    {
        get => Document.Settings.Gravity.Z;
        set => SetNumber(nameof(GravityZ), "Change Gravity", GravityZ, value, s => s with { Gravity = s.Gravity with { Z = value } });
    }

    public float FixedTimestep
    {
        get => Document.Settings.FixedTimestep;
        set
        {
            // 無限大を収めると、有限でない値を受けたことになる。そのまま渡して、SetNumber に断らせる。
            var clamped = float.IsFinite(value)
                ? Math.Clamp(value, PhysicsManagerSettings.MinFixedTimestep, PhysicsManagerSettings.MaxFixedTimestep)
                : value;
            SetNumber(nameof(FixedTimestep), "Change Fixed Timestep", FixedTimestep, clamped, s => s with { FixedTimestep = clamped });
        }
    }

    /// <summary>レイヤーの名前の欄。いつも 32 個で、作り直さない（フォーカスを保つため）。</summary>
    public IReadOnlyList<LayerNameItem> LayerNameItems { get; }

    /// <summary>名前のあるレイヤー。Unity と同じく、番号の大きい順。</summary>
    public IReadOnlyList<LayerOption> MatrixColumns { get; private set; } = [];

    /// <summary>名前のあるレイヤーごとの行。番号の小さい順。同じ組を 2 回出さないよう、番号が行以上の列だけのマスを持つ。</summary>
    public IReadOnlyList<LayerCollisionRow> MatrixRows { get; private set; } = [];

    internal void Set(string name, Func<PhysicsManagerSettings, PhysicsManagerSettings> change)
    {
        _undo.Execute(PhysicsManagerAssetCommands.Set(Document, name, change));
    }

    private void SetNumber(
        string property, string name, float current, float value, Func<PhysicsManagerSettings, PhysicsManagerSettings> change)
    {
        if (float.IsFinite(value) && value != current)
        {
            Set(name, change);
            return;
        }
        // 受けなかった値と、収めたら今と同じになった値を、欄から消す。
        OnPropertyChanged(property);
    }

    // 名前の一覧が同じなら、マスを作り直さない（フォーカスを保つため）。
    private void RebuildMatrix()
    {
        var columns = LayerNames.FromSettings(Document.Settings).Reverse().ToList();
        if (columns.SequenceEqual(MatrixColumns))
        {
            foreach (var cell in MatrixRows.SelectMany(row => row.Cells))
            {
                cell.Refresh();
            }
            return;
        }
        MatrixColumns = columns;
        MatrixRows =
        [
            .. columns.AsEnumerable().Reverse().Select(row => new LayerCollisionRow(
                row, [.. columns.Where(column => column.Index >= row.Index).Select(column => new LayerCollisionCell(this, row, column))])),
        ];
        OnPropertyChanged(nameof(MatrixColumns));
        OnPropertyChanged(nameof(MatrixRows));
    }

    private void OnDocumentChanged(object? sender, EventArgs e)
    {
        RebuildMatrix();
        foreach (var item in LayerNameItems)
        {
            item.Refresh();
        }
        OnPropertyChanged(nameof(GravityX));
        OnPropertyChanged(nameof(GravityY));
        OnPropertyChanged(nameof(GravityZ));
        OnPropertyChanged(nameof(FixedTimestep));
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
