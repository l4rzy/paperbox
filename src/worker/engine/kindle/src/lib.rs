// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

use boko::{Book, Format};
use std::fs::File;
use std::io::{self, Seek, SeekFrom, Write};
use std::os::fd::BorrowedFd;
use std::os::unix::fs::FileExt;
use std::panic::catch_unwind;

const MAX_INPUT: u64 = 128 * 1024 * 1024;
const MAX_OUTPUT: u64 = 256 * 1024 * 1024;

struct LimitedFile(File);

impl Write for LimitedFile {
    fn write(&mut self, buf: &[u8]) -> io::Result<usize> {
        let position = self.0.stream_position()?;
        if buf.len() as u64 > MAX_OUTPUT.saturating_sub(position) {
            return Err(io::Error::other("converted book exceeds size limit"));
        }
        self.0.write(buf)
    }

    fn flush(&mut self) -> io::Result<()> {
        self.0.flush()
    }
}

impl Seek for LimitedFile {
    fn seek(&mut self, pos: SeekFrom) -> io::Result<u64> {
        let current = self.0.stream_position()?;
        let end = self.0.metadata()?.len();
        let target = match pos {
            SeekFrom::Start(n) => i128::from(n),
            SeekFrom::End(n) => i128::from(end) + i128::from(n),
            SeekFrom::Current(n) => i128::from(current) + i128::from(n),
        };
        if target < 0 || target > i128::from(MAX_OUTPUT) {
            return Err(io::Error::other("converted book exceeds size limit"));
        }
        self.0.seek(SeekFrom::Start(target as u64))
    }
}

// The caller retains ownership of both descriptors.
#[unsafe(no_mangle)]
pub extern "C" fn paperbox_kindle_convert(input: i32, output: i32) -> i32 {
    convert(input, output, Format::Azw3, Format::Epub)
}

#[unsafe(no_mangle)]
pub extern "C" fn paperbox_epub_convert(input: i32, output: i32) -> i32 {
    convert(input, output, Format::Epub, Format::Azw3)
}

#[unsafe(no_mangle)]
pub extern "C" fn paperbox_epub_markdown(input: i32, output: i32) -> i32 {
    convert(input, output, Format::Epub, Format::Markdown)
}

#[unsafe(no_mangle)]
pub extern "C" fn paperbox_epub_html(input: i32, output: i32) -> i32 {
    convert(input, output, Format::Epub, Format::Html)
}

fn detect_input_format(bytes: &[u8], fallback: Format) -> Format {
    if bytes.starts_with(b"CONT") {
        return Format::Kfx;
    }
    if bytes.starts_with(b"PK\x03\x04")
        || bytes.starts_with(b"PK\x05\x06")
        || bytes.starts_with(b"PK\x07\x08")
    {
        return Format::Epub;
    }
    if bytes.len() >= 86 && &bytes[60..68] == b"BOOKMOBI" {
        let first_record =
            u32::from_be_bytes([bytes[78], bytes[79], bytes[80], bytes[81]]) as usize;
        if let Some(version_end) = first_record.checked_add(40)
            && version_end <= bytes.len()
        {
            let version = u32::from_be_bytes([
                bytes[first_record + 36],
                bytes[first_record + 37],
                bytes[first_record + 38],
                bytes[first_record + 39],
            ]);
            return if version > 7 {
                Format::Azw3
            } else {
                Format::Mobi
            };
        }
    }
    fallback
}

fn convert(input: i32, output: i32, from: Format, to: Format) -> i32 {
    if input < 0 || output < 0 {
        return -1;
    }
    let result = catch_unwind(|| -> Result<(), Box<dyn std::error::Error>> {
        // SAFETY: the caller supplies live descriptors for the duration of the call.
        let input = unsafe { BorrowedFd::borrow_raw(input) }.try_clone_to_owned()?;
        let output = unsafe { BorrowedFd::borrow_raw(output) }.try_clone_to_owned()?;
        let input = File::from(input);
        let size = input.metadata()?.len();
        if size > MAX_INPUT {
            return Err("input book exceeds size limit".into());
        }
        let mut bytes = vec![0; size as usize];
        input.read_exact_at(&mut bytes, 0)?;
        let format = detect_input_format(&bytes, from);
        let book = Book::from_bytes(&bytes, format)?;
        let mut output = LimitedFile(File::from(output));
        book.export(to, &mut output)?;
        Ok(())
    });
    if matches!(result, Ok(Ok(()))) { 0 } else { -1 }
}

