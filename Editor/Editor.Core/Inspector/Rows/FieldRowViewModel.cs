using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector.Fields;

namespace SDEngine.Editor.Core.Inspector.Rows;

/// <summary>
/// 型によらない、フィールド 1 つの行。実装済みの <see cref="FieldViewModel"/>（sealed）を包み、
/// 名前、表示と有効を <see cref="Field"/> から読む。ラベルは型情報の displayName、無ければ <see cref="DisplayNames.Nicify"/> で作る。
/// 型ごとの部品（<see cref="FloatFieldViewModel"/> など）はこのクラスの派生で、値の読み書きは包んだ
/// <see cref="FieldViewModel"/> の <see cref="FieldViewModel.Value"/> と、確定（<see cref="CommitValue"/>）を通す。
/// 型ごとの部品を持たない <c>ftype</c>（quat など）は、このクラスのまま、値の文字を出す。
/// </summary>
public class FieldRowViewModel : InspectorRowViewModel
{
    private bool _isTyping;

    public FieldRowViewModel(FieldViewModel field)
    {
        Field = field;
        Label = field.Schema.Meta.DisplayName is { Length: > 0 } displayName ? displayName : DisplayNames.Nicify(field.Name);
        field.PropertyChanged += OnFieldPropertyChanged;
    }

    public FieldViewModel Field { get; }

    public string Name => Field.Name;

    /// <summary>
    /// UI 自動化の ID（<c>Inspector.&lt;コンポーネントの型名&gt;.&lt;フィールド名&gt;</c>。フィールド名は型情報の名前）。
    /// 行の値を入れる部品に付ける。要素を持つ行は、これに軸の名前を足す（<c>….localPosition.X</c>）。
    /// </summary>
    public virtual string AutomationId => $"Inspector.{Field.Owner.TypeName}.{Name}";

    public override string Label { get; }

    /// <summary>型情報の <c>tooltip</c>。ラベルに出す。無ければ空。</summary>
    public string Tooltip => Field.Schema.Meta.Tooltip;

    public override bool IsVisible => Field.IsVisible;

    public bool IsEnabled => Field.IsEnabled && Field.Owner.CanEdit(Field);

    /// <summary>
    /// 利用者が文字を打っている途中のとき真。真のあいだは、値の変更を知らせない（届いた値で、打ちかけの文字を消さないため）。
    /// 偽に戻すと、今の値を知らせる。
    /// </summary>
    public bool IsTyping
    {
        get => _isTyping;
        set
        {
            if (_isTyping == value)
            {
                return;
            }
            _isTyping = value;
            if (!value)
            {
                NotifyValueChanged();
            }
        }
    }

    public override bool IsPrefabOverridden => Field.Owner.IsPrefabOverride(Name);

    /// <summary>
    /// 値の確定。履歴につないであれば Undo 1 回（<c>SetFieldsCommand</c>）、つないでなければ値だけを書き換える。
    /// 今の値と同じなら何もしない。値の丸めは、呼ぶ側（型ごとの部品）が済ませる。
    /// </summary>
    protected void CommitValue(JsonNode? value)
    {
        Field.Owner.CommitField(Field, value);
        // 書いたら、打っている途中ではない。同じ値で書かれなかったときも、欄を今の値に戻す。
        IsTyping = false;
    }

    /// <summary>スライダーのドラッグ 1 回分を始める（<see cref="FieldDragSession"/>）。</summary>
    internal FieldDragSession BeginDragSession()
    {
        return Field.Owner.BeginFieldDrag(Field);
    }

    /// <summary>
    /// 包んだ <see cref="FieldViewModel"/> の変更の購読を外す。行を作り直して捨てるとき（並びの要素など）に呼ぶ。
    /// 呼ばないと、フィールドが捨てた行を持ち続ける。
    /// </summary>
    internal void Detach()
    {
        Field.PropertyChanged -= OnFieldPropertyChanged;
        OnDetach();
    }

    /// <summary>値は変わらず、編集できるかだけが変わったときに呼ぶ。値を知らせると、入力の途中の文字が消える。</summary>
    internal void NotifyIsEnabledChanged()
    {
        OnPropertyChanged(nameof(IsEnabled));
    }

    /// <summary>派生クラスが足した購読を外す。</summary>
    private protected virtual void OnDetach()
    {
    }

    private void OnFieldPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(FieldViewModel.IsVisible) or nameof(FieldViewModel.IsEnabled) or nameof(FieldViewModel.Value))
        {
            if (e.PropertyName != nameof(FieldViewModel.Value))
            {
                OnPropertyChanged(e.PropertyName);
            }
            else if (!_isTyping)
            {
                NotifyValueChanged();
            }
        }
        else if (e.PropertyName == nameof(FieldViewModel.IsOverridden))
        {
            // Volume のオーバーライドは、override のチェックが外れた行を編集できない（IsEnabled に含まれる）。
            OnPropertyChanged(nameof(IsEnabled));
        }
    }

    private void NotifyValueChanged()
    {
        OnPropertyChanged(nameof(FieldViewModel.Value));
        // 値の変更（編集、Undo、Redo）のたびに、Prefab の上書きの記録も変わりうる。
        OnPropertyChanged(nameof(IsPrefabOverridden));
    }

    protected override void ChangeOverride(bool apply)
    {
        Field.Owner.ChangePrefabOverride(Name, apply);
    }
}
