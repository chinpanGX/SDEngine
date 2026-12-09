//! Markdown から本文の HTML を作る、ただ 1 つの変換。

use std::collections::HashSet;
use std::sync::LazyLock;

use pulldown_cmark::{CodeBlockKind, CowStr, Event, Options, Parser, Tag, html};

use crate::heading::{IdAllocator, Toc};

/// 変換の結果。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Rendered {
    /// 本文の HTML。
    pub html: String,
    /// `##` と `###` から作るページ内の目次。
    pub toc: Toc,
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

/// Markdown を本文の HTML にする。CommonMark に、GFM の表とチェックボックスと数式（`$...$`、`$$...$$`）を足して読む。
/// 数式は `<span class="math math-inline">` か `<span class="math math-display">`、
/// ` ```mermaid ` のブロックは `<pre class="mermaid">` にし、ブラウザの中で描く。
/// 生の HTML か、許さないスキームの URL を含むブロックだけを `sanitize` に通す。
/// ほかのブロックは変換のままの文字列を出す（`sanitize` は `<hr />` を `<hr>` に書き直すため）。
pub fn render(md: &str) -> Rendered {
    render_with(md, &mut |_, _| None)
}

/// `render` と同じ変換をする。リンクと画像の URL ごとに `map_url(URL, 本文の先頭からのバイト位置)` を呼び、
/// `Some` を返したらその URL に置き換える。
pub fn render_with(md: &str, map_url: &mut dyn FnMut(&str, usize) -> Option<String>) -> Rendered {
    let options = Options::ENABLE_TABLES | Options::ENABLE_TASKLISTS | Options::ENABLE_MATH;
    let mut body = String::new();
    let mut block: Vec<Event> = Vec::new();
    let mut depth = 0usize;
    let mut unsafe_block = false;
    let mut ids = IdAllocator::default();
    let mut toc = Toc::default();
    for (mut event, range) in Parser::new_ext(md, options).into_offset_iter() {
        match &mut event {
            Event::Start(tag) => {
                depth += 1;
                if let Tag::Link { dest_url, .. } | Tag::Image { dest_url, .. } = tag {
                    if let Some(url) = map_url(dest_url, range.start) {
                        *dest_url = CowStr::from(url);
                    }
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
            add_heading_id(&mut block, &mut ids, &mut toc);
            mermaid_to_pre(&mut block);
            let mut part = String::new();
            html::push_html(&mut part, block.drain(..));
            body.push_str(&if unsafe_block { sanitize(&part) } else { part });
            unsafe_block = false;
        }
    }
    Rendered { html: body, toc }
}

/// ブロックが Markdown の見出しなら、`id` を付けて目次に足す。題は文字とコードの文字だけをつなぐ。
fn add_heading_id(block: &mut [Event], ids: &mut IdAllocator, toc: &mut Toc) {
    let title: String = block
        .iter()
        .filter_map(|event| match event {
            Event::Text(text) | Event::Code(text) => Some(text.as_ref()),
            _ => None,
        })
        .collect();
    if let Some(Event::Start(Tag::Heading { level, id, .. })) = block.first_mut() {
        let allocated = ids.allocate(&title);
        toc.push(*level as u8, allocated.clone(), title);
        *id = Some(CowStr::from(allocated));
    }
}

/// ブロックが ` ```mermaid ` のコードブロックなら、`<code>` を外し `<pre class="mermaid">` にする。
/// 中の文字は `Text` のまま残すので、`push_html` がエスケープする。
fn mermaid_to_pre(block: &mut [Event]) {
    let is_mermaid = matches!(
        block.first(),
        Some(Event::Start(Tag::CodeBlock(CodeBlockKind::Fenced(info))))
            if info.split_whitespace().next() == Some("mermaid")
    );
    if is_mermaid && let [first, .., last] = block {
        *first = Event::Html(CowStr::Borrowed("<pre class=\"mermaid\">"));
        *last = Event::Html(CowStr::Borrowed("</pre>\n"));
    }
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
