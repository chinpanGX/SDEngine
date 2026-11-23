using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Tests.Fakes;

/// <summary>ファイル監視の偽物。テストが <see cref="Raise(FileChange[])"/> で、変更の束を届ける。</summary>
public sealed class FakeFileChangeSource : IFileChangeSource
{
    public event Action<IReadOnlyList<FileChange>>? Changed;

    public void Raise(params FileChange[] changes)
    {
        Changed?.Invoke(changes);
    }

    public void Dispose()
    {
    }
}
