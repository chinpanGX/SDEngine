//! Markdown から本文の HTML を作る、ただ 1 つの変換。

use std::collections::HashSet;
use std::sync::LazyLock;

use pulldown_cmark::{Event, Options, Parser, Tag, html};

/// 変換の結果。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Rendered {
    /// 本文の HTML。
    pub html: String,
}

/// リンクと画像に許す URL のスキーム（小文字）。スキームの無い相対の URL は常に許す。
const ALLOWED_URL_SCHEMES: [&str; 3] = ["http", "https", "mailto"];

/// 許す要素と属性の一覧。ここだけを書き換える。
/// ammonia の既定（見出し、段落、リスト、表、引用、リンク、画像、コードなど）に、
/// チェックボックスの `input`、コードの言語や図と数式の `class`、見出しの `id` を足す。
/// 表の寄せは、変換が `th` と `td` の `style` に書くので、`text-align` だけを残す。
static SANITIZER: LazyLock<ammonia::Builder<'static>> = LazyLock::new(|| {
    let mut builder = ammonia::Builder::default();
    builder
        .add_tags(["input"])
        .add_tag_attributes("input", ["type", "disabled", "checked"])
        .add_generic_attributes(["class", "id"])
        .add_tag_attributes("th", ["style"])
        .add_tag_attributes("td", ["style"])
        .filter_style_properties(HashSet::from(["text-align"]))
        .url_schemes(HashSet::from(ALLOWED_URL_SCHEMES))
        // 変換が書いた `<a>` をそのまま残すため、rel を足さない。
        .link_rel(None);
    builder
});

/// HTML から、許した要素と属性のほかを消す。
pub fn sanitize(html: &str) -> String {
    SANITIZER.clean(html).to_string()
}

/// Markdown を本文の HTML にする。CommonMark に、GFM の表とチェックボックスを足して読む。
/// 生の HTML か、許さないスキームの URL を含むブロックだけを `sanitize` に通す。
/// ほかのブロックは変換のままの文字列を出す（`sanitize` は `<hr />` を `<hr>` に書き直すため）。
pub fn render(md: &str) -> Rendered {
    let options = Options::ENABLE_TABLES | Options::ENABLE_TASKLISTS;
    let mut body = String::new();
    let mut block: Vec<Event> = Vec::new();
    let mut depth = 0usize;
    let mut unsafe_block = false;
    for event in Parser::new_ext(md, options) {
        match &event {
            Event::Start(tag) => {
                depth += 1;
                if let Tag::Link { dest_url, .. } | Tag::Image { dest_url, .. } = tag {
                    unsafe_block |= !is_allowed_url(dest_url);
                }
            }
            Event::End(_) => depth -= 1,
            Event::Html(_) | Event::InlineHtml(_) => unsafe_block = true,
            _ => {}
        }
        block.push(event);
        if depth == 0 {
            // 最上位のブロックが閉じた。
            let mut part = String::new();
            html::push_html(&mut part, block.drain(..));
            body.push_str(&if unsafe_block { sanitize(&part) } else { part });
            unsafe_block = false;
        }
    }
    Rendered { html: body }
}

/// URL がスキームを持たないか、許したスキームなら真。
fn is_allowed_url(url: &str) -> bool {
    match url.split_once(':') {
        // `:` より前に `/`、`?`、`#` があれば、スキームではなく相対のパス。
        Some((scheme, _)) if !scheme.contains(['/', '?', '#']) => ALLOWED_URL_SCHEMES
            .iter()
            .any(|allowed| scheme.eq_ignore_ascii_case(allowed)),
        _ => true,
    }
}
