using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// Volume のオーバーライドのパラメータ 1 行（S-02。「override チェック ｜ ラベル ｜ 値」）。
/// 値の部品（<see cref="ValueRow"/>）は、FR-INS-03 の型ごとの部品（Float、Bool、Enum、Color、Vector など）をそのまま使い、
/// override のチェックと値の読み書きは、実装済みの <see cref="FieldViewModel"/>（<c>HasOverride</c>、<c>IsOverridden</c>）を通す。
/// チェックが外れた行は、ラベルを灰色にして値を編集できなくする（<see cref="IsEnabled"/> が偽）。
/// 編集はすべて Undo のコマンドとして、メモリ上の Profile に入る。
/// </summary>
public sealed class VolumeParameterViewModel : InspectorRowViewModel
{
    private readonly VolumeComponentViewModel _owner;

    internal VolumeParameterViewModel(VolumeComponentViewModel owner, FieldViewModel field, FieldRowViewModel valueRow)
    {
        _owner = owner;
        Field = field;
        ValueRow = valueRow;
        valueRow.PropertyChanged += OnValueRowPropertyChanged;
        field.PropertyChanged += OnFieldPropertyChanged;
    }

    public FieldViewModel Field { get; }

    /// <summary>型情報のフィールド名（<c>highQualityFiltering</c> など）。</summary>
    public string Name => Field.Name;

    /// <summary>値の欄の ViewModel（型ごとの部品。Texture はアセット参照の欄 <see cref="AssetReferenceFieldViewModel"/>、Curve は読み取り専用の <see cref="VolumeReadOnlyFieldViewModel"/>）。</summary>
    public FieldRowViewModel ValueRow { get; }

    public override string Label => ValueRow.Label;

    public override bool IsVisible => ValueRow.IsVisible;

    /// <summary>
    /// override のチェック。切り替えは Undo 1 回。チェックが外れた行の値は編集できない（<see cref="IsEnabled"/>）。
    /// </summary>
    public bool IsOverridden
    {
        get => Field.IsOverridden;
        set => _owner.SetOverride(Name, value);
    }

    /// <summary>値の欄を編集できるか（override のチェックが入っていて、条件付き表示の条件も満たす）。</summary>
    public bool IsEnabled => ValueRow.IsEnabled;

    /// <summary>override のチェックの UI 自動化の ID（<c>Inspector.&lt;オーバーライドの型名&gt;.&lt;フィールド名&gt;.Override</c>）。</summary>
    public string OverrideAutomationId => $"{ValueRow.AutomationId}.Override";

    /// <summary>
    /// 値を確定する（Undo 1 回）。override のチェックが外れた行は、何もしない（画面と同じ）。
    /// Curve は、画面から編集しない（FR-INS-10）ので、テストなどからはここで値を入れる。
    /// 値の形は型情報の ftype のもの（Curve は <c>{keys, preInfinity, postInfinity}</c>、Texture は <c>{guid, fileID}</c> か null。前の形のパスの文字列も受ける）。
    /// </summary>
    /// <exception cref="ArgumentException">値の形が型情報と合わないとき。</exception>
    public void SetValue(JsonNode? value)
    {
        Field.Owner.CommitField(Field, value);
    }

    private void OnValueRowPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(IsEnabled) or nameof(IsVisible))
        {
            OnPropertyChanged(e.PropertyName);
        }
    }

    private void OnFieldPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.IsOverridden))
        {
            OnPropertyChanged(nameof(IsOverridden));
            OnPropertyChanged(nameof(IsEnabled));
        }
    }
}
