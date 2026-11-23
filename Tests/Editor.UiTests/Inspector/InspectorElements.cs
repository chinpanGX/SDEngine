using System.Text.RegularExpressions;
using FlaUI.Core.AutomationElements;

namespace SDEngine.Editor.UiTests;

/// <summary>
/// Inspector パネルの要素を、UI 自動化の ID で読む窓口（FR-INS-05）。ID の決まりは <c>Inspector.&lt;コンポーネントの型名&gt;.&lt;フィールド名&gt;</c>:
/// ヘッダは <c>….Header</c>、行のラベルは <c>….&lt;フィールド名&gt;.Label</c>（見出しの行は <c>.Heading</c>）、
/// Transform の軸の欄は <c>Inspector.Transform.localPosition.X</c>（軸のラベルは <c>….X.Label</c>）。
/// 要素は、画面に出ている順（UI 自動化の木の順）で返す。画素は見ない。
/// </summary>
public sealed class InspectorElements
{
    private static readonly TimeSpan WaitTimeout = TimeSpan.FromSeconds(20);

    private readonly AutomationElement _panel;

    private InspectorElements(AutomationElement panel)
    {
        _panel = panel;
    }

    /// <summary>パネルが出て、コンポーネントのヘッダが 1 つ以上出るまで待つ。</summary>
    internal static InspectorElements Open(Window window)
    {
        var deadline = DateTime.UtcNow + WaitTimeout;
        while (DateTime.UtcNow < deadline)
        {
            var panel = window.FindFirstDescendant(cf => cf.ByAutomationId("Panel_Inspector"));
            if (panel is not null)
            {
                var elements = new InspectorElements(panel);
                if (elements.ComponentHeaders().Count > 0)
                {
                    return elements;
                }
            }
            Thread.Sleep(50);
        }
        throw new TimeoutException($"{WaitTimeout.TotalSeconds} 秒以内に Inspector のコンポーネントが出なかった");
    }

    /// <summary>コンポーネントのヘッダの文字（Transform、Light など）。</summary>
    public IReadOnlyList<string> ComponentHeaders()
    {
        return Texts(new Regex(@"^Inspector\.[^.]+\.Header$"));
    }

    /// <summary>コンポーネントの行のラベルと見出しの文字（画面の順）。</summary>
    public IReadOnlyList<string> RowLabels(string componentType)
    {
        return Texts(new Regex($@"^Inspector\.{Regex.Escape(componentType)}\.[^.]+\.(Label|Heading)$"));
    }

    /// <summary>
    /// 行（ラベルが <paramref name="rowLabel"/>）の、軸ラベルの文字（X、Y、Z）。
    /// </summary>
    public IReadOnlyList<string> AxisLabels(string componentType, string rowLabel)
    {
        var label = _panel.FindAllDescendants()
            .FirstOrDefault(element => Matches(element, new Regex($@"^Inspector\.{Regex.Escape(componentType)}\.[^.]+\.Label$")) && element.Name == rowLabel)
            ?? throw new InvalidOperationException($"{componentType} に、ラベルが {rowLabel} の行が無い");
        var fieldId = label.AutomationId[..^".Label".Length];
        return Texts(new Regex($@"^{Regex.Escape(fieldId)}\.[A-Z]\.Label$"));
    }

    /// <summary>UI 自動化の ID の要素が、画面にあるか。</summary>
    public bool Exists(string automationId)
    {
        return _panel.FindFirstDescendant(cf => cf.ByAutomationId(automationId)) is not null;
    }

    /// <summary>UI 自動化の ID の要素が、操作できる状態か（IsEnabled。Volume の、override のチェックが外れた行は false）。</summary>
    public bool IsEnabled(string automationId)
    {
        return Find(automationId).IsEnabled;
    }

    /// <summary>UI 自動化の ID のチェックボックスが、チェックされているか。</summary>
    public bool IsChecked(string automationId)
    {
        return Find(automationId).AsCheckBox().IsChecked == true;
    }

    /// <summary>UI 自動化の ID のチェックボックスを切り替える。</summary>
    public void Toggle(string automationId)
    {
        Find(automationId).AsCheckBox().Toggle();
        WaitUntilIdle();
    }

    /// <summary>UI 自動化の ID のテキストボックス（数値の欄など）。</summary>
    public TextBox TextBox(string automationId)
    {
        return Find(automationId).AsTextBox();
    }

    /// <summary>UI 自動化の ID の要素の名前（ラベルの文字、欄に出ている名前）。</summary>
    public string Text(string automationId)
    {
        return Find(automationId).Name;
    }

    /// <summary>UI 自動化の ID のボタンを押す。</summary>
    public void Invoke(string automationId)
    {
        Find(automationId).AsButton().Invoke();
        WaitUntilIdle();
    }

    private AutomationElement Find(string automationId)
    {
        return _panel.FindFirstDescendant(cf => cf.ByAutomationId(automationId))
            ?? throw new InvalidOperationException($"Inspector に、UI 自動化の ID が {automationId} の要素が無い");
    }

    // 操作のあと、画面の更新（ViewModel の通知による再描画）が落ち着くまで、少し待つ。
    private static void WaitUntilIdle()
    {
        Thread.Sleep(200);
    }

    private List<string> Texts(Regex idPattern)
    {
        return [.. _panel.FindAllDescendants().Where(element => Matches(element, idPattern)).Select(element => element.Name)];
    }

    private static bool Matches(AutomationElement element, Regex idPattern)
    {
        var id = element.Properties.AutomationId.ValueOrDefault;
        return id is not null && idPattern.IsMatch(id);
    }
}