#[cfg(test)]
mod tests {
    use super::*;
    use quick_xml::{Reader, events::Event};
    use std::collections::{HashMap, HashSet};
    use std::io::{Cursor, Read};
    use std::path::{Component, Path, PathBuf};

    fn attributes(xml: &[u8]) -> Vec<(String, String)> {
        let mut reader = Reader::from_reader(xml);
        let mut result = Vec::new();
        loop {
            match reader.read_event().unwrap() {
                Event::Start(tag) | Event::Empty(tag) => {
                    for attribute in tag.attributes() {
                        let attribute = attribute.unwrap();
                        result.push((
                            attribute.key.as_ref().to_string(),
                            attribute
                                .normalized_value(quick_xml::XmlVersion::Implicit1_0)
                                .unwrap()
                                .into_owned(),
                        ));
                    }
                }
                Event::Eof => break,
                _ => {}
            }
        }
        result
    }

    #[test]
    fn azw3_stylesheet_indices_return_errors_without_overflow() {
        let bytes = include_bytes!("../../../../../test/mobi/styled-linked.azw3");
        let book = Book::from_bytes(bytes, Format::Azw3).unwrap();
        for index in [
            "not-a-number".to_string(),
            usize::MAX.to_string(),
            (usize::MAX - 1).to_string(),
        ] {
            let path = format!("styles/style{index}.css");
            assert!(book.load_asset(&path).is_err(), "invalid asset: {path}");
        }
        assert!(!book.load_asset("styles/style0000.css").unwrap().is_empty());
    }

    #[test]
    fn azw3_export_keeps_stylesheets_fonts_and_link_destinations() {
        let epub = include_bytes!("../../../../../test/epub/styled-linked.epub");
        let original = Book::from_bytes(epub, Format::Epub).unwrap();
        let mut generated = Cursor::new(Vec::new());
        original.export(Format::Azw3, &mut generated).unwrap();
        for bytes in [
            include_bytes!("../../../../../test/mobi/styled-linked.azw3").as_slice(),
            generated.get_ref(),
        ] {
            check_export(bytes);
        }
    }

