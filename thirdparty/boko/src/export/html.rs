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
use quick_xml::name::LocalName;

use crate::model::{Book, TocEntry};
use crate::util::{detect_media_format, percent_decode_href};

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
        let chapter_outputs = build_chapter_outputs(&normalized);
        let mut images = HashMap::new();
        let html = render_document(book, &normalized, &chapter_outputs, &toc, &mut images)?;
        writer.write_all(html.as_bytes())?;
        Ok(())
    }
}

fn build_chapter_outputs(content: &NormalizedContent) -> HashMap<String, usize> {
    content
        .chapters
        .iter()
        .enumerate()
        .filter_map(|(index, chapter)| {
            content
                .source_to_output
                .get(&chapter.source_path)
                .map(|output| (output.clone(), index))
        })
        .collect()
}

struct ChapterContext<'a> {
    book: &'a Book,
    chapter_index: usize,
    chapter_outputs: &'a HashMap<String, usize>,
    images: &'a mut HashMap<String, Option<String>>,
}

impl ChapterContext<'_> {
    fn load_asset(&self, source: &str) -> Option<Vec<u8>> {
        let decoded = percent_decode_href(source);
        let mut candidates =
            std::iter::once(source).chain((decoded.as_ref() != source).then_some(decoded.as_ref()));
        candidates.find_map(|candidate| {
            self.book.load_asset(candidate).ok().or_else(|| {
                let trimmed = candidate.trim_start_matches('/');
                (trimmed != candidate)
                    .then(|| self.book.load_asset(trimmed).ok())
                    .flatten()
            })
        })
    }

    fn embed_image(&mut self, source: &str) -> Option<String> {
        if source.is_empty() || source.starts_with("data:") || is_external_reference(source) {
            return None;
        }
        if let Some(cached) = self.images.get(source) {
            return cached.clone();
        }
        let embedded = self.load_asset(source).map(|data| {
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
    chapter_outputs: &HashMap<String, usize>,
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
        render_toc(&mut html, toc, chapter_outputs);
    }

    for (index, chapter) in content.chapters.iter().enumerate() {
        html.push_str("<section class=\"chapter\" id=\"chapter-");
        write!(html, "{index}").expect("writing to String cannot fail");
        html.push_str("\">\n");
        let mut context = ChapterContext {
            book,
            chapter_index: index,
            chapter_outputs,
            images,
        };
        render_chapter_body(&mut html, chapter, &mut context)?;
        html.push_str("\n</section>\n");
    }

    html.push_str("</body>\n</html>\n");
    Ok(html)
}

fn render_toc(html: &mut String, entries: &[TocEntry], chapter_outputs: &HashMap<String, usize>) {
    html.push_str("<nav class=\"toc\" aria-label=\"Table of contents\">\n");
    render_toc_list(html, entries, chapter_outputs);
    html.push_str("</nav>\n");
}

fn render_toc_list(
    html: &mut String,
    entries: &[TocEntry],
    chapter_outputs: &HashMap<String, usize>,
) {
    html.push_str("<ol>\n");
    for entry in entries {
        html.push_str("<li>");
        let href = localize_href(&entry.href, None, chapter_outputs);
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
            render_toc_list(html, &entry.children, chapter_outputs);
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
    #[derive(Clone, Copy)]
    enum BodyState {
        Before,
        Inside(usize),
        After,
    }

    let mut state = BodyState::Before;
    let mut saw_body = false;
    let mut reader = Reader::from_str(&chapter.document);
    loop {
        let event = reader.read_event().map_err(invalid_xml)?;
        match state {
            BodyState::Before => match event {
                Event::Start(element) if is_body(element.local_name()) => {
                    saw_body = true;
                    state = BodyState::Inside(1);
                }
                Event::Empty(element) if is_body(element.local_name()) => {
                    saw_body = true;
                    state = BodyState::After;
                }
                Event::Eof => break,
                _ => {}
            },
            BodyState::Inside(depth) => match event {
                Event::Start(element) if is_body(element.local_name()) => {
                    state = BodyState::Inside(depth + 1);
                }
                Event::End(element) if is_body(element.local_name()) => {
                    state = if depth == 1 {
                        BodyState::After
                    } else {
                        BodyState::Inside(depth - 1)
                    };
                }
                Event::Eof => break,
                event => render_event(html, event, context)?,
            },
            BodyState::After => {
                if matches!(event, Event::Eof) {
                    break;
                }
            }
        }
    }
    if saw_body {
        return Ok(());
    }

    // A fragment without a <body> wrapper is rendered as-is.
    let mut reader = Reader::from_str(&chapter.document);
    loop {
        let event = reader.read_event().map_err(invalid_xml)?;
        if matches!(event, Event::Eof) {
            break;
        }
        render_event(html, event, context)?;
    }
    Ok(())
}

fn is_body(name: LocalName<'_>) -> bool {
    name.as_ref().eq_ignore_ascii_case("body")
}

fn render_event(
    html: &mut String,
    event: Event<'_>,
    context: &mut ChapterContext<'_>,
) -> crate::Result<()> {
    match event {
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
        Event::Decl(_) | Event::DocType(_) | Event::Eof => {}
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
                localize_href(
                    &decoded,
                    Some(context.chapter_index),
                    context.chapter_outputs,
                )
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

fn localize_href(
    href: &str,
    current_chapter: Option<usize>,
    chapter_outputs: &HashMap<String, usize>,
) -> String {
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
    if is_external_reference(href) {
        return href.to_string();
    }
    let (file, fragment) = href.split_once('#').unwrap_or((href, ""));
    if let Some(&index) = chapter_outputs.get(file) {
        return chapter_fragment(index, fragment);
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

fn is_external_reference(reference: &str) -> bool {
    if reference.starts_with("//") {
        return true;
    }
    let Some((scheme, _)) = reference.split_once(':') else {
        return false;
    };
    let mut chars = scheme.chars();
    chars.next().is_some_and(|ch| ch.is_ascii_alphabetic())
        && chars.all(|ch| ch.is_ascii_alphanumeric() || matches!(ch, '+' | '-' | '.'))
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
