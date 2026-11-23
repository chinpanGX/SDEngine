using SDEngine.Editor.Core.SceneView;

namespace SDEngine.Editor.Tests.Fakes;

/// <summary>WPF のフォーカスの偽物。<see cref="ReleaseFocus"/> が呼ばれたときの処理を、テストが渡す。</summary>
public sealed class FakeEditorFocus(Action onRelease) : IEditorFocus
{
    public int ReleaseCount { get; private set; }

    public void ReleaseFocus()
    {
        ReleaseCount++;
        onRelease();
    }
}
