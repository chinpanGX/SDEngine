using System.Collections.ObjectModel;
using System.ComponentModel;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// 色の変化の編集部品。帯の上に不透明度の点、下に色の点を出す。
/// 編集は <see cref="FieldViewModel"/> を通り、操作 1 つが Undo 1 回。ドラッグは、離したときに 1 回（<see cref="FieldDragSession"/>）。
/// 帯を押して足した点は、離すまで動かせる。足すことと動かすことを合わせて Undo 1 回。
/// </summary>
public sealed class GradientEditorViewModel : FieldRowViewModel
{
    /// <summary>部品の高さ。上から、不透明度の点の列、帯、色の点の列。</summary>
    public const double Height = KeySize + BandHeight + KeySize;

    public const double BandHeight = 18;

    /// <summary>点の幅と高さ。点の中心が帯の端に来るので、帯の両端をこの半分だけ空ける。</summary>
    public const double KeySize = 10;

    private const int BandSegments = 64;

    private readonly ObservableCollection<GradientKeyViewModel> _colorKeys = [];
    private readonly ObservableCollection<GradientKeyViewModel> _alphaKeys = [];
    private readonly IReadOnlyList<VectorComponentViewModel> _colorFields;
    private readonly IReadOnlyList<VectorComponentViewModel> _alphaFields;
    private FieldDragSession? _drag;
    private GradientData? _dragStart;
    private int _dragStartIndex;
    private bool _dragAddedKey;
    private bool _selectedIsAlpha;
    private int _selectedIndex = -1;

    internal GradientEditorViewModel(FieldViewModel field) : base(field)
    {
        ColorKeys = new ReadOnlyObservableCollection<GradientKeyViewModel>(_colorKeys);
        AlphaKeys = new ReadOnlyObservableCollection<GradientKeyViewModel>(_alphaKeys);
        _colorFields =
        [
            TimeField(),
            ColorField("R", key => key.R, (key, value) => key with { R = value }),
            ColorField("G", key => key.G, (key, value) => key with { G = value }),
            ColorField("B", key => key.B, (key, value) => key with { B = value }),
        ];
        _alphaFields = [TimeField(), new VectorComponentViewModel("A", () => (float)SelectedAlphaKey.Alpha, SetAlpha, AutomationId + ".A")];
        ResizeKeys();
        PropertyChanged += OnSelfPropertyChanged;
    }

    /// <summary>今の値。</summary>
    public GradientData Gradient => GradientData.FromJson(Field.Value);

    /// <summary>色の点（時間の順）。</summary>
    public ReadOnlyObservableCollection<GradientKeyViewModel> ColorKeys { get; }

    /// <summary>不透明度の点（時間の順）。</summary>
    public ReadOnlyObservableCollection<GradientKeyViewModel> AlphaKeys { get; }

    /// <summary>選んでいる点。無ければ null。</summary>
    public GradientKeyViewModel? Selected =>
        _selectedIndex < 0 ? null : (_selectedIsAlpha ? _alphaKeys : _colorKeys).ElementAtOrDefault(_selectedIndex);

    /// <summary>選んでいる点の数の欄。色の点は時間と R、G、B、不透明度の点は時間と A。値はリニア。</summary>
    public IReadOnlyList<VectorComponentViewModel> Fields => Selected is null ? [] : _selectedIsAlpha ? _alphaFields : _colorFields;

    public IReadOnlyList<GradientMode> Modes { get; } = Enum.GetValues<GradientMode>();

    /// <summary>点の間の混ぜ方。変えると Undo 1 回。</summary>
    public GradientMode Mode
    {
        get => Gradient.Mode;
        set => Write(Gradient with { Mode = value });
    }

    /// <summary>帯の色。時間 0〜1 を 64 等分した 65 個（<c>#AARRGGBB</c>。R、G、B は sRGB）。</summary>
    public IReadOnlyList<string> BandColors
    {
        get
        {
            var gradient = Gradient;
            return
            [
                .. Enumerable.Range(0, BandSegments + 1).Select(index =>
                {
                    var (r, g, b, a) = gradient.Evaluate((double)index / BandSegments);
                    return $"#{ToByte(a):X2}{SrgbHex(r, g, b)}";
                }),
            ];
        }
    }

