using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントの行の並びを、型情報からの自動表示（FR-INS-03）に任せず、自分で作る Inspector（手書きの Inspector）。
/// <see cref="Registration.CustomEditorAttribute"/> でコンポーネントの型の名前に結び付ける。
/// コンストラクタは <c>(ComponentData data, ComponentEditContext? context)</c>。履歴につないでいない（<c>context</c> が
/// null の）ときは、編集をデータに直接書く。
/// </summary>
public interface ICustomComponentEditor : IDisposable
{
    /// <summary>画面に出す行の並び。</summary>
    IReadOnlyList<InspectorRowViewModel> Rows { get; }
}
