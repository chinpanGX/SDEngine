using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Particles;

/// <summary>
/// 値の決め方（<c>minMaxState</c>）を選べる項目の行。決め方ごとに、出す欄（<see cref="Rows"/>）が変わる。
/// 使わない決め方の値は消さない。決め方を戻したときに使うため。
/// </summary>
public abstract class MinMaxRowViewModel : FieldRowViewModel, IDisposable
{
    private const string StateField = "minMaxState";

    private readonly StructFieldInspector _struct;
    private readonly FieldViewModel _state;
    private readonly IReadOnlyDictionary<string, string[]> _fieldsByMode;
    private readonly Dictionary<string, FieldRowViewModel> _rowsByName;
    private string _shownMode;

    private protected MinMaxRowViewModel(FieldViewModel field, IReadOnlyDictionary<string, string[]> fieldsByMode) : base(field)
    {
        _fieldsByMode = fieldsByMode;
        _struct = new StructFieldInspector(field);
        _state = _struct.Inspector.Field(StateField);
        _rowsByName = fieldsByMode.Values.SelectMany(names => names).Distinct()
            .ToDictionary(name => name, name => StructFieldInspector.CreateRow(_struct.Inspector.Field(name)));
        Modes = [.. new EnumFieldViewModel(_state).Choices.Select(name => new EnumChoice(name, DisplayNames.Nicify(name)))];
        _shownMode = Mode;
        Rows = RowsOf(_shownMode);
        _state.PropertyChanged += OnStateChanged;
    }

    /// <summary>選べる決め方（型情報の順）。</summary>
    public IReadOnlyList<EnumChoice> Modes { get; }

    public string ModeLabel => Modes.FirstOrDefault(choice => choice.Name == Mode)?.Label ?? Mode;

    /// <summary>
    /// 今の決め方。変えると Undo 1 回。新しい決め方が使う曲線と色の変化に点が無ければ、同じ 1 回で、いつも 1（白）の 2 点を入れる。
    /// </summary>
    /// <exception cref="ArgumentException">決め方に無い名前のとき。</exception>
    public string Mode
    {
        get => JsonValues.GetString(_state.Value);
        set
        {
            if (!_fieldsByMode.TryGetValue(value, out var names))
            {
                throw new ArgumentException($"{Name} の決め方に無い値: {value}", nameof(value));
            }
            if (value == Mode || !IsEnabled)
            {
                return;
            }
            var whole = Field.Value!.DeepClone().AsObject();
            whole[StateField] = value;
            foreach (var name in names)
            {
                AddInitialKeys(whole, name, _rowsByName[name].Field.Schema.FieldType);
            }
            CommitValue(whole);
        }
    }

    /// <summary>今の決め方が使う欄。</summary>
    public IReadOnlyList<FieldRowViewModel> Rows { get; private set; }

    /// <summary>今の決め方が使う欄のうち、項目の名前と同じ行に出すもの（数と色）。</summary>
    public IReadOnlyList<FieldRowViewModel> InlineRows => [.. Rows.Where(row => !IsBelow(row))];

    /// <summary>今の決め方が使う欄のうち、名前の行の下に出すもの（曲線と色の変化）。1 行に入らないため。</summary>
    public IReadOnlyList<FieldRowViewModel> BelowRows => [.. Rows.Where(IsBelow)];

    /// <summary>中の値の欄。今の決め方で出ていないものも返す。</summary>
    public T Row<T>(string name) where T : FieldRowViewModel
    {
        return (T)_rowsByName[name];
    }

    public void Dispose()
    {
        _state.PropertyChanged -= OnStateChanged;
        _struct.Dispose();
    }

    private static void AddInitialKeys(JsonObject whole, string name, string fieldType)
    {
        if (fieldType == "curve" && AnimationCurveData.FromJson(whole[name]) is { Keys.Count: 0 } curve)
        {
            whole[name] = (curve with { Keys = [new CurveKey(0, 1, 0, 0), new CurveKey(1, 1, 0, 0)] }).ToJson();
        }
        // 色と不透明度の片方だけに点があるときは、利用者が作った形なので変えない。無い方は、欄の帯で足せる。
        else if (fieldType == "gradient" && GradientData.FromJson(whole[name]) is { ColorKeys.Count: 0, AlphaKeys.Count: 0 } gradient)
        {
            whole[name] = (gradient with { ColorKeys = [new(0, 1, 1, 1), new(1, 1, 1, 1)], AlphaKeys = [new(0, 1), new(1, 1)] }).ToJson();
        }
    }

    private static bool IsBelow(FieldRowViewModel row) => row.Field.Schema.FieldType is "curve" or "gradient";

    private List<FieldRowViewModel> RowsOf(string mode)
    {
        return [.. _fieldsByMode.GetValueOrDefault(mode, []).Select(name => _rowsByName[name])];
    }

    private void OnStateChanged(object? sender, PropertyChangedEventArgs e)
    {
        // 同じ決め方のまま並びを作り直すと、画面の欄がフォーカスとドラッグを失う。
        if (e.PropertyName != nameof(FieldViewModel.Value) || _shownMode == Mode)
        {
            return;
        }
        _shownMode = Mode;
        Rows = RowsOf(_shownMode);
        OnPropertyChanged(nameof(Mode));
        OnPropertyChanged(nameof(ModeLabel));
        OnPropertyChanged(nameof(Rows));
        OnPropertyChanged(nameof(InlineRows));
        OnPropertyChanged(nameof(BelowRows));
    }
}
