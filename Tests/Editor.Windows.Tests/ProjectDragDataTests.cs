using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;
using System.Windows;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Project;
using Xunit;

namespace SDEngine.Editor.Windows.Tests;

// FR-PRJ-02: Project のドラッグが運ぶ DataObject。ランタイムの Scene View の子ウィンドウは、これを OLE（IDataObject）で読む（ViewDropTarget）。
// WPF の DataObject を、COM の IDataObject として読んで、GUID だけの形式が、UTF-16 の文字列のバイト列そのままで取れることを確かめる。
public class ProjectDragDataTests
{
    private const string Guid = "b4a11e10000000000000000000000001";

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern uint RegisterClipboardFormat(string format);

    private static string ReadHGlobalText(System.Runtime.InteropServices.ComTypes.IDataObject data, string formatName)
    {
        var format = new FORMATETC
        {
            cfFormat = unchecked((short)RegisterClipboardFormat(formatName)),
            dwAspect = DVASPECT.DVASPECT_CONTENT,
            lindex = -1,
            ptd = IntPtr.Zero,
            tymed = TYMED.TYMED_HGLOBAL,
        };
        data.GetData(ref format, out var medium);
        try
        {
            Assert.Equal(TYMED.TYMED_HGLOBAL, medium.tymed);
            var size = (int)GlobalSize(medium.unionmember);
            var pointer = GlobalLock(medium.unionmember);
            try
            {
                var bytes = new byte[size];
                Marshal.Copy(pointer, bytes, 0, size);
                // ランタイムは、ASCII の文字の 2 バイト目が 0 なら UTF-16 として読む。
                Assert.Equal(0, bytes[1]);
                return Encoding.Unicode.GetString(bytes).TrimEnd('\0');
            }
            finally
            {
                _ = GlobalUnlock(medium.unionmember);
            }
        }
        finally
        {
            ReleaseStgMedium(ref medium);
        }
    }

    [DllImport("kernel32.dll")]
    private static extern UIntPtr GlobalSize(IntPtr handle);

    [DllImport("kernel32.dll")]
    private static extern IntPtr GlobalLock(IntPtr handle);

    [DllImport("kernel32.dll")]
    private static extern bool GlobalUnlock(IntPtr handle);

    [DllImport("ole32.dll")]
    private static extern void ReleaseStgMedium(ref STGMEDIUM medium);

    [Fact]
    public void TheGuidFormat_IsReadableThroughOleAsUtf16Text()
    {
        StaTest.Run(() =>
        {
            var asset = new AssetDragData(AssetGuid.Parse(Guid), AssetDragData.MainAssetFileId, AssetTypeResolver.Model);
            var data = ProjectDragData.Create([], asset);

            Assert.Equal(Guid, ReadHGlobalText((System.Runtime.InteropServices.ComTypes.IDataObject)data, AssetDragData.GuidFormat));
        });
    }

    [Fact]
    public void TheAssetFormat_RoundTripsTheAssetDragData()
    {
        StaTest.Run(() =>
        {
            var asset = new AssetDragData(AssetGuid.Parse(Guid), 4300000, AssetTypeResolver.Mesh);
            var data = ProjectDragData.Create([], asset);

            Assert.True(data.GetDataPresent(AssetDragData.DataFormat));
            Assert.True(AssetDragData.TryParse(data.GetData(AssetDragData.DataFormat) as string, out var read));
            Assert.Equal(asset, read);
            Assert.True(data.GetDataPresent(ProjectDragData.MoveFormat));
        });
    }

    [Fact]
    public void WithoutAnAsset_OnlyTheMoveFormatIsCarried()
    {
        StaTest.Run(() =>
        {
            var data = ProjectDragData.Create([], null);

            Assert.True(data.GetDataPresent(ProjectDragData.MoveFormat));
            Assert.False(data.GetDataPresent(AssetDragData.DataFormat));
            Assert.False(data.GetDataPresent(AssetDragData.GuidFormat));
        });
    }
}
