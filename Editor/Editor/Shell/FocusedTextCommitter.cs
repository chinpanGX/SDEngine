using System.Windows;
using System.Windows.Controls;
using System.Windows.Data;
using System.Windows.Input;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Shell;

/// <summary>
/// フォーカスのある <see cref="TextBox"/> の入力中の文字を、結び付け（Binding）の <c>UpdateSource()</c> で確定する。
/// Enter の確定と同じ道なので、読めない文字の扱いと、値が同じときに何も積まないことも、Enter と同じになる。
/// Undo の前と、保存の前（Save、Save As、終了時の保存確認）に呼ぶ。
/// WPF の <c>TextBox</c> の自分の取り消しは切ってある（<c>IsUndoEnabled="False"</c>）ので、Undo の前にこれで確定し、
/// 確定が 1 つのコマンドとして積まれてから、エディタの Undo を呼ぶ。
/// Scene View の子ウィンドウ（別プロセスの窓）をクリックしたあとは、窓がフォーカスを失い、キーボードフォーカスは無くなるが、
/// 論理フォーカス（<see cref="FocusManager"/>）は <c>TextBox</c> に残り、<c>LostFocus</c> も起きない。そのため、論理フォーカスも調べる。
/// </summary>
public sealed class FocusedTextCommitter : IPendingInputCommitter
{
    private readonly bool _beforeUndo;

    /// <param name="beforeUndo">
    /// Undo と Redo の前の確定に使うなら true。知らせ（<see cref="CommitRequestedEvent"/>）に載せて、
    /// 履歴に入らない操作（ファイルのリネームなど）の欄が、確定せずに取りやめられるようにする。
    /// </param>
    public FocusedTextCommitter(bool beforeUndo = false)
    {
        _beforeUndo = beforeUndo;
    }

    /// <summary>
    /// 確定の前に、フォーカスのある <see cref="TextBox"/> から親へ上がる知らせ。結び付けの更新だけでは確定しない欄
    /// （名前の変更のように、Enter で別の処理を呼ぶ欄）を持つ画面が、これを受けて Enter と同じ処理を呼ぶ。
    /// 引数は <see cref="CommitRequestedEventArgs"/>。
    /// </summary>
    public static readonly RoutedEvent CommitRequestedEvent = EventManager.RegisterRoutedEvent(
        "CommitRequested", RoutingStrategy.Bubble, typeof(RoutedEventHandler), typeof(FocusedTextCommitter));

    public void Commit()
    {
        foreach (var textBox in FocusedTextBoxes())
        {
            var binding = BindingOperations.GetBindingExpression(textBox, TextBox.TextProperty);
            if (binding is null)
            {
                // 結び付けの無い欄は、LostFocus のハンドラで確定している。フォーカスは動かさずに、そのハンドラだけを呼ぶ。
                textBox.RaiseEvent(new RoutedEventArgs(UIElement.LostFocusEvent, textBox));
            }
            else if (binding.IsDirty)
            {
                // 打っていない欄は書き戻さない。欄の文字は丸めて出しているので、書き戻すと値が変わる。
                binding.UpdateSource();
            }
            textBox.RaiseEvent(new CommitRequestedEventArgs(CommitRequestedEvent, textBox, _beforeUndo));
        }
    }

    /// <summary>キーボードフォーカス、または、どれかの窓の論理フォーカスにある <see cref="TextBox"/>。</summary>
    internal static IReadOnlyList<TextBox> FocusedTextBoxes()
    {
        var found = new List<TextBox>();
        if (Keyboard.FocusedElement is TextBox keyboardFocused)
        {
            found.Add(keyboardFocused);
        }
        // Application.Windows は、アプリケーションを作ったスレッドでしか読めない。全部の窓から、このスレッドの窓だけを見る。
        foreach (PresentationSource source in PresentationSource.CurrentSources)
        {
            if (source.CheckAccess() && source.RootVisual is { } root && LogicalFocus(root) is TextBox logicalFocused && !found.Contains(logicalFocused))
            {
                found.Add(logicalFocused);
            }
        }
        return found;
    }

    /// <summary>
    /// すべての窓の論理フォーカスを外す（<c>Keyboard.ClearFocus()</c> は、キーボードフォーカスが無いと、論理フォーカスを外さない）。
    /// </summary>
    internal static void ClearLogicalFocus()
    {
        if (Application.Current is not { } application)
        {
            return;
        }
        foreach (Window window in application.Windows)
        {
            FocusManager.SetFocusedElement(window, null);
        }
    }

    /// <summary>窓の論理フォーカスにある要素。入れ子のフォーカスのまとまり（FocusScope）は、中までたどる。</summary>
    private static IInputElement? LogicalFocus(DependencyObject root)
    {
        var current = FocusManager.GetFocusedElement(root);
        while (current is DependencyObject scope && FocusManager.GetIsFocusScope(scope))
        {
            var next = FocusManager.GetFocusedElement(scope);
            if (next is null || ReferenceEquals(next, current))
            {
                break;
            }
            current = next;
        }
        return current;
    }
}

/// <summary><see cref="FocusedTextCommitter.CommitRequestedEvent"/> の引数。</summary>
public sealed class CommitRequestedEventArgs(RoutedEvent routedEvent, object source, bool beforeUndo) : RoutedEventArgs(routedEvent, source)
{
    /// <summary>Undo か Redo の前の確定。ここで確定した操作が履歴に入らないなら、確定すると戻せなくなる。</summary>
    public bool BeforeUndo { get; } = beforeUndo;
}
