using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Layout;

// 中身がまだ無いパネルの ViewModel（FR-EDT-04 の 7 つの入れ物）。属性で自己登録される（FR-EDT-11）。
// 中身を作る要件（FR-HIE、FR-INS、FR-PRJ、FR-EDT-12、FR-GV、FR-DBG-01 など）が、それぞれの ViewModel に置き換える。

[EditorPanel(PanelIds.Hierarchy, "Hierarchy")]
public sealed class HierarchyPanelViewModel;

[EditorPanel(PanelIds.Scene, "Scene")]
public sealed class ScenePanelViewModel;

[EditorPanel(PanelIds.Game, "Game")]
public sealed class GamePanelViewModel;

[EditorPanel(PanelIds.Inspector, "Inspector")]
public sealed class InspectorPanelViewModel;

[EditorPanel(PanelIds.Project, "Project")]
public sealed class ProjectPanelViewModel;

[EditorPanel(PanelIds.Console, "Console")]
public sealed class ConsolePanelViewModel;

[EditorPanel(PanelIds.RenderingDebugger, "Rendering Debugger")]
public sealed class RenderingDebuggerPanelViewModel;
