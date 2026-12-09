# 同梱のライブラリ

ページの枠が読む、版を固定したファイル。CDN からは読まない。配布されたままのバイト列を置き、書き換えない。

| フォルダ | ライブラリ | 版 | ライセンス | 元（npm のパッケージ） | 置いたファイル |
|---|---|---|---|---|---|
| `highlight/` | highlight.js | 11.12.0 | BSD-3-Clause（`highlight/LICENSE`） | `@highlightjs/cdn-assets` | `highlight.min.js`、`styles/github.min.css`、`styles/github-dark.min.css` |
| `mermaid/` | Mermaid | 12.4.1 | MIT（`mermaid/LICENSE`、`mermaid/THIRD_PARTY_NOTICES`） | `mermaid` | `dist/mermaid.min.js` |
| `katex/` | KaTeX | 0.19.1 | MIT（`katex/LICENSE`） | `katex` | `dist/katex.min.js`、`dist/katex.min.css`、`dist/fonts/*.woff2` |

KaTeX のフォントは woff2 だけを置く（今のブラウザは woff2 を読む）。

版の上げ方: `npm pack <パッケージ>` で取り、上の表のファイルを差し替えて、この表と `.claude/rules/libraries.md` の版を書き換える。
