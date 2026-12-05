using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Inspector.Rows;

/// <summary>
/// Inspector の 2 列の行（左がラベル、右が値）。画面に出す行の並び（<see cref="ComponentInspectorViewModel.Rows"/>）の要素。
/// 型ごとの部品と見出しの行は、型情報からの自動表示で、この型の派生として足す。
/// </summary>
public abstract class InspectorRowViewModel : ObservableObject
{
    /// <summary>左の列の文字。</summary>
    public abstract string Label { get; }

    /// <summary>条件付き表示（<c>visibleIf</c>）で隠れているとき false。</summary>
    public abstract bool IsVisible { get; }

    /// <summary>
    /// Prefab のインスタンスで、元の Prefab から上書きしたプロパティの行か（名前を太字にし、左端に青い線を出す）。
    /// Volume の override のチェック（<c>FieldViewModel.IsOverridden</c>）とは別のもの。
    /// </summary>
    public virtual bool IsPrefabOverridden => false;
}
