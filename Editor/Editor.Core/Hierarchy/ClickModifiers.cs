namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>行をクリックしたときに押していた修飾キー。</summary>
[Flags]
public enum ClickModifiers
{
    None = 0,
    Ctrl = 1,
    Shift = 2,
}