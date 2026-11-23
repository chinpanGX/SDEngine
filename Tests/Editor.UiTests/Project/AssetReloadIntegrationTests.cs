using System.IO.Compression;
using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Sync;
using Xunit;

namespace SDEngine.Editor.UiTests.Project;

// FR-PRJ-03 の受け入れ条件 1〜4（L2-i）。書き換えた時刻（ファイルの最終更新時刻）から、反映完了のイベントまでを 10 回測る。
// Profile はエディタが読み直してランタイムへ全体を送り直した完了（SyncApplied の DocumentReload）、テクスチャはランタイムが GPU のリソースを
// 差し替えたときの AssetReloaded、シェーダは FR-RHI-05 の再コンパイルの完了のログ。最大値が 1.0 秒以下で判定し、10 回の値をすべて記録する（測り方は FR-RHI-05 と同じ）。
// テクスチャとシェーダは GPU で描く Runtime.exe を起動する（D-TST-10）。Profile は --null-render のまま。
public sealed class AssetReloadIntegrationTests
{
    private const int Iterations = 10;
    private static readonly TimeSpan s_wait = TimeSpan.FromSeconds(20);
    private static readonly TimeSpan s_limit = TimeSpan.FromSeconds(1.0);

    private sealed class TempProject : IDisposable
    {
        public TempProject()
        {
            Root = Path.Combine(Path.GetTempPath(), "sdengine-reload-" + System.Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(Path.Combine(Root, "Assets"));
        }

        public string Root { get; }

        public string Full(string relative) => Path.Combine(Root, relative.Replace('/', Path.DirectorySeparatorChar));

        public void Dispose()
        {
            try
            {
                Directory.Delete(Root, recursive: true);
            }
            catch (IOException)
            {
            }
            catch (UnauthorizedAccessException)
            {
            }
        }
    }

    // 測った 10 回の値を、すべて記録して、最大値を判定する。中央値も記録する（最大値が不安定なときに、最後の人の確認で決めるため）。
    private static void RecordAndJudge(string name, List<TimeSpan> values)
    {
        Assert.Equal(Iterations, values.Count);
        for (var index = 0; index < values.Count; index++)
        {
            TestLog.Record($"{name} #{index + 1}", values[index]);
        }
        var sorted = values.Order().ToList();
        TestLog.Record($"{name} median", (sorted[Iterations / 2 - 1] + sorted[Iterations / 2]) / 2);
        TestLog.Record($"{name} max", sorted[^1]);
        Assert.True(sorted[^1] <= s_limit, $"{name}: 最大値 {sorted[^1].TotalSeconds:F3} 秒が {s_limit.TotalSeconds:F1} 秒を超えた");
    }

    private static async Task<T> WaitAsync<T>(Task<T> task, string what)
    {
        var finished = await Task.WhenAny(task, Task.Delay(s_wait));
        if (finished != task)
        {
            throw new TimeoutException($"{s_wait.TotalSeconds} 秒以内に起きなかった: {what}");
        }
        return await task;
    }

    private sealed class NoPrompt : IReloadConflictPrompt
    {
        public ReloadChoice Ask(string name, string path) => throw new InvalidOperationException("未保存の編集は無いので、確認は出ないはず");
    }

    // 受け入れ条件 1、2: Profile をそれぞれ 10 回書き換え、最終更新時刻から、ランタイムが適用した完了（全体送りの SyncApplied）までを測る。
    [Fact]
    public async Task ProfileRewrittenExternally_IsReflectedInTheRuntimeWithinOneSecond()
    {
        using var project = new TempProject();
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        const string profilePath = "Assets/Profiles/Sky.volumeprofile";
        Directory.CreateDirectory(project.Full("Assets/Profiles"));
        var initial = new VolumeProfileDocument(schema, project.Full(profilePath));
        VolumeProfileCommands.AddComponent(initial, "DummyOverrideA").Do();
        initial.Save();

        var logs = new LogStore();
        var database = new AssetDatabase(project.Root, logs);
        database.Refresh();
        Assert.True(database.TryGetGuid(profilePath, out var profileGuid));
        var store = new VolumeProfileStore(schema, project.Root, null, database);

        var scene = new SceneDocument();
        var volume = ComponentData.CreateDefault(schema, "Volume");
        volume.Set("profile", JsonValue.Create(profileGuid.ToString()));
        var info = ComponentData.CreateDefault(schema, "EntityInfo");
        info.Set("name", JsonValue.Create("Global Volume"));
        scene.CreateEntity(
            EntityId.Parse("a1a1a1a1a1a1a1a1a1a1a1a1a1a1a104"), null, 0, [info, ComponentData.CreateDefault(schema, "Transform"), volume]);

        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, "--null-render");
        using var session = new SyncSession(manager.Channel, scene, schema, new VolumeProfileSyncSource(store), TimeProvider.System);
        manager.AttachSync(session);
        var applied = new System.Collections.Concurrent.ConcurrentQueue<(SyncReason Reason, DateTime At)>();
        session.SyncApplied += reason => applied.Enqueue((reason, DateTime.UtcNow));

