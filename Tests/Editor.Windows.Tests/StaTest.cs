using System.Runtime.ExceptionServices;
using System.Threading;
using Xunit;

// WPF は、テーマの辞書（BAML を後から読む）をプロセスで 1 つだけ持ち、スレッドをまたいで守らない。
// クラスごとの STA スレッドが並行して部品のテンプレートを読むと、BAML の読み込みが壊れてまれに落ちるので、1 つずつ動かす。
[assembly: CollectionBehavior(DisableTestParallelization = true)]

namespace SDEngine.Editor.Windows.Tests;

internal static class StaTest
{
    public static void Run(Action test)
    {
        // DockingManager をウィンドウなしで生成する場合にも STA が要る。
        Exception? error = null;
        var thread = new Thread(() => error = Record.Exception(test)) { IsBackground = true };
        thread.SetApartmentState(ApartmentState.STA);
        thread.Start();
        Assert.True(thread.Join(TimeSpan.FromSeconds(30)), "STA のテストが終了しなかった");
        if (error is not null)
        {
            ExceptionDispatchInfo.Throw(error);
        }
    }
}