    /// <summary>点の中心の横の位置。</summary>
    public static double PositionOf(double time, double width) => (KeySize / 2) + (time * (width - KeySize));

    public static double TimeAt(double x, double width) => width <= KeySize ? 0 : Math.Clamp((x - (KeySize / 2)) / (width - KeySize), 0, 1);

    /// <summary>
    /// 左ボタンを押したとき。点の上なら、選んでドラッグを始める。
    /// 帯の上なら点を足して選び、その点のドラッグを始める（上半分は不透明度、下半分は色）。
    /// 足せないとき（上限、同じ時間の点がある）は、何もしない。
    /// </summary>
    public void Press(double x, double y, double width)
    {
        if (y is >= KeySize and < KeySize + BandHeight)
        {
            var isAlpha = y < KeySize + (BandHeight / 2);
            if (_drag is null && WithNewKey(isAlpha, TimeAt(x, width)) is var (added, index))
            {
                Select(isAlpha, index);
                // 足した後の並びを、ドラッグの始めにする。足す前の値は、取りやめたときに戻す先としてドラッグが持つ。
                _dragStart = added;
                _dragStartIndex = index;
                _dragAddedKey = true;
                _drag = BeginDragSession();
                _drag.Update(added.ToJson());
            }
            return;
        }
        var hit = (y < KeySize ? _alphaKeys : _colorKeys)
            .Where(key => Math.Abs(PositionOf(key.Time, width) - x) <= KeySize / 2)
            // 重なった点は、選んである方を先にする。重ねたあとで、また離せるようにするため。
            .OrderByDescending(key => key.IsSelected)
            .ThenBy(key => Math.Abs(PositionOf(key.Time, width) - x))
            .FirstOrDefault();
        if (hit is not null)
        {
            BeginDrag(hit);
        }
    }

    /// <summary>点を、その時間の今の値で足して選ぶ。同じ時間の点があるとき、上限のときは足さず、null を返す。</summary>
    public GradientKeyViewModel? AddKey(bool isAlpha, double time)
    {
        if (WithNewKey(isAlpha, time) is not var (added, index))
        {
            return null;
        }
        Select(isAlpha, index);
        Write(added);
        return Selected;
    }

    /// <summary>選んでいる点を消す。種類ごとに 1 つは残す。</summary>
    public void RemoveSelected()
    {
        var gradient = Gradient;
        if (Selected is null || !IsEnabled || _drag is not null || Times(gradient, _selectedIsAlpha).Count <= 1)
        {
            return;
        }
        var (isAlpha, removed) = (_selectedIsAlpha, _selectedIndex);
        Select(isAlpha, -1);
        Write(isAlpha
            ? gradient with { AlphaKeys = [.. gradient.AlphaKeys.Where((_, index) => index != removed)] }
            : gradient with { ColorKeys = [.. gradient.ColorKeys.Where((_, index) => index != removed)] });
    }

    /// <summary>点を選んで、ドラッグを始める。<see cref="EndDrag"/> までの変更は、Undo 1 回にまとまる。</summary>
    public void BeginDrag(GradientKeyViewModel key)
    {
        if (_drag is not null)
        {
            return;
        }
        key.Select();
        if (IsEnabled)
        {
            _dragStart = Gradient;
            _dragStartIndex = _selectedIndex;
            _dragAddedKey = false;
            _drag = BeginDragSession();
        }
    }

    public void DragTo(double time)
    {
        if (_drag is null)
        {
            return;
        }
        time = GradientData.SnapTime(time);
        if (Selected is { } selected && selected.Time == time)
        {
            return;
        }
        // 始めの並びから計算する。途中の並びから続けると、越えて戻ったときに、同じ時間の点の順が変わる。
        var (moved, index) = Move(_dragStart!, _selectedIsAlpha, _dragStartIndex, time);
        Select(_selectedIsAlpha, index);
        _drag.Update(moved.ToJson());
    }

    public void EndDrag()
    {
        var drag = _drag;
        _drag = null;
        drag?.Commit();
    }

