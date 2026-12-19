// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

use crate::convert::{
    RawArena, RawOut, check_status, copy_raw_string, cstring, from_raw_cache_cleanup,
    from_raw_cache_usage, from_raw_export_profile, from_raw_text_box_list, new_error, path_cstring,
    raw_point, take_output, zeroed,
};
use crate::error::Result;
use crate::ffi;
use crate::model::*;
use std::ffi::{CString, c_char};
use std::path::Path;
use std::ptr;

fn cache_root(root: &Path) -> Option<CString> {
    path_cstring(root, "cache root").ok()
}

fn failed_cache_cleanup() -> CacheCleanup {
    CacheCleanup {
        errors: 1,
        ..CacheCleanup::default()
    }
}

/// Returns whether an annotation subtype can be created or edited through the mutation API.
pub fn is_editable_annotation_type(value: AnnotationType) -> bool {
    unsafe { ffi::paperbox_is_editable_annotation_type(value.as_raw()) }
}

/// Returns the wire bit value represented by annotation flags.
pub fn annotation_flag_value(flags: AnnotationFlags) -> i32 {
    unsafe { ffi::paperbox_annotation_flag_value(flags.bits()) }
}

/// Returns whether a document format uses reflowable EPUB-style layout.
pub fn document_type_is_reflowable(value: DocumentType) -> bool {
    unsafe { ffi::paperbox_document_type_is_reflowable(value.as_raw()) }
}

/// Converts a document type to its canonical MIME type.
pub fn document_type_to_mime(value: DocumentType) -> Result<String> {
    take_output(
        ffi::paperbox_string_clear,
        |out, error| unsafe { ffi::paperbox_document_type_to_mime(value.as_raw(), out, error) },
        |raw| copy_raw_string(*raw),
    )
}

/// Converts a canonical MIME type or accepted alias to a document type.
pub fn document_type_from_mime(mime: &str) -> DocumentType {
    let Ok(mime) = cstring(mime, "mime") else {
        return DocumentType::Unknown;
    };
    let raw = unsafe { ffi::paperbox_document_type_from_mime(mime.as_ptr()) };
    DocumentType::from_raw(raw)
}

/// Converts a normalized top-left page point to PDF user-space points.
pub fn normalized_to_user_space(
    value: Point,
    page_width_points: f64,
    page_height_points: f64,
) -> Point {
    let raw = unsafe {
        ffi::paperbox_normalized_to_user_space(
            raw_point(value),
            page_width_points,
            page_height_points,
        )
    };
    crate::convert::from_raw_point(&raw)
}

/// Converts a PDF user-space point to a normalized top-left page point clamped to `[0, 1]`.
pub fn user_space_to_normalized(
    value: Point,
    page_width_points: f64,
    page_height_points: f64,
) -> Point {
    let raw = unsafe {
        ffi::paperbox_user_space_to_normalized(
            raw_point(value),
            page_width_points,
            page_height_points,
        )
    };
    crate::convert::from_raw_point(&raw)
}

/// Returns the palette background as `0xRRGGBB`.
pub fn theme_background(theme: DocumentTheme) -> u32 {
    unsafe { ffi::paperbox_theme_background(theme.as_raw()) }
}

/// Splits an `0xRRGGBB` color into red, green, and blue channels.
pub fn theme_split_rgb(color: u32) -> (i32, i32, i32) {
    let mut red = 0;
    let mut green = 0;
    let mut blue = 0;
    unsafe { ffi::paperbox_theme_split_rgb(color, &mut red, &mut green, &mut blue) };
    (red, green, blue)
}

/// Validates stored EPUB custom CSS in its encoded form.
pub fn is_valid_epub_custom_css_base64(encoded: &str) -> bool {
    let bytes = encoded.as_bytes();
    let pointer = if bytes.is_empty() {
        ptr::null()
    } else {
        bytes.as_ptr().cast::<c_char>()
    };
    unsafe { ffi::paperbox_is_valid_epub_custom_css_base64(pointer, bytes.len()) }
}

/// Checks layer structure and bounds using the C API validator.
pub fn is_valid_layers_response(response: &LayersResponse) -> bool {
    let mut arena = RawArena::default();
    let raw = arena.layers_response(response);
    unsafe { ffi::paperbox_is_valid_layers_response(&raw) }
}

