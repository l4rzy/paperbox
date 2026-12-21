//! HTML Exporter - single-file, self-contained HTML5 output.
//!
//! Normalizes the book through the shared IR pipeline, then combines every
//! spine chapter into one document with inline CSS, a table of contents,
//! rewritten internal links, and embedded local images.

use std::collections::HashMap;
use std::fmt::Write as _;
use std::io::{Seek, Write};

use base64::Engine as _;
use quick_xml::Reader;
use quick_xml::events::{BytesStart, Event};

use crate::model::{Book, TocEntry};
use crate::util::detect_media_format;

use super::normalize::{ChapterContent, NormalizedContent, normalize_book, xml_unescape};
use super::{Exporter, escape_xml_into};

const BASE_CSS: &str = "\
body {
  max-width: 48rem;
  margin: 0 auto;
  padding: 2rem 1.5rem 4rem;
  line-height: 1.6;
}
nav.toc {
  margin-bottom: 2.5rem;
}
section.chapter + section.chapter {
  margin-top: 3rem;
  padding-top: 2rem;
  border-top: 1px solid #dddddd;
}
img {
  max-width: 100%;
  height: auto;
}
";

/// Exporter for a single self-contained HTML5 document.
#[derive(Debug, Clone, Copy, Default)]
pub struct HtmlExporter;

impl HtmlExporter {
    /// Create a new HTML exporter.
    pub fn new() -> Self {
        Self
    }
}

impl Exporter for HtmlExporter {
    fn export<W: Write + Seek>(&self, book: &Book, writer: &mut W) -> crate::Result<()> {
        let normalized = normalize_book(book)?;
        let toc = normalized.rewrite_toc(book.toc());
        let mut images = HashMap::new();
        let html = render_document(book, &normalized, &toc, &mut images)?;
        writer.write_all(html.as_bytes())?;
        Ok(())
    }
}

struct ChapterContext<'a> {
    book: &'a Book,
    chapter_index: usize,
    chapter_count: usize,
    images: &'a mut HashMap<String, Option<String>>,
}

impl ChapterContext<'_> {
    fn embed_image(&mut self, source: &str) -> Option<String> {
        if source.is_empty() || source.contains("://") || source.starts_with("data:") {
            return None;
        }
        if let Some(cached) = self.images.get(source) {
            return cached.clone();
        }
        let embedded = self.book.load_asset(source).ok().map(|data| {
            let media = detect_media_format(source, &data);
            format!(
                "data:{};base64,{}",
                media.mime_type(),
                base64::engine::general_purpose::STANDARD.encode(data)
            )
        });
        self.images.insert(source.to_string(), embedded.clone());
        embedded
    }
}

fn render_document(
    book: &Book,
    content: &NormalizedContent,
    toc: &[TocEntry],
    images: &mut HashMap<String, Option<String>>,
) -> crate::Result<String> {
    let metadata = book.metadata();
    let title = if metadata.title.trim().is_empty() {
        "Untitled"
    } else {
        metadata.title.trim()
    };

    let capacity = content
        .chapters
        .iter()
        .map(|chapter| chapter.document.len())
        .sum::<usize>()
        + content.css.len()
        + toc.len() * 64
        + 1024;
    let mut html = String::with_capacity(capacity);

    html.push_str("<!DOCTYPE html>\n<html");
    if !metadata.language.trim().is_empty() {
        html.push_str(" lang=\"");
        escape_xml_into(&mut html, metadata.language.trim());
        html.push('"');
    }
    if metadata.is_rtl() {
        html.push_str(" dir=\"rtl\"");
    }
    html.push_str(">\n<head>\n<meta charset=\"utf-8\">\n");
    html.push_str(
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n<title>",
    );
    escape_xml_into(&mut html, title);
    html.push_str("</title>\n<style>\n");
    html.push_str(BASE_CSS);
    append_style_css(&mut html, &content.css);
    html.push_str("</style>\n</head>\n<body>\n");

    if !toc.is_empty() {
        render_toc(&mut html, toc, content.chapters.len());
    }

    for (index, chapter) in content.chapters.iter().enumerate() {
        html.push_str("<section class=\"chapter\" id=\"chapter-");
        write!(html, "{index}").expect("writing to String cannot fail");
        html.push_str("\">\n");
        let mut context = ChapterContext {
            book,
            chapter_index: index,
            chapter_count: content.chapters.len(),
            images,
        };
        render_chapter_body(&mut html, chapter, &mut context)?;
        html.push_str("\n</section>\n");
    }

    html.push_str("</body>\n</html>\n");
    Ok(html)
}

fn render_toc(html: &mut String, entries: &[TocEntry], chapter_count: usize) {
    html.push_str("<nav class=\"toc\" aria-label=\"Table of contents\">\n");
    render_toc_list(html, entries, chapter_count);
    html.push_str("</nav>\n");
}

fn render_toc_list(html: &mut String, entries: &[TocEntry], chapter_count: usize) {
    html.push_str("<ol>\n");
    for entry in entries {
        html.push_str("<li>");
        let href = localize_href(&entry.href, None, chapter_count);
        if href.is_empty() || href == "#" {
            escape_xml_into(html, &entry.title);
        } else {
            html.push_str("<a href=\"");
            escape_xml_into(html, &href);
            html.push_str("\">");
            escape_xml_into(html, &entry.title);
            html.push_str("</a>");
        }
        if !entry.children.is_empty() {
            html.push('\n');
            render_toc_list(html, &entry.children, chapter_count);
        }
        html.push_str("</li>\n");
    }
    html.push_str("</ol>\n");
}

