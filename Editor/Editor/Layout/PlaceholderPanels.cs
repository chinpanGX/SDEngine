using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Layout;

// 中身がまだ無いパネルの画面（FR-EDT-04 の入れ物。Scene は FR-SV-01 の SceneViewPanel に替えた）。ViewModel は PanelViewModels.cs。
// 中身を作る要件が、それぞれ置き換える。

[EditorPanelView(typeof(GamePanelViewModel))]
public sealed class GamePanelView() : PlaceholderPanel(PanelIds.Game);
