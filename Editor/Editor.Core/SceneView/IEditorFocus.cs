namespace SDEngine.Editor.Core.SceneView;

/// <summary>
/// エディタ（WPF）側のキーボードフォーカスの窓口。Scene View の子ウィンドウ（別プロセスのウィンドウ）がクリックを受けたとき、
/// WPF 側で入力中の欄のフォーカスを外し、入力を確定するために使う（<c>ViewFocus{focused: true}</c>。FR-SV-01、U-13 の (3)）。
/// </summary>
public interface IEditorFocus
{
    /// <summary>WPF 側のフォーカスを外し、入力中の文字を確定する。</summary>
    void ReleaseFocus();
}
