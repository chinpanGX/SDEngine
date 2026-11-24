using System.Xml.Linq;
using SDEngine.Editor.Core.Layout;

namespace SDEngine.Editor.UiTests.Layout;

/// <summary>往復のテストに使う、既定でない配置のレイアウト。</summary>
internal static class TestLayouts
{
    public static string WithAutoHideAndFloatingPanels()
    {
        var root = XElement.Parse(InspectorOnTheLeft);
        var anchorables = root.Descendants("LayoutAnchorable").ToDictionary(
            panel => (string)panel.Attribute("ContentId")!);
        var console = anchorables[PanelIds.Console];
        var debugger = anchorables[PanelIds.RenderingDebugger];
        const string paneId = "BottomPane";
        console.Parent!.SetAttributeValue("Id", paneId);
        console.Remove();
        debugger.Remove();
        root.Element("BottomSide")!.Add(new XElement("LayoutAnchorGroup",
            new XAttribute("PreviousContainerId", paneId), console));
        debugger.SetAttributeValue("PreviousContainerId", paneId);
        debugger.SetAttributeValue("PreviousContainerIndex", 2);
        root.Element("FloatingWindows")!.Add(new XElement("LayoutAnchorableFloatingWindow",
            new XElement("LayoutAnchorablePaneGroup",
                new XElement("LayoutAnchorablePane",
                    new XAttribute("FloatingWidth", 420), new XAttribute("FloatingHeight", 240), debugger))));
        return root.ToString();
    }

    /// <summary>
    /// 既定（S-01）から Inspector を左端へ移した配置。左に Inspector と Hierarchy、中央に Scene / Game、
    /// その下に Project / Console / Rendering Debugger。右には何も置かない。
    /// </summary>
    public const string InspectorOnTheLeft = """
        <?xml version="1.0" encoding="utf-8"?>
        <LayoutRoot>
          <RootPanel Orientation="Horizontal">
            <LayoutAnchorablePane DockWidth="307">
              <LayoutAnchorable Title="Inspector" ContentId="Inspector" CanClose="False" />
            </LayoutAnchorablePane>
            <LayoutPanel Orientation="Vertical" DockWidth="1*">
              <LayoutPanel Orientation="Horizontal" DockHeight="1*">
                <LayoutAnchorablePane DockWidth="294">
                  <LayoutAnchorable Title="Hierarchy" ContentId="Hierarchy" CanClose="False" />
                </LayoutAnchorablePane>
                <LayoutDocumentPane DockWidth="1*">
                  <LayoutDocument Title="Scene" ContentId="Scene" CanClose="False" />
                  <LayoutDocument Title="Game" ContentId="Game" CanClose="False" />
                </LayoutDocumentPane>
              </LayoutPanel>
              <LayoutAnchorablePane DockHeight="151">
                <LayoutAnchorable Title="Project" ContentId="Project" CanClose="False" />
                <LayoutAnchorable Title="Console" ContentId="Console" CanClose="False" />
                <LayoutAnchorable Title="Rendering Debugger" ContentId="RenderingDebugger" CanClose="False" />
                <LayoutAnchorable Title="Lighting" ContentId="Lighting" CanClose="False" />
              </LayoutAnchorablePane>
            </LayoutPanel>
          </RootPanel>
          <TopSide />
          <RightSide />
          <LeftSide />
          <BottomSide />
          <FloatingWindows />
          <Hidden />
        </LayoutRoot>
        """;

    /// <summary>知らないパネル（ContentId が PanelIds に無い）を含むレイアウト。</summary>
    public const string WithAnUnknownPanel = """
        <?xml version="1.0" encoding="utf-8"?>
        <LayoutRoot>
          <RootPanel Orientation="Horizontal">
            <LayoutAnchorablePane DockWidth="400">
              <LayoutAnchorable Title="Hierarchy" ContentId="Hierarchy" />
              <LayoutAnchorable Title="Plugin" ContentId="SomePluginPanel" />
            </LayoutAnchorablePane>
            <LayoutDocumentPane DockWidth="1*">
              <LayoutDocument Title="Scene" ContentId="Scene" />
            </LayoutDocumentPane>
          </RootPanel>
          <TopSide />
          <RightSide />
          <LeftSide />
          <BottomSide />
          <FloatingWindows />
          <Hidden />
        </LayoutRoot>
        """;
}
