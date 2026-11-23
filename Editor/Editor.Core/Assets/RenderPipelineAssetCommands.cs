using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Assets;

/// <summary>
/// Render Pipeline Asset の編集の Undo のコマンド（FR-EDT-08、FR-INS-09）。1 回の変更が Undo 1 回。
/// <see cref="RenderPipelineAssetDocument"/> のメモリ上の値だけを変える（ファイルへは Save のとき）。
/// </summary>
public static class RenderPipelineAssetCommands
{
    /// <summary>値の一部を変える。<paramref name="change"/> は、今の値から新しい値を作る（<c>values =&gt; values with { Hdr = false }</c>）。</summary>
    public static IUndoableCommand Set(
        RenderPipelineAssetDocument document, string name, Func<RenderPipelineAssetValues, RenderPipelineAssetValues> change)
    {
        return new SetValuesCommand(document, name, change);
    }

    private sealed class SetValuesCommand(
        RenderPipelineAssetDocument document, string name, Func<RenderPipelineAssetValues, RenderPipelineAssetValues> change)
        : IUndoableCommand
    {
        private RenderPipelineAssetValues? _before;
        private RenderPipelineAssetValues? _after;

        public string Name => name;

        public void Do()
        {
            _before ??= document.Values;
            _after ??= change(_before);
            document.Apply(_after, 1);
        }

        public void Undo()
        {
            document.Apply(_before!, -1);
        }
    }
}