fn render_chapter_body(
    html: &mut String,
    chapter: &ChapterContent,
    context: &mut ChapterContext<'_>,
) -> crate::Result<()> {
    let body = body_fragment(&chapter.document);
    let mut reader = Reader::from_str(body);
    loop {
        match reader.read_event().map_err(invalid_xml)? {
            Event::Start(element) => append_start_tag(html, &element, false, context)?,
            Event::Empty(element) => append_start_tag(html, &element, true, context)?,
            Event::End(element) => {
                html.push_str("</");
                html.push_str(element.name().as_ref());
                html.push('>');
            }
            Event::Text(text) => html.push_str(text.as_ref()),
            Event::GeneralRef(reference) => {
                html.push('&');
                html.push_str(reference.as_ref());
                html.push(';');
            }
            Event::CData(data) => {
                html.push_str("<![CDATA[");
                html.push_str(data.as_ref());
                html.push_str("]]>");
            }
            Event::Comment(comment) => {
                html.push_str("<!--");
                html.push_str(comment.as_ref());
                html.push_str("-->");
            }
            Event::PI(instruction) => {
                html.push_str("<?");
                html.push_str(instruction.as_ref());
                html.push_str("?>");
            }
            Event::Decl(_) | Event::DocType(_) => {}
            Event::Eof => break,
        }
    }
    Ok(())
}

fn append_start_tag(
    html: &mut String,
    element: &BytesStart<'_>,
    self_closing: bool,
    context: &mut ChapterContext<'_>,
) -> crate::Result<()> {
    html.push('<');
    html.push_str(element.name().as_ref());
    for attribute in element.attributes() {
        let attribute = attribute.map_err(invalid_xml)?;
        let key = attribute.key.as_ref();
        let value = match key {
            "id" => {
                let decoded = xml_unescape(&attribute.value);
                format!("c{}-{}", context.chapter_index, decoded)
            }
            "href" => {
                let decoded = xml_unescape(&attribute.value);
                localize_href(&decoded, Some(context.chapter_index), context.chapter_count)
            }
            "src" => {
                let decoded = xml_unescape(&attribute.value);
                context
                    .embed_image(&decoded)
                    .unwrap_or_else(|| decoded.into_owned())
            }
            _ => {
                html.push(' ');
                html.push_str(key);
                html.push_str("=\"");
                html.push_str(attribute.value.as_ref());
                html.push('"');
                continue;
            }
        };
        html.push(' ');
        html.push_str(key);
        html.push_str("=\"");
        escape_xml_into(html, &value);
        html.push('"');
    }
    if self_closing {
        html.push_str("/>");
    } else {
        html.push('>');
    }
    Ok(())
}

fn body_fragment(document: &str) -> &str {
    let Some(open) = document.find("<body") else {
        return document;
    };
    let Some(open_end) = document[open..].find('>') else {
        return document;
    };
    let start = open + open_end + 1;
    let Some(close) = document.rfind("</body>") else {
        return &document[start..];
    };
    if close < start {
        return &document[start..];
    }
    &document[start..close]
}

fn localize_href(href: &str, current_chapter: Option<usize>, chapter_count: usize) -> String {
    if href.is_empty() {
        return String::new();
    }
    if href == "#" {
        return match current_chapter {
            Some(index) => format!("#chapter-{index}"),
            None => String::new(),
        };
    }
    if let Some(fragment) = href.strip_prefix('#') {
        return match current_chapter {
            Some(index) => chapter_fragment(index, fragment),
            None => href.to_string(),
        };
    }
    if is_external_link(href) {
        return href.to_string();
    }
    if let Some((index, fragment)) = parse_chapter_target(href)
        && index < chapter_count
    {
        return chapter_fragment(index, fragment.unwrap_or(""));
    }
    href.to_string()
}

fn chapter_fragment(index: usize, fragment: &str) -> String {
    if fragment.is_empty() {
        format!("#chapter-{index}")
    } else {
        format!("#c{index}-{fragment}")
    }
}

fn parse_chapter_target(href: &str) -> Option<(usize, Option<&str>)> {
    let (file, fragment) = href.split_once('#').unwrap_or((href, ""));
    let number = file.strip_prefix("chapter_")?.strip_suffix(".xhtml")?;
    if number.is_empty() || !number.bytes().all(|byte| byte.is_ascii_digit()) {
        return None;
    }
    Some((
        number.parse().ok()?,
        (!fragment.is_empty()).then_some(fragment),
    ))
}

fn is_external_link(href: &str) -> bool {
    href.contains("://")
        || href.starts_with("mailto:")
        || href.starts_with("tel:")
        || href.starts_with("data:")
}

fn append_style_css(html: &mut String, css: &str) {
    if css.is_empty() {
        return;
    }
    html.push('\n');
    let mut remaining = css;
    while let Some(index) = find_ascii_case_insensitive(remaining, "</style") {
        html.push_str(&remaining[..index]);
        html.push_str("<\\/style");
        remaining = &remaining[index + "</style".len()..];
    }
    html.push_str(remaining);
}

fn find_ascii_case_insensitive(haystack: &str, needle: &str) -> Option<usize> {
    haystack
        .as_bytes()
        .windows(needle.len())
        .position(|window| window.eq_ignore_ascii_case(needle.as_bytes()))
}

fn invalid_xml(error: impl std::fmt::Display) -> crate::Error {
    std::io::Error::new(std::io::ErrorKind::InvalidData, error.to_string()).into()
}
