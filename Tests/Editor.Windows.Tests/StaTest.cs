using System.Runtime.ExceptionServices;
using System.Threading;
using Xunit;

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
