using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Platform;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// コンポーネントのヘッダの操作（有効チェック、Reset、Remove、ヘルプ）が使うもの。
/// 操作は <see cref="Undo"/> のコマンドとして <see cref="Scene"/> を変える。ブラウザが無いとき（null）はヘルプを無効にする。
/// </summary>
public sealed record ComponentEditContext(SceneDocument Scene, EntityId Entity, UndoStack Undo, IExternalBrowser? Browser);
