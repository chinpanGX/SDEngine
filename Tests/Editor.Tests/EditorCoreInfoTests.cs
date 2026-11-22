using SDEngine.Editor.Core;
using Xunit;

namespace SDEngine.Editor.Tests;

public class EditorCoreInfoTests
{
    // Editor.Core がリンクできることの確認。機能のテストが入ったら、この土台のテストは消してよい。
    [Fact]
    public void Name_IsEditorCore()
    {
        Assert.Equal("Editor.Core", EditorCoreInfo.Name);
    }
}
