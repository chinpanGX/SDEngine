using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Layout;

// 中身がまだ無いパネルの画面（FR-EDT-04 の 7 つの入れ物）。ViewModel は PanelViewModels.cs。
// 中身を作る要件が、それぞれ置き換える。

[EditorPanelView(typeof(HierarchyPanelViewModel))]
public sealed class HierarchyPanelView() : PlaceholderPanel(PanelIds.Hierarchy);

[EditorPanelView(typeof(ScenePanelViewModel))]
public sealed class ScenePanelView() : PlaceholderPanel(PanelIds.Scene);

[EditorPanelView(typeof(GamePanelViewModel))]
public sealed class GamePanelView() : PlaceholderPanel(PanelIds.Game);

[EditorPanelView(typeof(InspectorPanelViewModel))]
public sealed class InspectorPanelView() : PlaceholderPanel(PanelIds.Inspector);

[EditorPanelView(typeof(ProjectPanelViewModel))]
public sealed class ProjectPanelView() : PlaceholderPanel(PanelIds.Project);

[EditorPanelView(typeof(ConsolePanelViewModel))]
public sealed class ConsolePanelView() : PlaceholderPanel(PanelIds.Console);

[EditorPanelView(typeof(RenderingDebuggerPanelViewModel))]
public sealed class RenderingDebuggerPanelView() : PlaceholderPanel(PanelIds.RenderingDebugger);
