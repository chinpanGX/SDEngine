# FR-EDT-16 接続時の版・型情報ハッシュ照合

| 項目 | 内容 |
|---|---|
| まとまり | [03 エディタの土台とVolume](../03_エディタの土台とVolume.md) |
| 仕様書 | [21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) |
| 詳しさ | 詳細（D-PH-13） |

D-PH-12 の形。仕様書の要件と受け入れ条件（[21_通信と同期](../../仕様書/エディタ/21_通信と同期.md) §2）、3.2 節の Q-EDT-11、Q-EDT-16、3.4 節「プロトコルの版の互換性（X-20）」「型情報（N-21-07、X-05、X-08、X-18）」「起動（N-21-08、X-03、X-07）」、§4 の S-15（版が合わないときの表示）、D-EDT-16（`Busy` は作らない。2 本目の接続は `HelloReject` を送らずに閉じる）、D-ENG-52、規約から作った。メッセージの初版は notes C §3.2（N-21-01）。FR-EDT-02 のハッシュと、FR-EDT-01 の接続（`EditorSession`、`RuntimeListener`）の上に作る。

表の順（D-PH-14）では、この要件はランタイム接続の管理（FR-EDT-13）と停止の表示（FR-EDT-15）より前にある。そこで、この要件では照合と、断る・断られたときの両側の動きと、断った理由を知らせるイベントまでを作る。理由をステータスバーに出すのは FR-EDT-13、S-15 の場所に出すのは FR-EDT-15 で、このイベントを受けて行う。

### 受け入れ条件（仕様書のまま）

1. 版が違う相手を断る単体テスト。

あわせて、要件の本文: つないだ直後に、メッセージの版と型情報のハッシュを比べる。完全に一致したときだけつなぐ（小さい版の差も許さない。交渉もしない。X-20）。合わなければつながず、理由を表示する（ビルドし直すよう表示する。Q-EDT-16）。

### 作るファイルとクラス

| ライブラリ | ファイル | クラス・関数 | 中身 |
|---|---|---|---|
| EditorLink | `Runtime/EditorLink/Protocol/Messages.h`（変える） | `Hello`、`HelloAck`、`HelloReject` | `Hello` は `protocolHash`、`schemaHash`、`session`、`pid`、`build`（表示だけ）。`HelloReject` は `code`（`ProtocolMismatch`、`SchemaMismatch`、`BadSession` の 3 つ。`Busy` は作らない。D-EDT-16）と、利用者に見せる説明（notes C §3.2） |
| EditorLink | `Runtime/EditorLink/EditorSession.cpp`（変える） | `BuildHello()`、`GetExitRequest()` | 自分の登録内容から求めたハッシュ（FR-EDT-02 の `WriteProtocolJson` / `WriteSchemaJson` と同じ値）を `Hello` に入れる。`HelloReject` を受けたら、`code` と説明をログに書き、接続を閉じ、0 でない終了コードでの終了を `GetExitRequest()` で `main` に頼む |
| Runtime.exe | `main.cpp`（変える） | — | `EditorSession::GetExitRequest()` が立ったら、後片付けをしてその終了コードで終わる |
| Editor.Core | `Connection/HandshakeValidator.cs` | `HandshakeValidator`、`HandshakeResult` | エディタが読んだ `protocol.json` と `schema.json` のハッシュと、`Hello` のハッシュを比べる。完全一致だけを受ける。`schemaHash` が違うときは、`schema.json` を読み直し、一致すれば続け、合わなければ断る（21 3.4 節「型情報」）。`session` が違えば断る。結果は、受けるか断るかと、`HelloReject` の `code` と、利用者に見せる説明（`Runtime version mismatch. Rebuild Runtime.`。S-15） |
| Editor.Core | `Protocol/RuntimeListener.cs`（足す） | `HandshakeRejected` イベント | 最初に届いた `Hello` を `HandshakeValidator` に渡し、`HelloAck` か `HelloReject` を返す。断ったら接続を閉じ、`HandshakeRejected(code, message)` を出す。2 本目の接続を `HelloReject` を送らずに閉じるのは FR-EDT-01 のまま |

- 比べるのは `protocolHash` と `schemaHash` だけ。`build` は表示だけで比べない（notes C §2.4 の案。比べる対象を増やさない）。

### 手順

1. `HandshakeValidator` を作る。表で回すテストを先に書く（下の 1。受け入れ条件 1）。断る結果に、`code` と利用者に見せる説明が入ることも確かめる。
2. `schema.json` の読み直しを、ファイルを読む部分を差し替えられる形で作り、読み直しで一致したら続けるテストを書く。
3. EditorLink の `Hello` にハッシュを入れる。C++ のテストで、`Hello` のハッシュが `--emit-protocol` の 2 つのファイルに書いた値と同じことを確かめる（下の 2）。`HelloReject` を受けたときに終了を頼むテストも書く。
4. `RuntimeListener` につなぎ、断ったときに `HelloReject` を送って閉じ、`HandshakeRejected` が出るテストを書く（下の 3）。
5. `Tests\RunTests.bat` を回す。

