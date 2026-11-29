using System.Globalization;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Debugger;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;

namespace SDEngine.Editor.Core.Lighting;

/// <summary>Active Override の 1 行（パラメータ名、表示名、値の文字）。</summary>
public sealed record ActiveOverrideValue(string Name, string Label, string Text);

/// <summary>
/// Lighting ウィンドウの Active Override の節（FR-LGT-03）。Volume パネルの購読ごとのインスタンス（<see cref="PanelName"/>）で
/// SCGI を選び、ブレンド後の値と、値を出した Volume を表示する。Rendering Debugger の Volume タブの選択は変えない。
/// 購読するのは、節が見えている間（<see cref="IsActive"/>）だけ。
/// </summary>
public sealed partial class ActiveOverrideViewModel : ObservableObject, IDisposable
{
    /// <summary>Volume パネルの、この節の購読（"&lt;パネル名&gt;@&lt;購読の ID&gt;"）。</summary>
    public const string PanelName = "Volume@ActiveOverride";

    public const string ComponentName = "SurfaceCacheGlobalIllumination";

    private const string DefaultSource = "Default";

    private readonly RenderingDebuggerViewModel _debugger;
    private readonly SelectionService _selection;
    private readonly ComponentSchema? _componentSchema;
    private IDisposable? _subscription;
    private EntityId? _lastVolume;

    /// <param name="schema">型情報。値のラベルを Inspector と同じに displayName から引く。無ければパラメータ名から作る。</param>
    public ActiveOverrideViewModel(RenderingDebuggerViewModel debugger, SelectionService selection, SchemaDocument? schema = null)
    {
        _debugger = debugger;
        _selection = selection;
        _componentSchema = schema?.FindVolumeOverride(ComponentName);
        _debugger.ValuesApplied += OnValuesApplied;
    }

    /// <summary>節が見えている間だけ true にする。true の間、Volume パネルを購読する。</summary>
    public bool IsActive
    {
        get => _subscription is not null;
        set
        {
            if (value == IsActive)
            {
                return;
            }
            if (value)
            {
                _subscription = _debugger.AddSubscription(PanelName);
                _debugger.SetWidgetValue(PanelName, "component", JsonValue.Create(ComponentName));
                UpdateValues();
            }
            else
            {
                _subscription?.Dispose();
                _subscription = null;
            }
            OnPropertyChanged();
        }
    }

    /// <summary>t &gt; 0 で SCGI を持つ Volume の名前（適用の順）。</summary>
    [ObservableProperty]
    private IReadOnlyList<string> _contributingVolumes = [];

    /// <summary>値を出した Volume の名前を ", " でつないだもの。無ければ "Default"。</summary>
    [ObservableProperty]
    private string _from = DefaultSource;

    /// <summary>ブレンド後の SCGI の値（Volume パネルの parameters 表の並び）。</summary>
    [ObservableProperty]
    private IReadOnlyList<ActiveOverrideValue> _values = [];

    public string Value(string name) => Values.FirstOrDefault(value => value.Name == name)?.Text ?? "";

    /// <summary>最後に適用した Volume を選ぶ（Inspector に出る）。</summary>
    [RelayCommand(CanExecute = nameof(CanEditInInspector))]
    private void EditInInspector()
    {
        if (_lastVolume is { } id)
        {
            _selection.Set([id], id);
        }
    }

    private bool CanEditInInspector() => _lastVolume is not null;

    public void Dispose()
    {
        IsActive = false;
        _debugger.ValuesApplied -= OnValuesApplied;
    }

    private void OnValuesApplied(object? sender, EventArgs e)
    {
        if (IsActive)
        {
            UpdateValues();
        }
    }

    private void UpdateValues()
    {
        var panel = _debugger.FindPanel(PanelName);
        if (panel is null)
        {
            return;
        }
        var component = panel.Widgets.OfType<EnumFieldViewModel>().FirstOrDefault(widget => widget.Name == "component");
        if (component is not null && component.Value.Length > 0 && component.Value != ComponentName)
        {
            // Runtime が作り直されたなどで選択が外れたときは、選び直す。
            _debugger.SetWidgetValue(PanelName, "component", JsonValue.Create(ComponentName));
        }

        var tables = panel.Widgets.OfType<TableWidgetViewModel>().ToList();
        UpdateVolumes(tables.FirstOrDefault(table => table.Name == "volumes"));
        UpdateParameters(tables.FirstOrDefault(table => table.Name == "parameters"));
    }

    private void UpdateVolumes(TableWidgetViewModel? table)
    {
        var names = new List<string>();
        EntityId? last = null;
        if (table is not null)
        {
            var name = ColumnOf(table, "name");
            var influence = ColumnOf(table, "influence");
            var entity = ColumnOf(table, "entity");
            var hasComponent = ColumnOf(table, "has_component");
            foreach (var row in table.Rows)
            {
                if (!IsPositive(CellOf(row, influence)) || CellOf(row, hasComponent) != bool.TrueString)
                {
                    continue;
                }
                names.Add(CellOf(row, name));
                last = EntityId.TryParse(CellOf(row, entity), out var id) ? id : null;
            }
        }
        ContributingVolumes = names;
        From = names.Count > 0 ? string.Join(", ", names) : DefaultSource;
        _lastVolume = last;
        EditInInspectorCommand.NotifyCanExecuteChanged();
    }

    private void UpdateParameters(TableWidgetViewModel? table)
    {
        if (table is null)
        {
            Values = [];
            return;
        }
        var parameter = ColumnOf(table, "parameter");
        var source = ColumnOf(table, "source");
        var value = ColumnOf(table, "value");
        var hasResult = table.Rows.Any(row => CellOf(row, source) == "Result");
        var wanted = hasResult ? "Result" : DefaultSource;
        Values = table.Rows
            .Where(row => CellOf(row, source) == wanted)
            .Select(row =>
            {
                var name = CellOf(row, parameter);
                return new ActiveOverrideValue(name, LabelOf(name), FormatNumber(CellOf(row, value)));
            })
            .ToList();
    }

    // Inspector（FieldRowViewModel）と同じ決まり: 型情報の displayName、空ならフィールド名から作る。
    private string LabelOf(string name) =>
        _componentSchema?.Fields.FirstOrDefault(field => field.Name == name)?.Meta.DisplayName is { Length: > 0 } displayName
            ? displayName
            : DisplayNames.Nicify(name);

    // 表のセルは末尾の 0 を落とすので、数は小数 3 桁にそろえ直す。
    private static string FormatNumber(string text) =>
        double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var number)
            ? number.ToString("0.000", CultureInfo.InvariantCulture)
            : text;

    private static bool IsPositive(string text) =>
        double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var number) && number > 0;

    private static int ColumnOf(TableWidgetViewModel table, string name)
    {
        for (var index = 0; index < table.Columns.Count; index++)
        {
            if (table.Columns[index].Name == name)
            {
                return index;
            }
        }
        return -1;
    }

    private static string CellOf(IReadOnlyList<string> row, int column) =>
        column >= 0 && column < row.Count ? row[column] : "";
}
