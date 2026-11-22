# FR-EDT-01 エディタとランタイムのプロセス分離

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.1 節（D-EDT-04、D-EDT-05）、3.2 節（Q-EDT-02、Q-EDT-03、Q-EDT-13）、3.4 節「メッセージの形式（N-21-01）」「プロトコルの版の互換性（X-20）」、規約から作った。型情報と生成の仕組み（FR-EDT-02）のすぐあとに通す。メッセージの一覧の初版は notes C §3（N-21-01 で採用。[C_two_process_design](../../notes/C_two_process_design.md)）。

### 受け入れ条件（仕様書のまま）

1. メッセージの往復を C# と C++ の単体テストで確かめる。

### 作るファイルとクラス

C++ の通信のコード（フレーム、エンベロープ、メッセージ、TCP とネットワークのスレッド）は、静的ライブラリ `Runtime/EditorLink/`（FR-EDT-02 で作る）に置く。Runtime.exe は `main` と組み立てだけにする（D-ENG-52）。

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| EditorLink | `Runtime/EditorLink/Protocol/FrameCodec.h/.cpp` | `SDEngine::EditorLink::FrameWriter`、`FrameReader` | フレーム = uint32（リトルエンディアン）の本文のバイト数 N + UTF-8（BOM なし）の JSON。N = 0 は不正、N の上限は暫定値（案）16 MiB で、超えたら接続を閉じる（N-21-01）。`FrameReader::Feed(std::span<const uint8_t>)` は届いた分だけ受け、そろったフレームを返す（1 回の受信で全部届く前提にしない） |
| EditorLink | `Runtime/EditorLink/Protocol/Envelope.h/.cpp` | `SDEngine::EditorLink::Envelope`、`MessageKind` | `kind`（`cmd` / `qry` / `rsp` / `evt`）、`type`、`body`。ドキュメントの命令だけが `epoch` と `seq`、問い合わせと応答は `corr`、応答は `ok` と `error`（N-21-01）。未知のフィールドは無視する |
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h/.cpp` | 接続のメッセージ（`Hello`、`HelloAck`、`HelloReject`、`Heartbeat`、`Bye`、`Shutdown`） | `SDENGINE_MESSAGE`（FR-EDT-02）で登録する最初のメッセージ。本文の項目は notes C §3.2。ハッシュの比較は FR-EDT-16、心拍の判定は FR-EDT-15 で使う |
| EditorLink | `Runtime/EditorLink/Net/TcpConnection.h/.cpp` | `SDEngine::EditorLink::TcpConnection` | ランタイムがエディタにつなぐ側（Q-EDT-13）。Winsock、`TCP_NODELAY`（N-21-01）。受信と送信は `SDEngine::StartThread`（D-ENG-38）で作るネットワークスレッドで行い、受けたメッセージは受信キュー（暫定値（案）32 MiB）にためる。メインスレッドはフレームの先頭で取り出す（Q-EDT-03）。送信待ちの上限は暫定値（案）1 万件・64 MiB |
| EditorLink | `Runtime/EditorLink/EditorSession.h/.cpp` | `SDEngine::EditorLink::EditorSession` | 接続と受信キューを持ち、フレームの先頭で受けたメッセージを処理する入口。起動の順序（`Hello` から全体送りまで）は FR-EDT-13 で足す |
| Runtime.exe | `Runtime/Runtime/main.cpp`（変える） | `--editor 127.0.0.1:<port>` | 引数を受けたら `EditorSession` を作って接続する。組み立てだけで、通信のコードは置かない（D-ENG-52） |
| Editor.Core | `Protocol/FrameCodec.cs`、`Protocol/Envelope.cs` | `FrameReader`、`FrameWriter`、`Envelope` | C++ と同じ形式。`System.Text.Json` で読み書きする |
| Editor.Core | `Protocol/RuntimeListener.cs` | `RuntimeListener` | エディタが 127.0.0.1 で待ち受ける（Q-EDT-13）。接続は 1 本で、2 本目の接続は `HelloReject` を送らずに閉じる（D-EDT-16）。通信専用スレッドで送受信し、受けたメッセージは `SynchronizationContext` で UI スレッドに戻す（Q-EDT-03。`Editor.Core` は WPF の `Dispatcher` を直接使わない） |
| Editor.Core | `Protocol/Generated/*.g.cs` | 生成したメッセージの型 | FR-EDT-02 の `Tools/ProtocolGen/` が書く（D-ENG-52） |
| テスト用データ | `Tests/Data/Protocol/messages/*.json`、`floats.json` | C++ と C# で共有する見本 | メッセージの種類ごとの見本の JSON と、float の 9 桁の往復の一覧（D-TST-09）。hash64 の一覧（FR-EDT-02、FR-EDT-14）も同じフォルダ |

- メッセージにポインタを入れず、ID と値で書く（D-EDT-04）。
- 名前に `SendMessage`、`PostMessage`、`GetMessage` を使わない（D-ENG-39。`Send`、`Post`、`TryReceive` にする）。
- ネットワークスレッドの一番外側の例外は `StartThread` が捕まえてログに書く。受けた JSON が壊れているときは例外にせず、接続を閉じてログを書く（毎フレームのループの中では投げない）。

### 手順

1. `FrameCodec`（C++ と C#）を作る。区切りのテストを先に書く（下の 1）。
2. `Envelope` と接続のメッセージを作り、`--emit-protocol` と `ProtocolGen` で C# の型を生成する（FR-EDT-02）。
3. 往復のテストを書く（下の 2）。見本の JSON（メッセージごとに 1 つ）を `Tests/Data/Protocol/messages/` に置き、C++ と C# の両方が「読む → 書く → 読む」で同じ値になることと、相手が書いた形を読めることを確かめる。float の 9 桁の往復は `Tests/Data/Protocol/floats.json` で確かめる（N-21-01）。
4. `TcpConnection` と `RuntimeListener` を作り、ループバックの往復のテストを書く（下の 3）。C++ のテストは、テストの中に Winsock の小さな待ち受けを作る。C# のテストは、テストの中の `TcpClient` をランタイムの代わりにする。
5. `EditorSession` を作り、Runtime.exe の `main` に `--editor` を足す。手で Editor.exe とつながることを確かめる（起動の自動化は FR-EDT-13）。

### テストコード

```cpp
// Tests/Runtime.Tests/EditorLink/FrameCodecTests.cpp
TEST_CASE("a frame delivered one byte at a time is decoded once complete")
{
    const std::vector<uint8_t> bytes = SDEngine::EditorLink::FrameWriter::Encode(R"({"kind":"evt","type":"Bye","body":{}})");
    SDEngine::EditorLink::FrameReader reader;
    uint32_t frames = 0;
    for (const auto& [index, byte] : std::views::enumerate(bytes))
    {
        auto result = reader.Feed(std::span<const uint8_t>(bytes).subspan(static_cast<uint32_t>(index), 1));
        REQUIRE(result.has_value());
        frames += static_cast<uint32_t>(result->size());
    }
    CHECK(frames == 1);
}

TEST_CASE("a zero length or an oversized frame is an error")
{
    // N = 0、N = 16 MiB + 1 を Feed すると FrameError が返る。BOM 付きの本文も不正
}

// Tests/Runtime.Tests/EditorLink/MessageRoundTripTests.cpp（受け入れ条件 1）
TEST_CASE("every sample message read from the shared test data is written back to the same JSON")
{
    for (const auto& sample : LoadSharedProtocolSamples())  // Tests/Data/Protocol/messages/ の見本
    {
        CAPTURE(sample.name);
        auto envelope = SDEngine::EditorLink::Envelope::Parse(sample.json);
        REQUIRE(envelope.has_value());
        CHECK(nlohmann::json::parse(envelope->ToJson()) == nlohmann::json::parse(sample.json));
    }
}

// Tests/Runtime.Tests/EditorLink/TcpConnectionTests.cpp
TEST_CASE("TcpConnection sends and receives over loopback with TCP_NODELAY")
{
    // テストの中で 127.0.0.1:0 に待ち受け、TcpConnection でつなぎ、Hello を送って受け、Bye を受け取る
}
```

```csharp
// Tests/Editor.Tests/Protocol/MessageRoundTripTests.cs（受け入れ条件 1）
[Theory]
[MemberData(nameof(SharedSamples))]
public void SampleMessage_RoundTripsToSameJson(string name, string json)
{
    var envelope = Envelope.Parse(json);
    Assert.True(JsonNode.DeepEquals(JsonNode.Parse(json), JsonNode.Parse(envelope.ToJson())), name);
}

[Fact]
public async Task Listener_ReceivesHelloFromLoopbackClient_OnUiContext() { /* TcpClient で Hello を送り、SynchronizationContext に届く */ }
```

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 往復（C++） | `FrameCodecTests`、`MessageRoundTripTests`、`TcpConnectionTests` | doctest の結果（`Build/test-log.txt`） |
| 1. 往復（C#） | `FrameCodecTests`、`MessageRoundTripTests`、`RuntimeListenerTests` | xUnit の結果（`Build/test-log.txt`） |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

- Editor.exe と Runtime.exe が実際につながることは、手で 1 回確かめてログを証拠に残す（統合テストは FR-EDT-13）。

### 実装で確かめること

- `WSAStartup` を呼ぶ場所（`TcpConnection` を最初に作るとき 1 回）と、テストの exe で複数回呼んでも問題ないこと。
- C# の `float` を 9 桁で書いた文字列（`"G9"`、カルチャに依存しない書式）を C++ が読み、ビット列まで一致するか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

- C++ の通信のコードの置き場所: おすすめの `Runtime/Core/Protocol/` ではなく、決定記録に従って静的ライブラリ `Runtime/EditorLink/` に置く（D-ENG-52。project-structure はすでに書き換え済み）。ECS への反映（FR-EDT-03）も EditorLink に置き、Runtime.exe は組み立てだけにする。
- C++ と C# の共有のテスト用データ（見本のメッセージ、float の一覧、hash64 の一覧）は `Tests/Data/Protocol/` に置く（D-TST-09）。
