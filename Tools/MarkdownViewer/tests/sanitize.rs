//! 危ない HTML（`<script>`、`on` で始まる属性、`javascript:` の URL、`<iframe>`）が出力に残らないことを確かめる。

use markdown_viewer::render::{render, sanitize};

/// 出力に危ない物が 1 つも残っていないことを確かめる。`javascript:` は属性の値として残っていないかを見る（自動リンクの文字は残ってよい）。
fn assert_clean(html: &str) {
    let lower = html.to_ascii_lowercase();
    for bad in [
        "<script",
        "onclick",
        "onerror",
        "onload",
        "=\"javascript:",
        "<iframe",
    ] {
        assert!(!lower.contains(bad), "{bad} が残った: {html}");
    }
}

#[test]
fn sanitize_removes_script() {
    let html = render("前\n\n<script>alert(1)</script>\n\n後 <script>alert(2)</script>\n").html;
    assert_clean(&html);
    assert!(!html.contains("alert"), "{html}");
    assert!(html.contains("前") && html.contains("後"), "{html}");
}

#[test]
fn sanitize_removes_event_attributes() {
    let md = "<div onclick=\"x()\">箱</div>\n\n文 <img src=\"a.png\" onerror=\"x()\"> と \
              <span onload=\"x()\">字</span>\n";
    let html = render(md).html;
    assert_clean(&html);
    assert!(
        html.contains("箱") && html.contains("a.png") && html.contains("字"),
        "{html}"
    );
}

#[test]
fn sanitize_removes_javascript_urls() {
    let md = "[リンク](javascript:alert(1)) と ![画像](JavaScript:alert(2)) と <javascript:alert(3)>\n\n\
              <a href=\"javascript:alert(4)\">生のリンク</a>\n";
    let html = render(md).html;
    assert_clean(&html);
    assert!(
        html.contains("リンク") && html.contains("生のリンク"),
        "{html}"
    );
}

#[test]
fn sanitize_removes_iframe() {
    let html = render(
        "<iframe src=\"https://example.com/\"></iframe>\n\n文 <iframe src=\"x\"></iframe>\n",
    )
    .html;
    assert_clean(&html);
    assert!(html.contains("文"), "{html}");
}

#[test]
fn sanitize_keeps_allowed_elements() {
    let html = sanitize(
        "<ul><li><input disabled=\"\" type=\"checkbox\" checked=\"\">済み</li></ul>\
         <h2 id=\"midashi\">見出し</h2><pre class=\"mermaid\">graph TD</pre>\
         <p><a href=\"https://example.com/\">外</a> <a href=\"guide/start.md\">内</a> \
         <span class=\"katex\">x</span> <code class=\"language-rust\">fn</code></p>",
    );
    for kept in [
        "<input disabled=\"\" type=\"checkbox\" checked=\"\">",
        "<h2 id=\"midashi\">",
        "<pre class=\"mermaid\">",
        "<a href=\"https://example.com/\">",
        "<a href=\"guide/start.md\">",
        "<span class=\"katex\">",
        "<code class=\"language-rust\">",
    ] {
        assert!(html.contains(kept), "{kept} が消えた: {html}");
    }
}

#[test]
fn sanitize_leaves_plain_markdown_untouched() {
    // 生の HTML も危ない URL も無い Markdown は、変換のままの文字列を出す。
    let md = "# 見出し\n\n[リンク](https://example.com/) と ![画像](img/a.png)\n\n---\n";
    let html = render(md).html;
    assert!(
        html.contains("<img src=\"img/a.png\" alt=\"画像\" />"),
        "{html}"
    );
    assert!(html.contains("<hr />"), "{html}");
}

#[test]
fn sanitize_keeps_table_alignment() {
    // 寄せを指定した表は、生の HTML（`<br>`）を含んで sanitize を通っても、寄せが残る。
    let md = "| 左 | 中 | 右 |\n|:---|:---:|---:|\n| a<br>b | c | d |\n";
    let html = render(md).html;
    assert!(html.contains("<br>"), "{html}");
    for align in ["left", "center", "right"] {
        assert_eq!(html.matches(align).count(), 2, "{align}: {html}");
    }
}

#[test]
fn sanitize_keeps_only_text_align_in_cell_style() {
    // th と td の style は、text-align だけを残す。ほかの要素の style は消す。
    let html = sanitize(
        "<table><tr><td style=\"color: red; text-align: right\">x</td></tr></table><p style=\"text-align: right\">y</p>",
    );
    assert!(html.contains("text-align"), "{html}");
    assert!(!html.contains("color"), "{html}");
    assert!(html.contains("<p>y</p>"), "{html}");
}