### テストコード

```csharp
// Tests/Editor.Tests/Connection/HandshakeValidatorTests.cs（受け入れ条件 1）
[Theory]
[InlineData("p1", "s1", "p1", "s1", HandshakeResult.Accepted)]
[InlineData("p1", "s1", "p2", "s1", HandshakeResult.ProtocolMismatch)]
[InlineData("p1", "s1", "p1", "s2", HandshakeResult.SchemaMismatch)]   // 読み直しても s1 のまま
public void Hello_IsAcceptedOnlyWhenBothHashesMatchExactly(
    string editorProtocol, string editorSchema, string runtimeProtocol, string runtimeSchema, HandshakeResult expected)
{
    var validator = new HandshakeValidator(
        new FakeSchemaFiles(editorProtocol, editorSchema), expectedSession: "token");
    var hello = new Hello { ProtocolHash = runtimeProtocol, SchemaHash = runtimeSchema, Session = "token" };
    Assert.Equal(expected, validator.Validate(hello));
}

[Fact]
public void SchemaMismatch_IsAccepted_WhenReloadingSchemaJsonMatches()
{
    var files = new FakeSchemaFiles("p1", "s1");
    var validator = new HandshakeValidator(files, expectedSession: "token");
    files.ChangeSchemaOnDisk("s2");                                      // ランタイムを作り直した
    Assert.Equal(HandshakeResult.Accepted, validator.Validate(new Hello { ProtocolHash = "p1", SchemaHash = "s2", Session = "token" }));
}

[Fact]
public void WrongSession_IsRejectedAsBadSession() { }
```

```cpp
// Tests/Runtime.Tests/EditorLink/HelloTests.cpp
TEST_CASE("the hashes in Hello equal the hashes written by --emit-protocol")
{
    const auto hello = SDEngine::EditorLink::BuildHello(TestSession(), TestPid());
    CHECK(hello.protocol_hash == HashWrittenIn(SDEngine::WriteProtocolJson()));
    CHECK(hello.schema_hash == HashWrittenIn(SDEngine::WriteSchemaJson()));
}

TEST_CASE("a HelloReject makes the session log the reason and request a non-zero exit")
{
    // メモリ上の接続で HelloReject{ProtocolMismatch} を渡す → ログに code と説明の 1 行、
    // GetExitRequest() が立ち、終了コードは 0 でない
}
```

```csharp
// Tests/Editor.Tests/Connection/HandshakeRejectTests.cs
[Fact]
public void ProtocolMismatch_SendsHelloReject_ClosesTheConnection_AndRaisesTheReason()
{
    // 127.0.0.1:0 の RuntimeListener に TcpClient でつなぎ、違う protocolHash の Hello を送る →
    // HelloReject(ProtocolMismatch) が届いて接続が閉じ、HandshakeRejected の説明が
    // "Runtime version mismatch. Rebuild Runtime."
}
```

- テストは、空のスタブでビルドを通してから失敗を確かめ、そのあとで実装する（[development-rules](../../development-rules.md) §4）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. 版が違う相手を断る | `HandshakeValidatorTests` | xUnit の結果（`Build/test-log.txt`） |
| （本文）ランタイムが正しいハッシュを送る | `HelloTests` | doctest の結果（`Build/test-log.txt`） |
| （本文）断って理由を知らせる | `HandshakeRejectTests`（エディタ）、`HelloTests`（ランタイムの終了の依頼） | xUnit と doctest の結果。ステータスバーと S-15 の表示は FR-EDT-13、FR-EDT-15 のテストで確かめる |
| （規約）警告 0 | `RunTests.bat` の L0 | `Build/test-results.txt` |

### 実装で確かめること

- エディタが起動時に読む `schema.json` と、ビルドで `Build/bin/<構成>/` にコピーされた `schema.json`（FR-EDT-02 の「決めたこと」）の読み直しの場所が同じか。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. `HelloReject` を受けたランタイムは、ログに理由を書いて、0 でない終了コードで終わる。`--no-exit-on-disconnect`（X-03。FR-EDT-13 で足す）のときは終わらずに待つ。エディタは S-15 の場所に理由を出し（FR-EDT-15）、ビルドし直したあとの [Restart] でつなぎ直せる。
2. `HelloReject` の `Busy` のコードは作らない。2 本目の接続は `HelloReject` を送らずに閉じる（D-EDT-16。FR-EDT-01 の `RuntimeListener`）。
