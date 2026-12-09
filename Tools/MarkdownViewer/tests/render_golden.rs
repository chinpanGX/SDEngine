//! fixtures の各 `.md` を変換し、隣の `.html`（期待値）と比べる。

use std::fs;
use std::path::PathBuf;

use markdown_viewer::render::render;

/// fixtures の `.md` のパスを、名前の順で返す。
fn fixture_sources() -> Vec<PathBuf> {
    let dir = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("tests/fixtures");
    let mut sources: Vec<PathBuf> = fs::read_dir(&dir)
        .unwrap()
        .map(|entry| entry.unwrap().path())
        .filter(|path| path.extension().is_some_and(|ext| ext == "md"))
        .collect();
    sources.sort();
    assert!(!sources.is_empty(), "fixture が無い: {}", dir.display());
    sources
}

#[test]
fn render_golden() {
    for source in fixture_sources() {
        let md = fs::read_to_string(&source).unwrap();
        let expected = fs::read_to_string(source.with_extension("html")).unwrap();
        // 改行と空白は整えずに、そのまま比べる。
        assert_eq!(render(&md).html, expected, "{}", source.display());
    }
}

#[test]
fn render_golden_fixtures_cover_all_elements() {
    let all: String = fixture_sources()
        .iter()
        .map(|source| fs::read_to_string(source.with_extension("html")).unwrap())
        .collect();
    // 見出し、段落、リスト、番号付きリスト、表、引用、リンク、画像、
    // コードブロック、インラインコード、チェックボックス、水平線。
    let elements = [
        "<h1>",
        "<p>",
        "<ul>",
        "<ol>",
        "<table>",
        "<blockquote>",
        "<a href=",
        "<img ",
        "<pre><code",
        "<p><code>",
        "type=\"checkbox\"",
        "<hr />",
    ];
    for element in elements {
        assert!(all.contains(element), "fixture に無い要素: {element}");
    }
}
