using System.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// Curve パラメータの編集部品（FR-INS-10）。キーは 0〜1 の正方形の中で、追加、ドラッグ、削除、接線の変更ができる。
/// 値は Profile の中の JsonNode のまま（<see cref="AnimationCurveData"/> は変換の層）。編集はすべて <see cref="FieldViewModel"/> を通り、
/// 追加、削除、接線は Undo 1 回、ドラッグは離したときに 1 回（<see cref="FieldDragSession"/>）。
/// </summary>
public sealed class CurveEditorViewModel : FieldRowViewModel
{
    private const double Epsilon = 1e-6;
    // ドラッグでとなりのキーに近づける下限（float に丸めても time が重ならない大きさ）。
    private const double MinGap = 1e-4;
    private readonly CurveWrapMode? _forcedWrap;
    private FieldDragSession? _drag;
    private int _dragIndex = -1;
    private bool _tangentDrag;
    private int _selectedIndex = -1;

    /// <param name="forcedWrap">前後の繰り返しを固定するとき（Hue vs Hue と Hue vs Sat は Loop）。書くたびにこの値にする。</param>
    internal CurveEditorViewModel(FieldViewModel field, CurveWrapMode? forcedWrap = null) : base(field)
    {
        _forcedWrap = forcedWrap;
        PropertyChanged += OnSelfPropertyChanged;
    }

    /// <summary>いまのカーブ（固定の繰り返しがあれば、それを反映した形）。</summary>
    public AnimationCurveData Curve
    {
        get
        {
            var curve = AnimationCurveData.FromJson(Field.Value);
            return _forcedWrap is { } wrap ? curve with { PreWrapMode = wrap, PostWrapMode = wrap } : curve;
        }
    }

    /// <summary>選んでいるキーの番号（無ければ -1）。接線の取っ手と Delete キーの対象。</summary>
    public int SelectedIndex
    {
        get => _selectedIndex;
        set
        {
            if (_selectedIndex != value)
            {
                _selectedIndex = value;
                OnPropertyChanged();
            }
        }
    }

    /// <summary>キーの数の表示（「2 keys」）。</summary>
    public string Text
    {
        get
        {
            var count = Curve.Keys.Count;
            return count == 1 ? "1 key" : $"{count} keys";
        }
    }

    /// <summary>キーを足す（Undo 1 回）。時間は 0〜1 に収め、同じ時間のキーがあれば足さない。足したキーの番号か、足さなかったときは -1。</summary>
    public int AddKey(double time, double value)
    {
        var curve = Curve;
        time = Clamp01(time);
        if (curve.Keys.Any(key => Math.Abs(key.Time - time) < Epsilon))
        {
            return -1;
        }
        var slope = curve.Keys.Count < 2 ? 0 : (curve.Evaluate(time + 1e-3) - curve.Evaluate(time - 1e-3)) / 2e-3;
        var keys = curve.Keys.Append(new CurveKey(time, Clamp01(value), slope, slope)).OrderBy(key => key.Time).ToList();
        Write(curve with { Keys = keys });
        var added = keys.FindIndex(key => Math.Abs(key.Time - time) < Epsilon);
        SelectedIndex = added;
        return added;
    }

    /// <summary>キーを消す（Undo 1 回）。</summary>
    public void RemoveKey(int index)
    {
        var curve = Curve;
        if (index < 0 || index >= curve.Keys.Count)
        {
            return;
        }
        SelectedIndex = -1;
        Write(curve with { Keys = [.. curve.Keys.Where((_, i) => i != index)] });
    }

    /// <summary>キーの接線を変える（Undo 1 回）。</summary>
    public void SetTangent(int index, double inSlope, double outSlope)
    {
        var curve = Curve;
        if (index < 0 || index >= curve.Keys.Count)
        {
            return;
        }
        var keys = curve.Keys.ToList();
        keys[index] = keys[index] with { InSlope = inSlope, OutSlope = outSlope };
        Write(curve with { Keys = keys });
    }

    /// <summary>キーのドラッグを始める。<see cref="EndDrag"/> までの変更は、Undo 1 回にまとまる。</summary>
    public void BeginDrag(int index)
    {
        if (_drag is not null || index < 0 || index >= Curve.Keys.Count)
        {
            return;
        }
        _drag = BeginDragSession();
        _dragIndex = index;
        _tangentDrag = false;
        SelectedIndex = index;
    }

