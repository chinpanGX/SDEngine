namespace SDEngine.Editor.Core.Inspector.Rows;

/// <summary>
/// Rect Transform の値を決めている部品の名前を出す行（<c>Driven by Vertical Layout Group</c> の形）。
/// 決めている部品が無いあいだは、隠す。行は作り直さない（入力の途中の欄を、作り直さないため）。
/// </summary>
public sealed class UiDrivenRowViewModel : InspectorRowViewModel
{
    private string _text = "";

    internal UiDrivenRowViewModel(string automationId)
    {
        AutomationId = automationId;
    }

    /// <summary>文は 2 つの列にまたがって出すので、左の列の文字は無い。</summary>
    public override string Label => "";

    public override bool IsVisible => _text.Length > 0;

    public string Text => _text;

    public string AutomationId { get; }

    /// <param name="sources">決めている部品の型名。空なら、行を隠す。</param>
    internal void Update(IReadOnlyList<string> sources)
    {
        var text = sources.Count == 0 ? "" : "Driven by " + string.Join(", ", sources.Select(DisplayNames.Nicify));
        if (text == _text)
        {
            return;
        }
        _text = text;
        OnPropertyChanged(nameof(Text));
        OnPropertyChanged(nameof(IsVisible));
    }
}
