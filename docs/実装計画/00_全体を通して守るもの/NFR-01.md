# NFR-01 動作環境（Windows 11・DXR Tier 1.1）

| 項目 | 内容 |
|---|---|
| まとまり | [00 全体を通して守るもの](../00_全体を通して守るもの.md) |
| 仕様書 | [41_非機能](../../仕様書/品質/41_非機能.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[41_非機能](../../仕様書/品質/41_非機能.md) §2）、D-ENV-01、D-EDT-16、D-PH-19、[40_検証](../../仕様書/品質/40_検証.md) §3.5、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 13 から作った。

要件: 動作環境は Windows 11 と DXR Tier 1.1 対応 GPU。

### 受け入れ条件（仕様書のまま）

1. `RunTests.bat` の最初に、OS のビルド番号が 22000 以上であることと、`D3D12_FEATURE_D3D12_OPTIONS5` の `RaytracingTier` が 1.1 以上であることを確かめ、結果に出す。
2. 満たさないときは、RT のテストを理由付きの SKIP にする。
3. 開発機は Windows 11 Pro（Arm64。ビルドの対象も Arm64。D-ENV-14）と NVIDIA RTX Spark N1X（基準機。D-ENV-13）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ・場所 | 名前 | 役割 |
|---|---|---|
| RenderHardwareInterface | `RenderHardwareInterface::Device` に足す、RT の段階を返す関数（例 `GetRaytracingTier()`） | `CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5)` で `RaytracingTier` を返す |
| Runtime.exe | `--print-environment`（D-EDT-16） | OS のビルド番号、アダプタ名、ドライバの版、`RaytracingTier` を 1 行ずつ出して終える。アダプタ名とドライバの版は、FR-TST-01 の `Device::GetAdapterName()`、`GetDriverVersion()` を使い、性能の判定（NFR-07）と golden が古いことの検出（NFR-03）と共通にする |
| `Tests/RunTests.bat` | 環境の節 | OS のビルド番号は、ビルドの前に bat で確かめて結果の最初に書く。`RaytracingTier` は、Runtime.exe のビルドの直後に `--print-environment` で確かめ、同じ環境の節（テストを回す前）に書く。満たすかを `[PASS]` / `[SKIP]` で書き、満たさないときは RT のテストを理由付きの `[SKIP]` にする（決めたことの 1） |
| doctest の RT のテスト | `TEST_SUITE("RequiresRaytracing")` と名前の `[rt]` | 今ある `RequiresHdrOutput`（FR-PP-07）と同じ形にする。RT を使う doctest のテストは、名前に `[rt]` を付け（D-GI-13）、`RequiresRaytracing` のスイートに入れる。`RunTests.bat` は、L1 の `--test-suite-exclude` に `RequiresRaytracing` を足し、このスイートを別に回す。Tier 1.1 未満の環境では、テストが `RT-SKIP:` で始まる行に理由を書いて終わる。`RunTests.bat` はその行を `findstr` で見つけて理由付きの `[SKIP]` にし、`L1_SKIP` に数える（決めたことの 2） |
| L2 の RT のシーン | マニフェストの印 | RT を使うシーンは、マニフェスト（`Tests/Images/manifest.json`。FR-TST-04）の項目に RT を使う印を持たせ、満たさないときは L2 が除いて理由付きの `[SKIP]` にする |

- `.bat` は ASCII だけで書く（[batch-files](../../rules/batch-files.md)）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. OS のビルド番号と `RaytracingTier` を確かめて結果に出す | `RunTests.bat` を回し、結果の先頭の環境の行を見る | `Build/test-results.txt` の環境の行 |
| 2. 満たさないときは RT のテストを理由付きの SKIP | 環境の判定を偽にする試験用の指定（例: 環境変数）で `RunTests.bat` を回し、`RequiresRaytracing` のスイートが `RT-SKIP:` の行を出して理由付きの `[SKIP]` になり、RT のシーンも理由付きの `[SKIP]` になり、PASS に数えられないことを確かめる（[40_検証](../../仕様書/品質/40_検証.md) §3.5） | `Build/test-results.txt` の `[SKIP]` の行 |
| 3. 開発機は基準機 | 開発機で回した環境の行に、ビルド番号 22000 以上、RTX Spark N1X、Tier 1.1 以上が出る。[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 13 に記録する | `Build/test-results.txt`、記録の行 |

### いつから、どう守り続けるか

- 始まり: OS のビルド番号は今の `RunTests.bat` に足せる。`RaytracingTier` と `--print-environment` は「ウィンドウ・D3D12 初期化と画面クリア」（FR-RHI-01。01）の `RenderHardwareInterface::Device` ができてから。アダプタ名とドライバの版は「ヘッドレス実行と画像比較 CLI」（FR-TST-01。01）から。
- RT のテストの SKIP は、最初の RT のテスト（「DXR 基盤とレイクエリ影」FR-GI-01。13）から使う。
- 続け方: 環境の節は `RunTests.bat` で毎回走る。RT を使うテストを足すたびに、doctest なら名前に `[rt]` を付けて `RequiresRaytracing` のスイートに入れ、L2 のシーンならマニフェストの印を付ける。

### 先に要るもの

- 「ウィンドウ・D3D12 初期化と画面クリア」（FR-RHI-01。01）の `RenderHardwareInterface::Device`、「ヘッドレス実行と画像比較 CLI」（FR-TST-01。01）の引数の読み取りとアダプタ名、ドライバの版。
- RT のテストは「DXR 基盤とレイクエリ影」（FR-GI-01。13）から。DXR 非対応の GPU での描画は「DXR 非対応 GPU 向けフォールバック」（FR-GI-08。15 の末尾の任意。作らない。D-PH-22）の要件で、この要件の範囲ではない。

### 決めたこと（2026-11-22。おすすめの案で決めた。D-PH-15）

1. 「`RunTests.bat` の最初に」は、OS のビルド番号をビルドの前に bat で確かめて結果の最初に書き、`RaytracingTier` を Runtime.exe のビルドの直後に `--print-environment`（D-EDT-16）で確かめて、同じ環境の節（テストを回す前）に書く、と読む。
2. doctest の RT のテストは名前に `[rt]` を付け、満たさないときは `RunTests.bat` が除いて回し、`[SKIP]` の行に理由を書く。L2 の RT のシーンも、マニフェストの印で同じように除く。
   - 2026-12-01 の追記: 除き方は、今ある `RequiresHdrOutput` と同じ形にする。RT のテストは `RequiresRaytracing` のスイートに入れ、L1 の `--test-suite-exclude` で除いて、別に回す。Tier 1.1 未満では、テストが `RT-SKIP:` の行を出し、`RunTests.bat` が理由付きの `[SKIP]` にする。名前の `[rt]` は D-GI-13 のとおり残す。
