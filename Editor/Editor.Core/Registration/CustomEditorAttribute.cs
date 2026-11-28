namespace SDEngine.Editor.Core.Registration;

/// <summary>
/// コンポーネントの表示を作る ViewModel に付ける（Inspector が使う）。
/// コンポーネントの C# のクラスは作らないので、型は名前（<c>"Transform"</c> など）で指す。
/// </summary>
[AttributeUsage(AttributeTargets.Class, AllowMultiple = true, Inherited = false)]
public sealed class CustomEditorAttribute : Attribute
{
    public CustomEditorAttribute(string componentType)
    {
        ComponentType = componentType;
    }

    /// <summary>コンポーネントの型の名前（型情報の名前）。</summary>
    public string ComponentType { get; }
}