    /// <summary>選んでいるキーの接線の取っ手のドラッグを始める（<see cref="EndDrag"/> までで Undo 1 回）。選んだキーが無ければ何もしない。</summary>
    public void BeginTangentDrag()
    {
        if (_drag is not null || _selectedIndex < 0 || _selectedIndex >= Curve.Keys.Count)
        {
            return;
        }
        _drag = BeginDragSession();
        _dragIndex = _selectedIndex;
        _tangentDrag = true;
    }

    /// <summary>ドラッグ中の取っ手を画素 (x, y) に動かす。入りと出の傾きは同じにする。</summary>
    public void DragTangentTo(CurveViewTransform transform, double pixelX, double pixelY)
    {
        if (_drag is null || !_tangentDrag)
        {
            return;
        }
        var curve = Curve;
        var key = curve.Keys[_dragIndex];
        var slope = transform.SlopeTo(transform.ToPixelX(key.Time), transform.ToPixelY(key.Value), pixelX, pixelY);
        var keys = curve.Keys.ToList();
        keys[_dragIndex] = key with { InSlope = slope, OutSlope = slope };
        _drag.Update(Normalize(curve with { Keys = keys }).ToJson());
    }

    /// <summary>画素 (x, y) が、選んでいるキーの接線の取っ手（入りか出）に当たるか。</summary>
    public bool HitTestHandle(CurveViewTransform transform, double pixelX, double pixelY)
    {
        var keys = Curve.Keys;
        if (_selectedIndex < 0 || _selectedIndex >= keys.Count)
        {
            return false;
        }
        var key = keys[_selectedIndex];
        var (dx, dy) = transform.HandleOffset(key.OutSlope);
        var x = transform.ToPixelX(key.Time);
        var y = transform.ToPixelY(key.Value);
        return transform.HitsPoint(pixelX, pixelY, x + dx, y + dy) || transform.HitsPoint(pixelX, pixelY, x - dx, y - dy);
    }

    /// <summary>ドラッグ中のキーを動かす。時間は、となりのキーを越えない 0〜1、値は 0〜1。</summary>
    public void DragTo(double time, double value)
    {
        if (_drag is null || _tangentDrag)
        {
            return;
        }
        var curve = Curve;
        var low = _dragIndex > 0 ? curve.Keys[_dragIndex - 1].Time + MinGap : 0;
        var high = _dragIndex < curve.Keys.Count - 1 ? curve.Keys[_dragIndex + 1].Time - MinGap : 1;
        var keys = curve.Keys.ToList();
        // Math.Clamp は low > high で例外になるので、上限を先に当てる。
        keys[_dragIndex] = keys[_dragIndex] with { Time = Math.Max(low, Math.Min(high, time)), Value = Clamp01(value) };
        _drag.Update(Normalize(curve with { Keys = keys }).ToJson());
    }

    public void EndDrag()
    {
        _drag?.Commit();
        _drag = null;
        _tangentDrag = false;
    }

    /// <summary>ドラッグを取りやめて、始めの値に戻す。</summary>
    public void CancelDrag()
    {
        _drag?.Cancel();
        _drag = null;
        _tangentDrag = false;
    }

    /// <summary>画素 (x, y) に当たるキーの番号。無ければ -1。</summary>
    public int HitTest(CurveViewTransform transform, double pixelX, double pixelY)
    {
        var keys = Curve.Keys;
        for (var i = 0; i < keys.Count; i++)
        {
            if (transform.Hits(pixelX, pixelY, keys[i].Time, keys[i].Value))
            {
                return i;
            }
        }
        return -1;
    }

    private void Write(AnimationCurveData curve)
    {
        Field.Owner.CommitField(Field, Normalize(curve).ToJson());
    }

    // ファイルは float で持つ（C++ の Curve が float）ので、保存の往復で変わらないように、ここで float に丸める。
    private AnimationCurveData Normalize(AnimationCurveData curve)
    {
        var wrap = _forcedWrap;
        return new AnimationCurveData(
            [.. curve.Keys.Select(key => new CurveKey(Round(key.Time), Round(key.Value), Round(key.InSlope), Round(key.OutSlope)))],
            wrap ?? curve.PreWrapMode,
            wrap ?? curve.PostWrapMode);
    }

    private static double Round(double value) => double.IsInfinity(value) ? value : (double)(float)value;

    private static double Clamp01(double value) => Math.Clamp(value, 0, 1);

    private void OnSelfPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.Value))
        {
            OnPropertyChanged(nameof(Curve));
            OnPropertyChanged(nameof(Text));
            if (_selectedIndex >= Curve.Keys.Count)
            {
                SelectedIndex = -1;
            }
        }
    }
}
