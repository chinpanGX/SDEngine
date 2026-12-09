//! 見出しの `id` と、`##` と `###` から作るページ内の目次を確かめる。

use markdown_viewer::heading::{TocItem, slug};
use markdown_viewer::render::render;

fn item(level: u8, id: &str, title: &str, children: Vec<TocItem>) -> TocItem {
    TocItem {
        level,
        id: id.to_string(),
        title: title.to_string(),
        children,
    }
}

#[test]
fn heading_slug_lowercases_and_joins_with_hyphen() {
    assert_eq!(slug("Getting Started"), "getting-started");
    assert_eq!(slug("  API  Reference "), "api-reference");
    // 英数字と日本語、`-`、`_` のほかの記号は落とす。
    assert_eq!(slug("Q&A: v1.2!"), "qa-v12");
    assert_eq!(slug("snake_case-name"), "snake_case-name");
}

#[test]
fn heading_slug_keeps_japanese() {
    assert_eq!(slug("見出し 2"), "見出し-2");
    assert_eq!(slug("はじめに"), "はじめに");
    assert_eq!(slug("DX12 の設定"), "dx12-の設定");
}

#[test]
fn heading_slug_falls_back_when_empty() {
    assert_eq!(slug("!!!"), "section");
}

#[test]
fn heading_ids_in_html() {
    let html = render("# Title\n\n## 見出し 2\n\n<h2>生の見出し</h2>\n").html;
    assert!(html.contains("<h1 id=\"title\">Title</h1>"), "{html}");
    assert!(html.contains("<h2 id=\"見出し-2\">見出し 2</h2>"), "{html}");
    // 生の HTML で書いた見出しには付けない。
    assert!(html.contains("<h2>生の見出し</h2>"), "{html}");
}

#[test]
fn heading_duplicate_ids_get_suffix() {
    let html = render("## x\n\n## x\n\n### x\n\n## x-1\n").html;
    assert!(html.contains("<h2 id=\"x\">"), "{html}");
    assert!(html.contains("<h2 id=\"x-1\">x</h2>"), "{html}");
    assert!(html.contains("<h3 id=\"x-2\">x</h3>"), "{html}");
    // 題が `x-1` でも、すでに使った `id` とぶつからない。
    assert!(html.contains("<h2 id=\"x-1-1\">x-1</h2>"), "{html}");
}

#[test]
fn heading_ids_restart_per_render() {
    assert!(render("## x\n").html.contains("id=\"x\""));
    assert!(render("## x\n").html.contains("id=\"x\""));
}

#[test]
fn heading_title_uses_text_only() {
    let rendered = render("## `code` と **強調**\n");
    assert_eq!(
        rendered.toc.items,
        vec![item(2, "code-と-強調", "code と 強調", vec![])]
    );
}

#[test]
fn heading_toc_nests_h3_under_h2() {
    let md = "# 題\n\n### 前の小見出し\n\n## A\n\n### A1\n\n#### 深い\n\n### A2\n\n## B\n";
    let rendered = render(md);
    assert_eq!(
        rendered.toc.items,
        vec![
            // `##` より前の `###` は最上位に置く。
            item(3, "前の小見出し", "前の小見出し", vec![]),
            item(
                2,
                "a",
                "A",
                vec![item(3, "a1", "A1", vec![]), item(3, "a2", "A2", vec![])]
            ),
            item(2, "b", "B", vec![]),
        ]
    );
}

#[test]
fn heading_toc_empty_without_h2_h3() {
    assert!(render("# 題\n\n本文\n").toc.items.is_empty());
}
