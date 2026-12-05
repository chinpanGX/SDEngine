using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace SDEngine.Editor.Core.Inspector.Rows;

/// <summary>
/// Inspector の 2 列の行（左がラベル、右が値）。画面に出す行の並び（<see cref="ComponentInspectorViewModel.Rows"/>）の要素。
/// 型ごとの部品と見出しの行は、型情報からの自動表示で、この型の派生として足す。
/// </summary>
public abstract class InspectorRowViewModel : ObservableObject
{
    private RelayCommand? _applyOverride;
    private RelayCommand? _revertOverride;

    /// <summary>左の列の文字。</summary>
    public abstract string Label { get; }

    /// <summary>条件付き表示（<c>visibleIf</c>）で隠れているとき false。</summary>
    public abstract bool IsVisible { get; }

    /// <summary>
    /// Prefab のインスタンスで、元の Prefab から上書きしたプロパティの行か（名前を太字にし、左端に青い線を出す）。
    /// Volume の override のチェック（<c>FieldViewModel.IsOverridden</c>）とは別のもの。
    /// </summary>
    public virtual bool IsPrefabOverridden => false;

    /// <summary>右クリックメニューの Apply to Prefab。この行のプロパティの上書きを、元の Prefab に書く。</summary>
    public IRelayCommand ApplyOverrideCommand => _applyOverride ??= new RelayCommand(() => ChangeOverride(true));

    /// <summary>右クリックメニューの Revert。この行のプロパティの上書きを捨てて、元の Prefab の値に戻す。</summary>
    public IRelayCommand RevertOverrideCommand => _revertOverride ??= new RelayCommand(() => ChangeOverride(false));

    /// <summary>この行のプロパティの上書きを、元の Prefab に書く（<paramref name="apply"/> が真）か、捨てる。上書きを持たない行は何もしない。</summary>
    protected virtual void ChangeOverride(bool apply)
    {
    }
}
