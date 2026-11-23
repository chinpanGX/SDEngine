using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Layout;

// 中身がまだ無いパネルの ViewModel（FR-EDT-04 の入れ物。Scene は FR-SV-01 の SceneViewViewModel に替えた）。属性で自己登録される（FR-EDT-11）。
// 中身を作る要件（FR-HIE、FR-PRJ、FR-GV など）が、それぞれの ViewModel に置き換える。

[EditorPanel(PanelIds.Game, "Game")]
public sealed class GamePanelViewModel;