    #[test]
    fn html_export_is_self_contained() {
        let epub = include_bytes!("../../../../../test/epub/layout/top.epub");
        let book = Book::from_bytes(epub, Format::Epub).unwrap();
        let mut output = Cursor::new(Vec::new());
        book.export(Format::Html, &mut output).unwrap();
        let html = String::from_utf8(output.into_inner()).unwrap();
        assert!(html.starts_with("<!DOCTYPE html>"));
        assert!(html.contains(r#"<html lang="en">"#));
        assert!(html.contains("<title>Layout top</title>"));
        assert!(html.contains("<style>"));
        assert!(html.contains(r#"<nav class="toc""#));
        assert!(html.contains(r#"<section class="chapter" id="chapter-0">"#));
        assert!(html.contains(r#"id="c0-start""#));
        assert!(html.contains(r#"id="c1-start""#));
        assert!(html.contains(r##"href="#c1-start""##));
        assert!(html.contains(r##"href="#c0-start""##));
        assert!(html.contains(r#"src="data:image/png;base64,"#));
        assert!(!html.contains("chapter_0.xhtml"));
        assert!(!html.contains("diagram.png"));
    }

    #[test]
    fn html_is_export_only() {
        assert_eq!(Format::from_path("book.html"), Some(Format::Html));
        assert!(Book::from_bytes(b"", Format::Html).is_err());
    }

    #[test]
    fn html_export_rewrites_nested_toc_and_links() {
        let epub = include_bytes!("../../../../../test/epub/linked.epub");
        let book = Book::from_bytes(epub, Format::Epub).unwrap();
        let mut output = Cursor::new(Vec::new());
        book.export(Format::Html, &mut output).unwrap();
        let html = String::from_utf8(output.into_inner()).unwrap();
        assert!(html.contains("<li><a href=\"#chapter-0\">Chapter One</a>\n<ol>"));
        assert!(html.contains(r##"href="#chapter-1">Section 1.1</a>"##));
        assert!(html.contains(r##"href="#chapter-2">Chapter Two</a>"##));
        assert!(html.contains(r##"href="#c2-target">forward to the target anchor</a>"##));
        assert!(html.contains(r##"href="https://example.org/external""##));
        assert!(html.contains(r##"href="#chapter-0">backward to Chapter One</a>"##));
        assert!(html.contains(r##"id="c2-target""##));
        assert!(!html.contains("chapter1.html"));
        assert!(!html.contains("chapter3.html"));
    }

    #[test]
    fn html_export_supports_kindle_input() {
        let azw3 = include_bytes!("../../../../../test/mobi/sample.azw3");
        let book = Book::from_bytes(azw3, Format::Azw3).unwrap();
        let mut output = Cursor::new(Vec::new());
        book.export(Format::Html, &mut output).unwrap();
        let html = String::from_utf8(output.into_inner()).unwrap();
        assert!(html.starts_with("<!DOCTYPE html>"));
        assert!(html.contains("Hello"));
    }

    #[test]
    fn html_export_supports_all_input_formats() {
        let fixtures: &[(&str, &[u8], Format)] = &[
            (
                "sample.epub",
                include_bytes!("../../../../../test/epub/sample.epub"),
                Format::Epub,
            ),
            (
                "sample.azw3",
                include_bytes!("../../../../../test/mobi/sample.azw3"),
                Format::Azw3,
            ),
            (
                "sample.kfx",
                include_bytes!("../../../../../test/mobi/sample.kfx"),
                Format::Kfx,
            ),
            (
                "legacy-uncompressed.mobi",
                include_bytes!("../../../../../test/mobi/legacy-uncompressed.mobi"),
                Format::Mobi,
            ),
        ];
        for (name, bytes, format) in fixtures {
            let book = Book::from_bytes(bytes, *format).unwrap_or_else(|e| panic!("{name}: {e}"));
            let mut output = Cursor::new(Vec::new());
            book.export(Format::Html, &mut output)
                .unwrap_or_else(|e| panic!("{name}: {e}"));
            let html = String::from_utf8(output.into_inner()).unwrap();
            assert!(html.starts_with("<!DOCTYPE html>"), "{name}");
            assert!(html.ends_with("</html>\n"), "{name}");
        }
    }

    #[test]
    fn detects_input_formats_from_content() {
        let epub = include_bytes!("../../../../../test/epub/sample.epub");
        let azw3 = include_bytes!("../../../../../test/mobi/sample.azw3");
        let kfx = include_bytes!("../../../../../test/mobi/sample.kfx");
        let mobi = include_bytes!("../../../../../test/mobi/legacy-uncompressed.mobi");
        assert_eq!(detect_input_format(epub, Format::Mobi), Format::Epub);
        assert_eq!(detect_input_format(azw3, Format::Epub), Format::Azw3);
        assert_eq!(detect_input_format(kfx, Format::Epub), Format::Kfx);
        assert_eq!(detect_input_format(mobi, Format::Epub), Format::Mobi);
        assert_eq!(detect_input_format(b"", Format::Html), Format::Html);
    }

    fn make_epub() -> Vec<u8> {
        use zip::ZipWriter;
        use zip::write::SimpleFileOptions;

        fn add<W: Write + Seek>(writer: &mut ZipWriter<W>, name: &str, data: &[u8]) {
            writer
                .start_file(name, SimpleFileOptions::default())
                .unwrap();
            writer.write_all(data).unwrap();
        }

        fn chapter(body: &str) -> String {
            format!(
                r#"<?xml version="1.0" encoding="utf-8"?>
<html xmlns="http://www.w3.org/1999/xhtml"><head><title>T</title></head><body>{body}</body></html>"#
            )
        }

        let mut writer = ZipWriter::new(Cursor::new(Vec::new()));
        add(&mut writer, "mimetype", b"application/epub+zip");
        add(
            &mut writer,
            "META-INF/container.xml",
            br#"<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="package.opf" media-type="application/oebps-package+xml"/></rootfiles></container>"#,
        );
        add(
            &mut writer,
            "package.opf",
            br#"<?xml version="1.0" encoding="utf-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
<dc:identifier id="id">urn:test:html</dc:identifier><dc:title>A &amp; B</dc:title><dc:language>ar</dc:language>
<meta property="dcterms:modified">2026-01-01T00:00:00Z</meta></metadata>
<manifest>
<item id="one" href="text/one.xhtml" media-type="application/xhtml+xml"/>
<item id="two" href="text/two.xhtml" media-type="application/xhtml+xml"/>
<item id="img" href="images/pic.png" media-type="image/png"/>
</manifest>
<spine page-progression-direction="rtl"><itemref idref="one"/><itemref idref="two"/></spine>
</package>"#,
        );
        add(
            &mut writer,
            "text/one.xhtml",
            chapter(
                r##"<h1 id="start">First</h1><p>Tom &amp; Jerry &lt;3</p><p><img src="/images/pic.png" alt="A &quot;pic&quot;"/></p><p><a href="two.xhtml#start">Next</a></p><p><a href="#">Top</a></p>"##,
            )
            .as_bytes(),
        );
        add(
            &mut writer,
            "text/two.xhtml",
            chapter(r#"<h1 id="start">Second</h1><p><a href="one.xhtml#start">Back</a></p>"#)
                .as_bytes(),
        );
        add(&mut writer, "images/pic.png", b"\x89PNG\r\n\x1a\nfixture");
        writer.finish().unwrap().into_inner()
    }

    #[test]
    fn html_export_escapes_metadata_and_embeds_root_relative_images() {
        let bytes = make_epub();
        let book = Book::from_bytes(&bytes, Format::Epub).unwrap();
        let mut output = Cursor::new(Vec::new());
        book.export(Format::Html, &mut output).unwrap();
        let html = String::from_utf8(output.into_inner()).unwrap();
        assert!(html.contains(r#"<html lang="ar" dir="rtl">"#), "{html}");
        assert!(html.contains("<title>A &amp; B</title>"), "{html}");
        assert!(html.contains("Tom &amp; Jerry &lt;3"), "{html}");
        assert!(html.contains(r#"id="c0-start""#), "{html}");
        assert!(html.contains(r#"id="c1-start""#), "{html}");
        assert!(html.contains(r##"href="#c1-start""##), "{html}");
        assert!(html.contains(r##"href="#c0-start""##), "{html}");
        assert!(html.contains(r##"href="#chapter-0""##), "{html}");
        assert!(html.contains(r#"src="data:image/png;base64,"#), "{html}");
        assert!(!html.contains("/images/pic.png"), "{html}");
    }

    fn check_export(bytes: &[u8]) {
        let book = Book::from_bytes(bytes, Format::Azw3).unwrap();
        let mut output = Cursor::new(Vec::new());
        book.export(Format::Epub, &mut output).unwrap();
        let mut zip = zip::ZipArchive::new(output).unwrap();
        let mut entries = HashMap::new();
        for i in 0..zip.len() {
            let mut entry = zip.by_index(i).unwrap();
            let mut content = Vec::new();
            entry.read_to_end(&mut content).unwrap();
            entries.insert(entry.name().unwrap().into_owned(), content);
        }
        let mut ids = HashMap::new();
        for (path, content) in &entries {
            if path.ends_with(".html") || path.ends_with(".xhtml") {
                ids.insert(
                    path,
                    attributes(content)
                        .into_iter()
                        .filter(|(key, _)| key == "id" || key == "name")
                        .map(|(_, value)| value)
                        .collect::<HashSet<_>>(),
                );
            }
        }
        let mut stylesheet_links = 0;
        let mut fragment_links = 0;
        let mut styled_text = false;
        let mut embedded_font = false;
        for (path, content) in &entries {
            if path.ends_with(".css") {
                let css = String::from_utf8(content.clone()).unwrap();
                styled_text |= css.to_ascii_lowercase().contains("#b12345");
                embedded_font |= css.contains("../fonts/font_");
            }
            if !path.ends_with(".html") && !path.ends_with(".xhtml") && !path.ends_with(".ncx") {
                continue;
            }
            for (key, value) in attributes(content) {
                if key != "href" && key != "src" || value.contains(':') {
                    continue;
                }
                let (target, fragment) = value.split_once('#').unwrap_or((&value, ""));
                let joined = if target.is_empty() {
                    PathBuf::from(path)
                } else {
                    Path::new(path).parent().unwrap().join(target)
                };
                let mut resolved = PathBuf::new();
                for component in joined.components() {
                    match component {
                        Component::ParentDir => {
                            resolved.pop();
                        }
                        Component::CurDir => {}
                        _ => resolved.push(component),
                    }
                }
                let resolved = resolved.to_str().unwrap().to_string();
                assert!(
                    entries.contains_key(&resolved),
                    "missing resource {path}: {value}"
                );
                if target.ends_with(".css") {
                    stylesheet_links += 1;
                }
                if !fragment.is_empty() {
                    assert!(
                        ids.get(&resolved).unwrap().contains(fragment),
                        "missing anchor {path}: {value}"
                    );
                    fragment_links += 1;
                }
            }
        }
        assert!(stylesheet_links > 0);
        assert!(fragment_links > 0);
        assert!(styled_text);
        assert!(embedded_font);
        assert!(entries.keys().any(|path| path.starts_with("OEBPS/fonts/")));
    }
}
