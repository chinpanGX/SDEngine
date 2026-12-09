//! Markdown から本文の HTML を作る、ただ 1 つの変換。

use pulldown_cmark::{Options, Parser, html};

/// 変換の結果。
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Rendered {
    /// 本文の HTML。
    pub html: String,
}

/// Markdown を本文の HTML にする。CommonMark に、GFM の表とチェックボックスを足して読む。
pub fn render(md: &str) -> Rendered {
    let options = Options::ENABLE_TABLES | Options::ENABLE_TASKLISTS;
    let mut body = String::new();
    html::push_html(&mut body, Parser::new_ext(md, options));
    Rendered { html: body }
}