        using var source = new FileSystemChangeSource(project.Full("Assets"));
        using var watcher = new AssetWatcher(database, source);
        store.FileWritten += watcher.Ledger.Record;
        using var reloader = new DocumentReloader(
            store, watcher, new NoPrompt(), _ => session.RequestFullResync(SyncReason.DocumentReload), undo: null, logs);

        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);
        Assert.NotNull(store.FindOpen(profilePath));

        var values = new List<TimeSpan>();
        for (var index = 0; index < Iterations; index++)
        {
            while (applied.TryDequeue(out _))
            {
            }
            var profile = new VolumeProfileDocument(schema, project.Full(profilePath));
            VolumeProfileCommands.AddComponent(profile, "DummyOverrideA").Do();
            // 前の回と中身が違うように、有効チェックを交互に変える。
            VolumeProfileCommands.SetActive(profile, "DummyOverrideA", index % 2 == 1).Do();
            File.WriteAllText(project.Full(profilePath), VolumeProfileSerializer.Write(profile), new UTF8Encoding(false));
            var written = File.GetLastWriteTimeUtc(project.Full(profilePath));

            var deadline = DateTime.UtcNow + s_wait;
            (SyncReason Reason, DateTime At) hit = default;
            while (hit.At == default && DateTime.UtcNow < deadline)
            {
                while (applied.TryDequeue(out var item))
                {
                    if (item.Reason == SyncReason.DocumentReload)
                    {
                        hit = item;
                    }
                }
                await Task.Delay(5);
            }
            Assert.True(hit.At != default, $"{index + 1} 回目: 反映の完了が届かない");
            values.Add(hit.At - written);
        }
        RecordAndJudge("Profile の反映", values);
    }

    // 受け入れ条件 1、2: テクスチャをそれぞれ 10 回書き換え、最終更新時刻から、ランタイムが GPU のリソースを差し替えた AssetReloaded までを測る。
    [GpuDesktopFact]
    public async Task TextureRewrittenExternally_IsReloadedByTheRuntimeWithinOneSecond()
    {
        using var project = new TempProject();
        const string textureGuid = "0123456789abcdef0123456789abcdef";
        const string texturePath = "Assets/Textures/Brick.png";
        Directory.CreateDirectory(project.Full("Assets/Textures"));
        PngWriter.WriteSolid(project.Full(texturePath), 4, 4, 0, 0, 0);
        File.WriteAllText(
            project.Full(texturePath + ".meta"),
            $"fileFormatVersion: 2\nguid: {textureGuid}\nTextureImporter:\n  sRGBTexture: 1\n", new UTF8Encoding(false));

        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, "--project-dir", project.Root);
        using var session = new SyncSession(manager.Channel, new SceneDocument(), schema, null, TimeProvider.System);
        manager.AttachSync(session);
        using var router = new RuntimeEventRouter(session);
        var handler = new AssetReloadedHandler();
        var reloaded = new System.Collections.Concurrent.ConcurrentQueue<AssetReload>();
        handler.Reloaded += reloaded.Enqueue;
        handler.Attach(router);

        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);

        var values = new List<TimeSpan>();
        for (var index = 0; index < Iterations; index++)
        {
            while (reloaded.TryDequeue(out _))
            {
            }
            PngWriter.WriteSolid(project.Full(texturePath), 4, 4, (byte)(20 * (index + 1)), (byte)(10 * index), 0);
            var written = File.GetLastWriteTimeUtc(project.Full(texturePath));

            var deadline = DateTime.UtcNow + s_wait;
            AssetReload? hit = null;
            while (hit is null && DateTime.UtcNow < deadline)
            {
                if (reloaded.TryDequeue(out var item) && item.Guid == textureGuid && item.Kind == "Texture")
                {
                    hit = item;
                }
                else
                {
                    await Task.Delay(5);
                }
            }
            Assert.True(hit is not null, $"{index + 1} 回目: AssetReloaded が届かない");
            values.Add(hit.ReceivedAt.UtcDateTime - written);
        }
        RecordAndJudge("テクスチャの反映", values);
    }

    // 受け入れ条件 4: エディタに接続した Runtime.exe で HLSL を書き換えると、FR-RHI-05 の再コンパイルが動く（完了はログで届く）。
    // エディタはシェーダの変更をランタイムへ送らない（見張るのは Assets/ だけで、ここでは見張る対象のシェーダのフォルダは別の場所）。
    [GpuDesktopFact]
    public async Task ShaderRewrittenWhileConnected_IsRecompiledByTheRuntime()
    {
        using var project = new TempProject();
        var shaderDirectory = Path.Combine(project.Root, "Shaders");
        Directory.CreateDirectory(shaderDirectory);
        foreach (var file in Directory.GetFiles(Path.Combine(BuildOutput.RepositoryRoot, "Runtime", "Shaders")))
        {
            File.Copy(file, Path.Combine(shaderDirectory, Path.GetFileName(file)));
        }

        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(
            RuntimeExe.Path, "--project-dir", project.Root, "--shader-dir", shaderDirectory);
        using var session = new SyncSession(manager.Channel, new SceneDocument(), schema, null, TimeProvider.System);
        manager.AttachSync(session);
        var recompiled = new System.Collections.Concurrent.ConcurrentQueue<DateTime>();
        session.MessageReceived += envelope =>
        {
            if (envelope.Type == LogBatch.MessageType
                && envelope.ReadBody<LogBatch>().Entries.Any(entry => entry.Message.Contains("[ShaderHotReload]", StringComparison.Ordinal)))
            {
                recompiled.Enqueue(DateTime.UtcNow);
            }
        };

        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_wait);

        var path = Path.Combine(shaderDirectory, "Triangle.hlsl");
        var original = File.ReadAllText(path);
        var values = new List<TimeSpan>();
        for (var index = 0; index < Iterations; index++)
        {
            while (recompiled.TryDequeue(out _))
            {
            }
            File.WriteAllText(path, original + $"\n// edited {index}\n", new UTF8Encoding(false));
            var written = File.GetLastWriteTimeUtc(path);

            var deadline = DateTime.UtcNow + s_wait;
            DateTime at = default;
            while (at == default && DateTime.UtcNow < deadline)
            {
                if (!recompiled.TryDequeue(out at))
                {
                    await Task.Delay(5);
                }
            }
            Assert.True(at != default, $"{index + 1} 回目: 再コンパイルの完了が届かない");
            values.Add(at - written);
        }
        RecordAndJudge("シェーダの再コンパイル（接続中）", values);
    }

    // PNG を書く（テスト用。無圧縮の deflate ブロックで足りる）。
    private static class PngWriter
    {
        public static void WriteSolid(string path, int width, int height, byte red, byte green, byte blue)
        {
            using var raw = new MemoryStream();
            for (var y = 0; y < height; y++)
            {
                raw.WriteByte(0);
                for (var x = 0; x < width; x++)
                {
                    raw.Write([red, green, blue, 255]);
                }
            }
            using var compressed = new MemoryStream();
            using (var zlib = new ZLibStream(compressed, CompressionLevel.Optimal, leaveOpen: true))
            {
                zlib.Write(raw.ToArray());
            }

            using var png = new MemoryStream();
            png.Write([0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]);
            var header = new byte[13];
            WriteBigEndian(header, 0, width);
            WriteBigEndian(header, 4, height);
            header[8] = 8;
            header[9] = 6;
            WriteChunk(png, "IHDR", header);
            WriteChunk(png, "IDAT", compressed.ToArray());
            WriteChunk(png, "IEND", []);
            File.WriteAllBytes(path, png.ToArray());
        }

        private static void WriteBigEndian(byte[] buffer, int offset, int value)
        {
            buffer[offset] = (byte)(value >> 24);
            buffer[offset + 1] = (byte)(value >> 16);
            buffer[offset + 2] = (byte)(value >> 8);
            buffer[offset + 3] = (byte)value;
        }

        private static void WriteChunk(Stream stream, string type, byte[] data)
        {
            var length = new byte[4];
            WriteBigEndian(length, 0, data.Length);
            stream.Write(length);
            var body = new byte[4 + data.Length];
            Encoding.ASCII.GetBytes(type, body);
            data.CopyTo(body, 4);
            stream.Write(body);
            var crc = new byte[4];
            WriteBigEndian(crc, 0, unchecked((int)Crc32(body)));
            stream.Write(crc);
        }

        private static uint Crc32(byte[] bytes)
        {
            var crc = 0xFFFFFFFFu;
            foreach (var value in bytes)
            {
                crc ^= value;
                for (var bit = 0; bit < 8; bit++)
                {
                    crc = (crc & 1) != 0 ? (crc >> 1) ^ 0xEDB88320u : crc >> 1;
                }
            }
            return ~crc;
        }
    }
}