/// Selects a profile for the exact format, options, execution mode, and page count.
pub fn find_export_profile(
    formats: &[OutputFormatInfo],
    options: &ExportOptions,
    asynchronous: bool,
    page_count: i32,
) -> Result<ExportProfile> {
    let mut arena = RawArena::default();
    let raw_formats = arena.output_format_list(formats);
    let raw_options = arena.export_options(options);
    let mut output = zeroed::<ffi::paperbox_export_profile>();
    let mut error = new_error();
    let status = unsafe {
        ffi::paperbox_find_export_profile(
            &raw_formats,
            &raw_options,
            asynchronous,
            page_count,
            &mut output,
            &mut error.value,
        )
    };
    check_status(status, &error.value)?;
    Ok(from_raw_export_profile(&output))
}

/// Loads OCR boxes from the persistent cache. A miss returns `None`.
pub fn load_cached_ocr(
    root: &Path,
    document_hash: &str,
    page: i32,
    language: &str,
    dpi: i32,
) -> Option<Vec<TextBox>> {
    let root = cache_root(root)?;
    let document_hash = cstring(document_hash, "document hash").ok()?;
    let language = cstring(language, "language").ok()?;
    let mut output = RawOut::new(ffi::paperbox_text_box_list_clear);
    let loaded = unsafe {
        ffi::paperbox_load_cached_ocr(
            root.as_ptr(),
            document_hash.as_ptr(),
            page,
            language.as_ptr(),
            dpi,
            &mut output.value,
        )
    };
    if !loaded {
        return None;
    }
    Some(from_raw_text_box_list(&output.value))
}

/// Stores OCR boxes in the persistent cache. Line-ending markers are not persisted.
pub fn store_cached_ocr(
    root: &Path,
    document_hash: &str,
    page: i32,
    language: &str,
    dpi: i32,
    boxes: &[TextBox],
) -> bool {
    let Some(root) = cache_root(root) else {
        return false;
    };
    let Ok(document_hash) = cstring(document_hash, "document hash") else {
        return false;
    };
    let Ok(language) = cstring(language, "language") else {
        return false;
    };
    let mut arena = RawArena::default();
    let (boxes, box_count) = arena.text_boxes(boxes);
    unsafe {
        ffi::paperbox_store_cached_ocr(
            root.as_ptr(),
            document_hash.as_ptr(),
            page,
            language.as_ptr(),
            dpi,
            boxes,
            box_count,
        )
    }
}

/// Reports storage in the known cache trees.
pub fn measure_cache_usage(root: &Path) -> CacheUsage {
    let Some(root) = cache_root(root) else {
        return CacheUsage {
            errors: 1,
            ..CacheUsage::default()
        };
    };
    let raw = unsafe { ffi::paperbox_measure_cache_usage(root.as_ptr()) };
    from_raw_cache_usage(&raw)
}

/// Removes cached files in the selected trees and prunes empty subdirectories.
pub fn clear_caches(root: &Path, kind: CacheKind) -> CacheCleanup {
    let Some(root) = cache_root(root) else {
        return failed_cache_cleanup();
    };
    let raw = unsafe { ffi::paperbox_clear_caches(root.as_ptr(), kind.as_raw()) };
    from_raw_cache_cleanup(&raw)
}

/// Removes cached files whose modification time is at or before the cutoff.
pub fn prune_caches(root: &Path, cutoff_unix_milliseconds: i64) -> CacheCleanup {
    let Some(root) = cache_root(root) else {
        return failed_cache_cleanup();
    };
    let raw = unsafe { ffi::paperbox_prune_caches(root.as_ptr(), cutoff_unix_milliseconds) };
    from_raw_cache_cleanup(&raw)
}

/// Writes a diagnostic message through the native logger.
pub fn log_write(level: LogLevel, component: &str, message: &str) {
    let Ok(component) = cstring(component, "component") else {
        return;
    };
    let Ok(message) = cstring(message, "message") else {
        return;
    };
    unsafe { ffi::paperbox_log_write(level.as_raw(), component.as_ptr(), message.as_ptr()) }
}

impl SandboxStatus {
    /// True when a named platform and profile report at least one required,
    /// enforced protection and every required protection has an ID and is enforced.
    pub fn is_fully_hardened(&self) -> bool {
        let mut arena = RawArena::default();
        let raw = arena.sandbox_status(self);
        unsafe { ffi::paperbox_sandbox_status_is_fully_hardened(&raw) }
    }

    /// True when at least one required protection is enforced but the full check fails.
    pub fn is_partially_active(&self) -> bool {
        let mut arena = RawArena::default();
        let raw = arena.sandbox_status(self);
        unsafe { ffi::paperbox_sandbox_status_is_partially_active(&raw) }
    }
}