    /// <summary>ドラッグを取りやめて、始めの値に戻す。</summary>
    public void CancelDrag()
    {
        if (_drag is { } drag)
        {
            _drag = null;
            // 足した点は消えるので、選ばない。番号を残すと、同じ番号になった別の点を選んでしまう。
            Select(_selectedIsAlpha, _dragAddedKey ? -1 : _dragStartIndex);
            drag.Cancel();
        }
    }

    internal void Select(bool isAlpha, int index)
    {
        _selectedIsAlpha = isAlpha;
        _selectedIndex = index;
        NotifySelection();
    }

    internal double TimeOf(bool isAlpha, int index) => Times(Gradient, isAlpha).ElementAtOrDefault(index);

    /// <summary>点を塗る色。色の点は sRGB に直した色、不透明度の点は、0 を黒、1 を白とする灰色。</summary>
    internal string FillOf(bool isAlpha, int index)
    {
        if (isAlpha)
        {
            var gray = ToByte(Gradient.AlphaKeys.ElementAtOrDefault(index).Alpha);
            return $"#FF{gray:X2}{gray:X2}{gray:X2}";
        }
        var key = Gradient.ColorKeys.ElementAtOrDefault(index);
        return "#FF" + SrgbHex(key.R, key.G, key.B);
    }

    private GradientColorKey SelectedColorKey => Gradient.ColorKeys.ElementAtOrDefault(_selectedIndex);

    private GradientAlphaKey SelectedAlphaKey => Gradient.AlphaKeys.ElementAtOrDefault(_selectedIndex);

    private static List<double> Times(GradientData gradient, bool isAlpha)
    {
        return [.. isAlpha ? gradient.AlphaKeys.Select(key => key.Time) : gradient.ColorKeys.Select(key => key.Time)];
    }

    // 点を、その時間の今の値で足した並びと、足した点の番号。足せないときは null。
    private (GradientData Gradient, int Index)? WithNewKey(bool isAlpha, double time)
    {
        var gradient = Gradient;
        time = GradientData.SnapTime(time);
        var times = Times(gradient, isAlpha);
        if (!IsEnabled || times.Count >= GradientData.MaxKeys || times.Any(other => GradientData.SnapTime(other) == time))
        {
            return null;
        }
        var (r, g, b, a) = gradient.Evaluate(time);
        var added = isAlpha
            ? gradient with { AlphaKeys = [.. gradient.AlphaKeys.Append(new(time, (float)a)).OrderBy(key => key.Time)] }
            : gradient with { ColorKeys = [.. gradient.ColorKeys.Append(new(time, (float)r, (float)g, (float)b)).OrderBy(key => key.Time)] };
        // どの点の時間とも違うので、前にある点の数が、足した点の番号になる。
        return (added, times.Count(other => other < time));
    }

    private static string SrgbHex(double r, double g, double b)
    {
        return $"{ToByte(GradientData.LinearToSrgb(r)):X2}{ToByte(GradientData.LinearToSrgb(g)):X2}{ToByte(GradientData.LinearToSrgb(b)):X2}";
    }

    private static int ToByte(double value) => (int)Math.Round(Math.Clamp(value, 0, 1) * 255, MidpointRounding.AwayFromZero);

    private static (GradientData Gradient, int Index) Move(GradientData gradient, bool isAlpha, int index, double time)
    {
        if (isAlpha)
        {
            var (alphaKeys, alphaIndex) = Reorder(gradient.AlphaKeys, index, gradient.AlphaKeys[index] with { Time = time }, key => key.Time);
            return (gradient with { AlphaKeys = alphaKeys }, alphaIndex);
        }
        var (colorKeys, colorIndex) = Reorder(gradient.ColorKeys, index, gradient.ColorKeys[index] with { Time = time }, key => key.Time);
        return (gradient with { ColorKeys = colorKeys }, colorIndex);
    }

    private static (T[] Keys, int Index) Reorder<T>(IReadOnlyList<T> keys, int index, T moved, Func<T, double> time)
    {
        var next = keys.ToArray();
        next[index] = moved;
        // OrderBy は、同じ時間の点の順を保つ。
        var order = Enumerable.Range(0, next.Length).OrderBy(position => time(next[position])).ToArray();
        return ([.. order.Select(position => next[position])], Array.IndexOf(order, index));
    }

