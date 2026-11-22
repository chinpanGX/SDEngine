using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Controls;

namespace SDEngine.Editor.Inspector;

/// <summary>
/// Inspector の 1 行（左がラベル、右が値）の入れ物。UI 自動化（FlaUI）に、行の中の要素（ラベル、値の欄）を見せるために、
/// 自動化の窓口（Group）を持つ。窓口の無い要素は、UI 自動化の木に出ないことがある。
/// </summary>
public class InspectorRow : HeaderedContentControl
{
    public InspectorRow()
    {
        Focusable = false;
        IsTabStop = false;
    }

    protected override AutomationPeer OnCreateAutomationPeer()
    {
        return new InspectorRowAutomationPeer(this);
    }

    private sealed class InspectorRowAutomationPeer(InspectorRow owner) : FrameworkElementAutomationPeer(owner)
    {
        protected override AutomationControlType GetAutomationControlTypeCore()
        {
            return AutomationControlType.Group;
        }

        protected override string GetClassNameCore()
        {
            return nameof(InspectorRow);
        }

        protected override bool IsContentElementCore()
        {
            return false;
        }
    }
}

/// <summary>
/// <see cref="InspectorRow"/> の並び。既定の ItemsControl の窓口は、項目ごとの窓口（DataItem）を作り、その中身の一部しか
/// UI 自動化に見せないので、見た目の木のとおりに子を見せる窓口に替える。
/// </summary>
public class InspectorRows : ItemsControl
{
    public InspectorRows()
    {
        Focusable = false;
        IsTabStop = false;
    }

    protected override AutomationPeer OnCreateAutomationPeer()
    {
        return new InspectorRowsAutomationPeer(this);
    }

    private sealed class InspectorRowsAutomationPeer(InspectorRows owner) : FrameworkElementAutomationPeer(owner)
    {
        protected override AutomationControlType GetAutomationControlTypeCore()
        {
            return AutomationControlType.Group;
        }

        protected override string GetClassNameCore()
        {
            return nameof(InspectorRows);
        }
    }
}
