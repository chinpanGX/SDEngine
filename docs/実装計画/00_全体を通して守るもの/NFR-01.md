# NFR-01 動作環境（Windows 11・DXR Tier 1.1）

| 項目 | 内容 |
|---|---|
| まとまり | [00 全体を通して守るもの](../00_全体を通して守るもの.md) |
| 仕様書 | [41_非機能](../../仕様書/品質/41_非機能.md) |
| 詳しさ | 骨組み（D-PH-13） |

仕様書の要件と受け入れ条件（[41_非機能](../../仕様書/品質/41_非機能.md) §2）、D-ENV-01、[40_検証](../../仕様書/品質/40_検証.md) §3.5、[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 13 から作った。

要件: 動作環境は Windows 11 と DXR Tier 1.1 対応 GPU。

### 受け入れ条件（仕様書のまま）

1. `RunTests.bat` の最初に、OS のビルド番号が 22000 以上であることと、`D3D12_FEATURE_D3D12_OPTIONS5` の `RaytracingTier` が 1.1 以上であることを確かめ、結果に出す。
2. 満たさないときは、RT のテストを理由付きの SKIP にする。
3. 開発機は Windows 11 Home と NVIDIA GeForce RTX 3060 Ti（基準機。確認済み）。

### 作るファイルとクラス（名前と役割だけ）

| ライブラリ・場所 | 名前 | 役割 |
|---|---|---|
| RHI | `RHI::Device` に足す、RT の段階を返す関数（例 `GetRaytracingTier()`） | `CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5)` で `RaytracingTier` を返す |
| Runtime.exe | 環境を出す指定（案 `--print-environment`） | OS のビルド番号、アダプタ名、ドライバの版、`RaytracingTier` を 1 行ずつ出して終える。アダプタ名とドライバの版は、性能の判定（NFR-07）と golden が古いことの検出（NFR-03）でも使う |
| `Tests/RunTests.bat` | 環境の節 | 上の値を結果の先頭に出し、満たすかを `[PASS]` / `[SKIP]` で書く。満たさないときは、RT のテストを理由付きの `[SKIP]` にする |
| doctest と L2 の RT のテスト | RT のテストの印 | RT を使うテストを見分ける印。満たさないときに除いて SKIP にする（確認したいことの 2） |

- `.bat` は ASCII だけで書く（[batch-files](../../rules/batch-files.md)）。

### 動作検証（受け入れ条件ごと）

| 受け入れ条件 | 確かめ方 | 証拠 |
|---|---|---|
| 1. OS のビルド番号と `RaytracingTier` を確かめて結果に出す | `RunTests.bat` を回し、結果の先頭の環境の行を見る | `Build/test-results.txt` の環境の行 |
| 2. 満たさないときは RT のテストを理由付きの SKIP | 環境の判定を偽にする試験用の指定（例: 環境変数）で `RunTests.bat` を回し、RT のテストが理由付きの `[SKIP]` になり、PASS に数えられないことを確かめる（[40_検証](../../仕様書/品質/40_検証.md) §3.5） | `Build/test-results.txt` の `[SKIP]` の行 |
| 3. 開発機は基準機 | 開発機で回した環境の行に、ビルド番号 22000 以上、RTX 3060 Ti、Tier 1.1 以上が出る。[実装で確定すること](../../仕様書/実装で確定すること.md) §2.3 の 13 に記録する | `Build/test-results.txt`、記録の行 |

### いつから、どう守り続けるか

- 始まり: OS のビルド番号は今の `RunTests.bat` に足せる。`RaytracingTier` は「ウィンドウ・D3D12 初期化と画面クリア」（FR-RHI-01。01）の `RHI::Device` ができてから。
- RT のテストの SKIP は、最初の RT のテスト（「DXR 基盤とレイクエリ影」FR-GI-01。13）から使う。
- 続け方: 環境の節は `RunTests.bat` で毎回走る。RT を使うテストを足すたびに、印を付ける。

### 先に要るもの

- 「ウィンドウ・D3D12 初期化と画面クリア」（FR-RHI-01。01）の `RHI::Device`。
- RT のテストは「DXR 基盤とレイクエリ影」（FR-GI-01。13）から。DXR 非対応の GPU での描画は「DXR 非対応 GPU 向けフォールバック」（FR-GI-08。13）の要件で、この要件の範囲ではない。

### 確認したいこと（決まるまで作業の計画に書かない）

1. 「`RunTests.bat` の最初に」の読み方。`RaytracingTier` は D3D12 のデバイスが要り、Runtime.exe はビルドのあとでしか動かない。おすすめ: OS のビルド番号はビルドの前に bat で確かめて結果の最初に書き、`RaytracingTier` は Runtime.exe のビルドの直後に `--print-environment` で確かめて、同じ環境の節（テストを回す前）に書く。
2. RT のテストを SKIP にする仕組み。おすすめ: doctest の RT のテストは名前に `[rt]` を付け、満たさないときは `RunTests.bat` が除いて回し、`[SKIP]` の行に理由を書く。L2 の RT のシーンも、マニフェストかシーンの印で同じように除く。