    private VectorComponentViewModel TimeField()
    {
        return new VectorComponentViewModel("Time", () => (float)(Selected?.Time ?? 0), SetTime, AutomationId + ".Time");
    }

    private VectorComponentViewModel ColorField(string label, Func<GradientColorKey, double> read, Func<GradientColorKey, double, GradientColorKey> change)
    {
        return new VectorComponentViewModel(label, () => (float)read(SelectedColorKey), value =>
        {
            if (Selected is { IsAlpha: false } && float.IsFinite(value))
            {
                var gradient = Gradient;
                var keys = gradient.ColorKeys.ToArray();
                keys[_selectedIndex] = change(keys[_selectedIndex], Math.Clamp(value, 0f, 1f));
                Write(gradient with { ColorKeys = keys });
            }
        }, $"{AutomationId}.{label}");
    }

    private void SetAlpha(float value)
    {
        if (Selected is { IsAlpha: true } && float.IsFinite(value))
        {
            var gradient = Gradient;
            var keys = gradient.AlphaKeys.ToArray();
            keys[_selectedIndex] = keys[_selectedIndex] with { Alpha = Math.Clamp(value, 0f, 1f) };
            Write(gradient with { AlphaKeys = keys });
        }
    }

    private void SetTime(float value)
    {
        if (Selected is not null && IsEnabled && float.IsFinite(value))
        {
            var (moved, index) = Move(Gradient, _selectedIsAlpha, _selectedIndex, GradientData.SnapTime(value));
            Select(_selectedIsAlpha, index);
            Write(moved);
        }
    }

    private void Write(GradientData gradient)
    {
        CommitValue(gradient.ToJson());
    }

    // 点の ViewModel は番号で決まる。画面のボタンを使い回せるように、増えた分と減った分だけを変える。
    private void ResizeKeys()
    {
        var gradient = Gradient;
        Resize(_colorKeys, false, gradient.ColorKeys.Count);
        Resize(_alphaKeys, true, gradient.AlphaKeys.Count);
    }

    private void Resize(ObservableCollection<GradientKeyViewModel> keys, bool isAlpha, int count)
    {
        while (keys.Count > count)
        {
            keys.RemoveAt(keys.Count - 1);
        }
        while (keys.Count < count)
        {
            keys.Add(new GradientKeyViewModel(this, isAlpha, keys.Count));
        }
    }

    private void NotifySelection()
    {
        foreach (var key in _colorKeys.Concat(_alphaKeys))
        {
            key.NotifyChanged();
        }
        OnPropertyChanged(nameof(Selected));
        OnPropertyChanged(nameof(Fields));
        foreach (var field in Fields)
        {
            field.NotifyChanged();
        }
    }

    private void OnSelfPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName != nameof(FieldViewModel.Value))
        {
            return;
        }
        ResizeKeys();
        if (Selected is null)
        {
            _selectedIndex = -1;
        }
        OnPropertyChanged(nameof(BandColors));
        OnPropertyChanged(nameof(Mode));
        NotifySelection();
    }
}

/// <summary>色の変化の点 1 つ（色か不透明度）。</summary>
public sealed class GradientKeyViewModel : ObservableObject
{
    private readonly GradientEditorViewModel _owner;
    private readonly int _index;

    internal GradientKeyViewModel(GradientEditorViewModel owner, bool isAlpha, int index)
    {
        _owner = owner;
        _index = index;
        IsAlpha = isAlpha;
        AutomationId = $"{owner.AutomationId}.{(isAlpha ? "Alpha" : "Color")}{index}";
    }

    public bool IsAlpha { get; }

    public string AutomationId { get; }

    public double Time => _owner.TimeOf(IsAlpha, _index);

    public string Fill => _owner.FillOf(IsAlpha, _index);

    public bool IsSelected => ReferenceEquals(_owner.Selected, this);

    public void Select()
    {
        _owner.Select(IsAlpha, _index);
    }

    internal void NotifyChanged()
    {
        OnPropertyChanged(string.Empty);
    }
}
