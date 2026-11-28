using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Platform;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントのヘッダの操作（有効チェック、Reset、Remove、ヘルプ）が使うもの。
/// 操作は <see cref="Undo"/> のコマンドとして <see cref="Scene"/> を変える。ブラウザが無いとき（null）はヘルプを無効にする。
/// </summary>
/// <param name="Schema">型情報の全体。手書きの Inspector が、ほかの型（Volume のオーバーライド）の型情報を引くときに使う。無くてもよい。</param>
/// <param name="Profiles">開いている Volume Profile の置き場（FR-INS-06）。無いとき、Volume は型情報からの自動表示になる。</param>
/// <param name="OpenAsset">アセット参照の欄から、アセット（Material）を Inspector で開く窓口（FR-INS-08。S-09）。引数はプロジェクトの根からのパス。無いとき、欄の「開く」は使えない。</param>
/// <param name="OpenVrmMaterial">VRM のマテリアル（サブアセット）を MToon の Inspector で開く窓口（FR-TOON-07）。引数は VRM のパスとマテリアルの番号。</param>
/// <param name="PlayValues">再生中にランタイムが返した値（FR-TOD-02）。あれば、欄はデータの値より先にこの値を表示する。無くてもよい。</param>
/// <param name="Assets">アセット参照の欄が、名前と選択リストを引く窓口（FR-INS-07）。無いとき、欄は名前を引けず、選択リストは None だけになる。</param>
public sealed record ComponentEditContext(
    SceneDocument Scene, EntityId Entity, UndoStack Undo, IExternalBrowser? Browser,
    SchemaDocument? Schema = null, VolumeProfileStore? Profiles = null, AssetReferenceCatalog? Assets = null,
    Action<string>? OpenAsset = null, Action<string, int>? OpenVrmMaterial = null, PlayValueStore? PlayValues = null);
