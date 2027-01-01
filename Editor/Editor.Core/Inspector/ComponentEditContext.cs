using System.Numerics;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Platform;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントのヘッダの操作（有効チェック、Reset、Remove、ヘルプ）が使うもの。
/// 操作は <see cref="Undo"/> のコマンドとして <see cref="Scene"/> を変える。ブラウザが無いとき（null）はヘルプを無効にする。
/// </summary>
/// <param name="Schema">型情報の全体。手書きの Inspector が、ほかの型（Volume のオーバーライド）の型情報を引くときに使う。無くてもよい。</param>
/// <param name="Profiles">開いている Volume Profile の置き場。無いとき、Volume は型情報からの自動表示になる。</param>
/// <param name="OpenAsset">アセット参照の欄から、アセット（Material）を Inspector で開く窓口。引数はプロジェクトの根からのパス。無いとき、欄の「開く」は使えない。</param>
/// <param name="OpenVrmMaterial">VRM のマテリアル（サブアセット）を MToon の Inspector で開く窓口。引数は VRM のパスとマテリアルの番号。</param>
/// <param name="PlayValues">再生中にランタイムが返した値。あれば、欄はデータの値より先にこの値を表示する。無くてもよい。</param>
/// <param name="Prefabs">上書きを元の Prefab に書く、捨てる。無ければ、右クリックメニューの Apply と Revert は押せない。</param>
/// <param name="UiScreenSize">UI を置く画面の大きさ（px）を答える。Rect Transform の編集が、親の四角を求めるのに使う。無ければ、既定の大きさを使う。</param>
/// <param name="Assets">アセット参照の欄が、名前と選択リストを引く窓口。無いとき、欄は名前を引けず、選択リストは None だけになる。</param>
/// <param name="UiDrivenRects">並べる部品が決めた Rect Transform の値。あれば、止めた欄はこの値を表示する。無くてもよい。</param>
/// <param name="Layers">LayerMask の欄が使う Layer の一覧。無いとき、組み込みの 5 つだけになる。</param>
/// <param name="HoldPlayValues">閉じるまで、その型に届いた再生中の値を止める。引数は型名。再生中の値を出さない欄では null。</param>
/// <param name="IsPlayEntity"><paramref name="Scene"/> が実行中の木（再生中だけあるエンティティ）のとき真。</param>
public sealed record ComponentEditContext(
    SceneDocument Scene, EntityId Entity, UndoStack Undo, IExternalBrowser? Browser,
    SchemaDocument? Schema = null, VolumeProfileStore? Profiles = null, AssetReferenceCatalog? Assets = null,
    Action<string>? OpenAsset = null, Action<string, int>? OpenVrmMaterial = null, PlayValueStore? PlayValues = null,
    PrefabApplyRevert? Prefabs = null, Func<Vector2>? UiScreenSize = null, LayerNames? Layers = null,
    UiDrivenRectStore? UiDrivenRects = null, Func<string, IDisposable>? HoldPlayValues = null, bool IsPlayEntity = false)
{
    /// <summary>欄が実行中の値を出しているか。真のとき、変えた成分だけを書く（ほかの成分の実行中の値を、データに入れないため）。</summary>
    internal bool ShowsPlayValues(string typeName)
    {
        return IsPlayEntity || PlayValues?.FindComponent(Entity, typeName) is not null;
    }

    /// <summary>
    /// コンポーネント（<paramref name="fieldName"/> があれば、そのプロパティだけ）の上書きを、元の Prefab に書く（<paramref name="apply"/> が真）か、捨てる。
    /// </summary>
    internal void ChangePrefabOverride(string typeName, string? fieldName, bool apply)
    {
        if (Prefabs is null)
        {
            return;
        }
        if (fieldName is null)
        {
            _ = apply ? Prefabs.ApplyComponent(Entity, typeName) : Prefabs.RevertComponent(Entity, typeName);
        }
        else
        {
            _ = apply ? Prefabs.ApplyProperty(Entity, typeName, fieldName) : Prefabs.RevertProperty(Entity, typeName, fieldName);
        }
    }

    /// <summary>
    /// 複数の道筋（<c>anchoredPosition.x</c> など）の上書きを、1 回の操作で元の Prefab に書くか、捨てる。
    /// 1 つずつ行うと、Undo が道筋の数だけ積まれる。
    /// </summary>
    internal void ChangePrefabOverrides(string typeName, IReadOnlyList<string> fieldNames, bool apply)
    {
        if (Prefabs is null)
        {
            return;
        }
        _ = apply ? Prefabs.ApplyProperties(Entity, typeName, fieldNames) : Prefabs.RevertProperties(Entity, typeName, fieldNames);
    }
}
