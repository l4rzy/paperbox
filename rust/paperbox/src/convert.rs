// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

use crate::error::{Error, Result, Status};
use crate::ffi;
use crate::model::*;
use std::collections::BTreeMap;
use std::ffi::{CString, c_char};
use std::mem::MaybeUninit;
use std::path::{Path, PathBuf};
use std::ptr;
use std::slice;

pub(crate) fn zeroed<T>() -> T {
    // SAFETY: every FFI struct is plain C data whose all-zero representation is valid.
    unsafe { MaybeUninit::<T>::zeroed().assume_init() }
}

pub(crate) struct RawOut<T> {
    pub value: T,
    clear: unsafe extern "C" fn(*mut T),
}

impl<T> RawOut<T> {
    pub(crate) fn new(clear: unsafe extern "C" fn(*mut T)) -> Self {
        Self {
            value: zeroed(),
            clear,
        }
    }
}

impl<T> Drop for RawOut<T> {
    fn drop(&mut self) {
        // SAFETY: the output was initialized by the C API or zeroed by RawOut.
        unsafe { (self.clear)(&mut self.value) }
    }
}

pub(crate) fn new_error() -> RawOut<ffi::paperbox_error> {
    RawOut::new(ffi::paperbox_error_clear)
}

pub(crate) fn error_from_raw(error: &ffi::paperbox_error, fallback: Status) -> Error {
    let code = if error.code == ffi::PAPERBOX_STATUS_OK {
        fallback
    } else {
        Status::from_raw_error(error.code)
    };
    Error::new(code, copy_raw_string(error.message))
}

pub(crate) fn check_status(
    status: ffi::paperbox_status,
    error: &ffi::paperbox_error,
) -> Result<()> {
    if status == ffi::PAPERBOX_STATUS_OK {
        Ok(())
    } else {
        Err(error_from_raw(error, Status::from_raw_error(status)))
    }
}

pub(crate) fn take_output<T, R>(
    clear: unsafe extern "C" fn(*mut T),
    call: impl FnOnce(*mut T, *mut ffi::paperbox_error) -> ffi::paperbox_status,
    convert: impl FnOnce(&T) -> R,
) -> Result<R> {
    let mut output = RawOut::new(clear);
    let mut error = new_error();
    let status = call(&mut output.value, &mut error.value);
    check_status(status, &error.value)?;
    Ok(convert(&output.value))
}

pub(crate) fn call_status(
    call: impl FnOnce(*mut ffi::paperbox_error) -> ffi::paperbox_status,
) -> Result<()> {
    let mut error = new_error();
    let status = call(&mut error.value);
    check_status(status, &error.value)
}

pub(crate) fn take_plain<T, R>(
    call: impl FnOnce(*mut T, *mut ffi::paperbox_error) -> ffi::paperbox_status,
    convert: impl FnOnce(T) -> R,
) -> Result<R> {
    let mut output = zeroed::<T>();
    let mut error = new_error();
    let status = call(&mut output, &mut error.value);
    check_status(status, &error.value)?;
    Ok(convert(output))
}

pub(crate) fn take_optional_output<T, R>(
    clear: unsafe extern "C" fn(*mut T),
    call: impl FnOnce(*mut bool, *mut T, *mut ffi::paperbox_error) -> ffi::paperbox_status,
    convert: impl FnOnce(&T) -> R,
) -> Result<Option<R>> {
    let mut output = RawOut::new(clear);
    let mut present = false;
    let mut error = new_error();
    let status = call(&mut present, &mut output.value, &mut error.value);
    check_status(status, &error.value)?;
    if present {
        Ok(Some(convert(&output.value)))
    } else {
        Ok(None)
    }
}

pub(crate) fn cstring(value: &str, name: &str) -> Result<CString> {
    CString::new(value)
        .map_err(|_| Error::invalid_request(format!("{name} contains an embedded NUL")))
}

pub(crate) fn path_cstring(path: &Path, name: &str) -> Result<CString> {
    CString::new(path.as_os_str().as_encoded_bytes())
        .map_err(|_| Error::invalid_request(format!("{name} contains an embedded NUL")))
}

pub(crate) fn raw_str(value: &str) -> ffi::paperbox_string {
    raw_byte_str(value.as_bytes())
}

pub(crate) fn raw_byte_str(value: &[u8]) -> ffi::paperbox_string {
    if value.is_empty() {
        ffi::paperbox_string {
            data: ptr::null(),
            length: 0,
        }
    } else {
        ffi::paperbox_string {
            data: value.as_ptr().cast::<c_char>(),
            length: value.len(),
        }
    }
}

pub(crate) fn raw_bytes(value: &[u8]) -> ffi::paperbox_bytes {
    if value.is_empty() {
        ffi::paperbox_bytes {
            data: ptr::null(),
            length: 0,
        }
    } else {
        ffi::paperbox_bytes {
            data: value.as_ptr(),
            length: value.len(),
        }
    }
}

pub(crate) fn raw_timestamp(value: Timestamp) -> ffi::paperbox_timestamp {
    ffi::paperbox_timestamp {
        valid: value.valid,
        unix_milliseconds: value.unix_milliseconds,
    }
}

pub(crate) fn copy_raw_string(value: ffi::paperbox_string) -> String {
    if value.length == 0 || value.data.is_null() {
        return String::new();
    }
    // SAFETY: the C API guarantees non-null data for a non-zero length.
    let bytes = unsafe { slice::from_raw_parts(value.data.cast::<u8>(), value.length) };
    String::from_utf8_lossy(bytes).into_owned()
}

pub(crate) fn copy_raw_bytes(value: ffi::paperbox_bytes) -> Vec<u8> {
    if value.length == 0 || value.data.is_null() {
        return Vec::new();
    }
    // SAFETY: the C API guarantees non-null data for a non-zero length.
    unsafe { slice::from_raw_parts(value.data, value.length) }.to_vec()
}

unsafe fn raw_slice<'a, T>(items: *const T, length: usize) -> &'a [T] {
    if length == 0 || items.is_null() {
        &[]
    } else {
        // SAFETY: caller guarantees a valid array of `length` items for the returned lifetime.
        unsafe { slice::from_raw_parts(items, length) }
    }
}

pub(crate) fn raw_point(value: Point) -> ffi::paperbox_point {
    ffi::paperbox_point {
        x: value.x,
        y: value.y,
    }
}

fn raw_quad(value: Quad) -> ffi::paperbox_quad {
    ffi::paperbox_quad {
        upper_left: raw_point(value.upper_left),
        upper_right: raw_point(value.upper_right),
        lower_right: raw_point(value.lower_right),
        lower_left: raw_point(value.lower_left),
    }
}

fn raw_normalized_rect(value: NormalizedRect) -> ffi::paperbox_normalized_rect {
    ffi::paperbox_normalized_rect {
        left: value.left,
        top: value.top,
        right: value.right,
        bottom: value.bottom,
    }
}

fn raw_render_tile(value: RenderTile) -> ffi::paperbox_render_tile {
    ffi::paperbox_render_tile {
        x: value.x,
        y: value.y,
        width: value.width,
        height: value.height,
    }
}

pub(crate) fn raw_page_render_request(
    value: &PageRenderRequest,
) -> ffi::paperbox_page_render_request {
    ffi::paperbox_page_render_request {
        page: value.page,
        width: value.width,
        height: value.height,
        has_tile: value.tile.is_some(),
        tile: value.tile.map_or_else(zeroed, raw_render_tile),
        include_links: value.include_links,
        has_document_epoch: value.document_epoch.is_some(),
        document_epoch: value.document_epoch.unwrap_or(0),
    }
}

fn raw_export_profile(value: &ExportProfile) -> ffi::paperbox_export_profile {
    ffi::paperbox_export_profile {
        id: value.id.as_raw(),
        representation: value.representation as ffi::paperbox_export_representation,
        content: value.content as ffi::paperbox_export_content,
        supported_flags: value.supported_flags.bits(),
        includes_unsaved_changes: value.includes_unsaved_changes,
        synchronous: value.synchronous,
        asynchronous: value.asynchronous,
        cancellation: value.cancellation as ffi::paperbox_export_cancellation,
    }
}

pub(crate) fn raw_set_layer_request(value: &SetLayerRequest) -> ffi::paperbox_set_layer_request {
    ffi::paperbox_set_layer_request {
        generation: value.generation,
        id: value.id,
        selected: value.selected,
    }
}

#[derive(Default)]
pub(crate) struct RawArena {
    buffers: Vec<Vec<u8>>,
    strings: Vec<String>,
    string_lists: Vec<Vec<ffi::paperbox_string>>,
    i32_lists: Vec<Vec<i32>>,
    text_boxes: Vec<Vec<ffi::paperbox_text_box>>,
    points: Vec<Vec<ffi::paperbox_point>>,
    point_lists: Vec<Vec<ffi::paperbox_point_list>>,
    quads: Vec<Vec<ffi::paperbox_quad>>,
    values: Vec<Vec<ffi::paperbox_value>>,
    value_objects: Vec<Vec<ffi::paperbox_value_object_entry>>,
    export_profiles: Vec<Vec<ffi::paperbox_export_profile>>,
    output_formats: Vec<Vec<ffi::paperbox_output_format_info>>,
    layer_entries: Vec<Vec<ffi::paperbox_layer_entry>>,
    protections: Vec<Vec<ffi::paperbox_protection_status>>,
}

impl RawArena {
    pub(crate) fn string(&mut self, value: &str) -> ffi::paperbox_string {
        let owned = value.to_owned();
        let raw = raw_str(&owned);
        self.strings.push(owned);
        raw
    }

    pub(crate) fn path_string(&mut self, value: &Path) -> ffi::paperbox_string {
        let owned = value.as_os_str().as_encoded_bytes().to_vec();
        let raw = raw_byte_str(&owned);
        self.buffers.push(owned);
        raw
    }

    pub(crate) fn bytes(&mut self, value: &[u8]) -> ffi::paperbox_bytes {
        let owned = value.to_vec();
        let raw = raw_bytes(&owned);
        self.buffers.push(owned);
        raw
    }

    pub(crate) fn store_strings(
        &mut self,
        values: Vec<ffi::paperbox_string>,
    ) -> ffi::paperbox_string_list {
        if values.is_empty() {
            return ffi::paperbox_string_list {
                items: ptr::null_mut(),
                length: 0,
            };
        }
        let length = values.len();
        let items = values.as_ptr().cast_mut();
        self.string_lists.push(values);
        ffi::paperbox_string_list { items, length }
    }

    pub(crate) fn string_list(&mut self, values: &[String]) -> ffi::paperbox_string_list {
        if values.is_empty() {
            return ffi::paperbox_string_list {
                items: ptr::null_mut(),
                length: 0,
            };
        }
        let mut raw = Vec::with_capacity(values.len());
        for value in values {
            raw.push(self.string(value));
        }
        self.store_strings(raw)
    }

    pub(crate) fn i32_list(&mut self, values: &[i32]) -> ffi::paperbox_i32_list {
        if values.is_empty() {
            return ffi::paperbox_i32_list {
                items: ptr::null_mut(),
                length: 0,
            };
        }
        let owned = values.to_vec();
        let items = owned.as_ptr().cast_mut();
        let length = owned.len();
        self.i32_lists.push(owned);
        ffi::paperbox_i32_list { items, length }
    }

    pub(crate) fn text_boxes(
        &mut self,
        values: &[TextBox],
    ) -> (*const ffi::paperbox_text_box, usize) {
        if values.is_empty() {
            return (ptr::null(), 0);
        }
        let mut raw = Vec::with_capacity(values.len());
        for value in values {
            raw.push(ffi::paperbox_text_box {
                text: self.string(&value.text),
                left: value.left,
                top: value.top,
                right: value.right,
                bottom: value.bottom,
                end_of_line: value.end_of_line,
            });
        }
        let length = raw.len();
        let items = raw.as_ptr();
        self.text_boxes.push(raw);
        (items, length)
    }

    pub(crate) fn points(&mut self, values: &[Point]) -> ffi::paperbox_point_list {
        if values.is_empty() {
            return ffi::paperbox_point_list {
                items: ptr::null_mut(),
                length: 0,
            };
        }
        let owned: Vec<_> = values.iter().copied().map(raw_point).collect();
        let items = owned.as_ptr().cast_mut();
        let length = owned.len();
        self.points.push(owned);
        ffi::paperbox_point_list { items, length }
    }

    pub(crate) fn point_lists(&mut self, values: &[Vec<Point>]) -> ffi::paperbox_point_list_list {
        if values.is_empty() {
            return ffi::paperbox_point_list_list {
                items: ptr::null_mut(),
                length: 0,
            };
        }
        let mut raw = Vec::with_capacity(values.len());
        for path in values {
            raw.push(self.points(path));
        }
        let items = raw.as_ptr().cast_mut();
        let length = raw.len();
        self.point_lists.push(raw);
        ffi::paperbox_point_list_list { items, length }
    }

    pub(crate) fn quads(&mut self, values: &[Quad]) -> ffi::paperbox_quad_list {
        if values.is_empty() {
            return ffi::paperbox_quad_list {
                items: ptr::null_mut(),
                length: 0,
            };
        }
        let owned: Vec<_> = values.iter().copied().map(raw_quad).collect();
        let items = owned.as_ptr().cast_mut();
        let length = owned.len();
        self.quads.push(owned);
        ffi::paperbox_quad_list { items, length }
    }

    pub(crate) fn value(&mut self, value: &Value) -> ffi::paperbox_value {
        let mut raw = zeroed::<ffi::paperbox_value>();
        match value {
            Value::Null => raw.kind = ffi::PAPERBOX_VALUE_KIND_NULL,
            Value::Bool(inner) => {
                raw.kind = ffi::PAPERBOX_VALUE_KIND_BOOL;
                raw.data.boolean = *inner;
            }
            Value::Integer(inner) => {
                raw.kind = ffi::PAPERBOX_VALUE_KIND_INTEGER;
                raw.data.integer = *inner;
            }
            Value::Double(inner) => {
                raw.kind = ffi::PAPERBOX_VALUE_KIND_DOUBLE;
                raw.data.number = *inner;
            }
            Value::String(inner) => {
                raw.kind = ffi::PAPERBOX_VALUE_KIND_STRING;
                raw.data.string = self.string(inner);
            }
            Value::Bytes(inner) => {
                raw.kind = ffi::PAPERBOX_VALUE_KIND_BYTES;
                raw.data.bytes = self.bytes(inner);
            }
            Value::Array(inner) => {
                raw.kind = ffi::PAPERBOX_VALUE_KIND_ARRAY;
                if !inner.is_empty() {
                    let mut items = Vec::with_capacity(inner.len());
                    for item in inner {
                        items.push(self.value(item));
                    }
                    let length = items.len();
                    let pointer = items.as_ptr().cast_mut();
                    self.values.push(items);
                    raw.data.array = ffi::paperbox_value_list {
                        items: pointer,
                        length,
                    };
                }
            }
            Value::Object(inner) => {
                raw.kind = ffi::PAPERBOX_VALUE_KIND_OBJECT;
                raw.data.object = self.value_object(inner);
            }
        }
        raw
    }

    pub(crate) fn value_object(
        &mut self,
        value: &BTreeMap<String, Value>,
    ) -> ffi::paperbox_value_object_list {
        if value.is_empty() {
            return ffi::paperbox_value_object_list {
                items: ptr::null_mut(),
                length: 0,
            };
        }
        let mut entries = Vec::with_capacity(value.len());
        for (key, item) in value {
            let raw_key = self.string(key);
            let raw_value = self.value(item);
            entries.push(ffi::paperbox_value_object_entry {
                key: raw_key,
                value: raw_value,
            });
        }
        let length = entries.len();
        let items = entries.as_ptr().cast_mut();
        self.value_objects.push(entries);
        ffi::paperbox_value_object_list { items, length }
    }

    pub(crate) fn form_value(&mut self, value: &FormValue) -> ffi::paperbox_form_value {
        match value {
            FormValue::Text(text) => ffi::paperbox_form_value {
                kind: ffi::PAPERBOX_FORM_VALUE_KIND_TEXT,
                data: ffi::paperbox_form_value_data {
                    text: ffi::paperbox_form_text_value {
                        text: self.string(text),
                    },
                },
            },
            FormValue::Check(checked) => ffi::paperbox_form_value {
                kind: ffi::PAPERBOX_FORM_VALUE_KIND_CHECK,
                data: ffi::paperbox_form_value_data {
                    check: ffi::paperbox_form_check_value { checked: *checked },
                },
            },
            FormValue::ChoiceSelection(indices) => {
                let selected_indices = self.i32_list(indices);
                ffi::paperbox_form_value {
                    kind: ffi::PAPERBOX_FORM_VALUE_KIND_CHOICE_SELECTION,
                    data: ffi::paperbox_form_value_data {
                        choice_selection: ffi::paperbox_form_choice_selection { selected_indices },
                    },
                }
            }
            FormValue::ChoiceCustomText(text) => ffi::paperbox_form_value {
                kind: ffi::PAPERBOX_FORM_VALUE_KIND_CHOICE_CUSTOM_TEXT,
                data: ffi::paperbox_form_value_data {
                    choice_custom_text: ffi::paperbox_form_choice_custom_text {
                        text: self.string(text),
                    },
                },
            },
        }
    }
    pub(crate) fn path_string_list(&mut self, values: &[PathBuf]) -> ffi::paperbox_string_list {
        if values.is_empty() {
            return ffi::paperbox_string_list {
                items: ptr::null_mut(),
                length: 0,
            };
        }
        let mut raw = Vec::with_capacity(values.len());
        for value in values {
            raw.push(self.path_string(value));
        }
        self.store_strings(raw)
    }

    pub(crate) fn launch_options(&mut self, value: &LaunchOptions) -> ffi::paperbox_launch_options {
        let binary = self.path_string(&value.binary);
        let tess_data_directories = self.path_string_list(&value.tess_data_directories);
        let cache_root = self.path_string(&value.cache_root);
        let bubblewrap = self.path_string(&value.bubblewrap);
        ffi::paperbox_launch_options {
            binary,
            tess_data_directories,
            cache_root,
            bubblewrap,
        }
    }

    pub(crate) fn open_options(&mut self, value: &OpenOptions) -> ffi::paperbox_open_options {
        let password = self.string(&value.password);
        ffi::paperbox_open_options {
            r#type: value.r#type.as_raw(),
            password,
        }
    }

    pub(crate) fn epub_layout_settings(
        &mut self,
        value: &EpubLayoutSettings,
    ) -> ffi::paperbox_epub_layout_settings {
        let custom_css_base64 = self.string(&value.custom_css_base64);
        ffi::paperbox_epub_layout_settings {
            font_size: value.font_size,
            line_spacing: value.line_spacing.as_raw(),
            page_size: value.page_size.as_raw(),
            font_family: value.font_family.as_raw(),
            ignore_builtin_css: value.ignore_builtin_css,
            custom_css_base64,
        }
    }

    pub(crate) fn document_settings(
        &mut self,
        value: &DocumentSettings,
    ) -> ffi::paperbox_document_settings {
        let epub = self.epub_layout_settings(&value.epub);
        ffi::paperbox_document_settings {
            graphics_antialiasing: value.graphics_antialiasing,
            text_antialiasing: value.text_antialiasing,
            image_quality: value.image_quality,
            interpolate_images: value.interpolate_images,
            memory_cache_bytes: value.memory_cache_bytes,
            idle_trim_aggressiveness: value.idle_trim_aggressiveness,
            paper_color_rgb: value.paper_color_rgb,
            epub,
            form_javascript_enabled: value.form_javascript_enabled,
            overprint_simulation: value.overprint_simulation,
            document_theme: value.document_theme.as_raw(),
        }
    }

    pub(crate) fn annotation_appearance(
        &mut self,
        value: &AnnotationAppearance,
    ) -> ffi::paperbox_annotation_appearance {
        let icon = self.string(&value.icon);
        let font_name = self.string(&value.font_name);
        ffi::paperbox_annotation_appearance {
            icon,
            font_name,
            font_size: value.font_size,
            text_color: value.text_color,
            border_width: value.border_width,
            alignment: value.alignment,
        }
    }

    pub(crate) fn annotation_style(
        &mut self,
        value: &AnnotationStyle,
    ) -> ffi::paperbox_annotation_style {
        let mut raw = zeroed::<ffi::paperbox_annotation_style>();
        if let Some(appearance) = &value.appearance {
            raw.has_appearance = true;
            raw.appearance = self.annotation_appearance(appearance);
        }
        if let Some(border_width) = value.border_width {
            raw.has_border_width = true;
            raw.border_width = border_width;
        }
        if let Some(interior_color) = value.interior_color {
            raw.has_interior_color = true;
            raw.interior_color = interior_color;
        }
        if let Some(intent) = value.intent {
            raw.has_intent = true;
            raw.intent = intent.as_raw();
        }
        if let Some(first_line_ending) = value.first_line_ending {
            raw.has_first_line_ending = true;
            raw.first_line_ending = first_line_ending.as_raw();
        }
        if let Some(last_line_ending) = value.last_line_ending {
            raw.has_last_line_ending = true;
            raw.last_line_ending = last_line_ending.as_raw();
        }
        if let Some(closed) = value.closed {
            raw.has_closed = true;
            raw.closed = closed;
        }
        raw
    }

    pub(crate) fn annotation_extras(
        &mut self,
        value: &AnnotationExtras,
    ) -> ffi::paperbox_annotation_extras {
        let points = self.points(&value.points);
        let quads = self.quads(&value.quads);
        let ink_paths = self.point_lists(&value.ink_paths);
        let callout = self.points(&value.callout);
        let style = self.annotation_style(&value.style);
        let extension = self.value_object(&value.extension);
        let has_stamp_image = value.stamp_image.is_some();
        let stamp_image = value
            .stamp_image
            .as_deref()
            .map_or_else(|| raw_bytes(&[]), raw_bytes);
        ffi::paperbox_annotation_extras {
            points,
            quads,
            ink_paths,
            callout,
            style,
            caret_symbol_p: value.caret_symbol_p,
            extension,
            has_stamp_image,
            stamp_image,
        }
    }

    pub(crate) fn annotation(&mut self, value: &Annotation) -> ffi::paperbox_annotation {
        let uuid = self.string(&value.uuid);
        let contents = self.string(&value.contents);
        let author = self.string(&value.author);
        let extras = self.annotation_extras(&value.extras);
        let handle = self.string(&value.handle);
        ffi::paperbox_annotation {
            subtype: value.subtype.as_raw(),
            uuid,
            x0: value.x0,
            y0: value.y0,
            x1: value.x1,
            y1: value.y1,
            contents,
            author,
            creation_date: raw_timestamp(value.creation_date),
            modification_date: raw_timestamp(value.modification_date),
            color: value.color,
            flags: value.flags.bits(),
            extras,
            native_index: value.native_index,
            pdf_object_number: value.pdf_object_number,
            handle,
        }
    }

    pub(crate) fn export_profile_list(
        &mut self,
        values: &[ExportProfile],
    ) -> ffi::paperbox_export_profile_list {
        if values.is_empty() {
            return ffi::paperbox_export_profile_list {
                items: ptr::null_mut(),
                length: 0,
            };
        }
        let mut raw = Vec::with_capacity(values.len());
        for value in values {
            raw.push(raw_export_profile(value));
        }
        let length = raw.len();
        let items = raw.as_ptr().cast_mut();
        self.export_profiles.push(raw);
        ffi::paperbox_export_profile_list { items, length }
    }

    pub(crate) fn output_format_list(
        &mut self,
        values: &[OutputFormatInfo],
    ) -> ffi::paperbox_output_format_list {
        if values.is_empty() {
            return ffi::paperbox_output_format_list {
                items: ptr::null_mut(),
                length: 0,
            };
        }
        let mut raw = Vec::with_capacity(values.len());
        for value in values {
            let id = self.string(&value.id);
            let mime_type = self.string(&value.mime_type);
            let extensions = self.string_list(&value.extensions);
            let profiles = self.export_profile_list(&value.profiles);
            raw.push(ffi::paperbox_output_format_info {
                id,
                mime_type,
                extensions,
                profiles,
            });
        }
        let length = raw.len();
        let items = raw.as_ptr().cast_mut();
        self.output_formats.push(raw);
        ffi::paperbox_output_format_list { items, length }
    }

    pub(crate) fn export_options(&mut self, value: &ExportOptions) -> ffi::paperbox_export_options {
        let format_id = self.string(&value.format_id);
        let pages = self.i32_list(&value.pages);
        ffi::paperbox_export_options {
            format_id,
            profile_id: value.profile_id.as_raw(),
            pages,
            flags: value.flags.bits(),
        }
    }

    pub(crate) fn layer_entry(&mut self, value: &LayerEntry) -> ffi::paperbox_layer_entry {
        let name = self.string(&value.name);
        ffi::paperbox_layer_entry {
            id: value.id,
            depth: value.depth,
            name,
            r#type: value.r#type as ffi::paperbox_layer_type,
            selected: value.selected,
            locked: value.locked,
        }
    }

    pub(crate) fn layers_response(
        &mut self,
        value: &LayersResponse,
    ) -> ffi::paperbox_layers_response {
        if value.entries.is_empty() {
            return ffi::paperbox_layers_response {
                generation: value.generation,
                entries: ffi::paperbox_layer_entry_list {
                    items: ptr::null_mut(),
                    length: 0,
                },
            };
        }
        let mut entries = Vec::with_capacity(value.entries.len());
        for entry in &value.entries {
            entries.push(self.layer_entry(entry));
        }
        let length = entries.len();
        let items = entries.as_ptr().cast_mut();
        self.layer_entries.push(entries);
        ffi::paperbox_layers_response {
            generation: value.generation,
            entries: ffi::paperbox_layer_entry_list { items, length },
        }
    }

    pub(crate) fn protection_status(
        &mut self,
        value: &ProtectionStatus,
    ) -> ffi::paperbox_protection_status {
        let id = self.string(&value.id);
        let version = self.string(&value.version);
        let diagnostic = self.string(&value.diagnostic);
        ffi::paperbox_protection_status {
            id,
            category: value.category as ffi::paperbox_protection_category,
            state: value.state as ffi::paperbox_protection_state,
            required: value.required,
            version,
            diagnostic,
        }
    }

    pub(crate) fn sandbox_status(&mut self, value: &SandboxStatus) -> ffi::paperbox_sandbox_status {
        let platform = self.string(&value.platform);
        let profile = self.string(&value.profile);
        let mut protections = Vec::with_capacity(value.protections.len());
        for protection in &value.protections {
            protections.push(self.protection_status(protection));
        }
        let protection_items = if protections.is_empty() {
            ptr::null_mut()
        } else {
            protections.as_ptr().cast_mut()
        };
        let protection_length = protections.len();
        if !protections.is_empty() {
            self.protections.push(protections);
        }
        let diagnostics = self.string_list(&value.diagnostics);
        ffi::paperbox_sandbox_status {
            platform,
            profile,
            protections: ffi::paperbox_protection_status_list {
                items: protection_items,
                length: protection_length,
            },
            diagnostics,
        }
    }

    pub(crate) fn signature_appearance(
        &mut self,
        value: &SignatureAppearance,
    ) -> ffi::paperbox_signature_appearance {
        let reason = self.string(&value.reason);
        let location = self.string(&value.location);
        let signing_display_date = self.string(&value.signing_display_date);
        let background_image = self.bytes(&value.background_image);
        let emblem_image = self.bytes(&value.emblem_image);
        ffi::paperbox_signature_appearance {
            elements: value.elements.bits(),
            reason,
            location,
            signing_epoch_seconds: value.signing_epoch_seconds,
            signing_display_date,
            background_image,
            draw_border: value.draw_border,
            emblem_image,
        }
    }

    pub(crate) fn sign_options(&mut self, value: &SignOptions) -> ffi::paperbox_sign_options {
        let certificate_nickname = self.string(&value.certificate_nickname);
        let certificate_subject_common_name = self.string(&value.certificate_subject_common_name);
        let appearance = self.signature_appearance(&value.appearance);
        ffi::paperbox_sign_options {
            page: value.page,
            rectangle: raw_normalized_rect(value.rectangle),
            certificate_nickname,
            certificate_subject_common_name,
            existing_field_object_number: value.existing_field_object_number,
            appearance,
        }
    }

    pub(crate) fn form_update_request(
        &mut self,
        value: &FormUpdateRequest,
    ) -> ffi::paperbox_form_update_request {
        let handle = self.string(&value.handle);
        let form_value = self.form_value(&value.value);
        ffi::paperbox_form_update_request {
            handle,
            value: form_value,
        }
    }

    pub(crate) fn form_reset_request(
        &mut self,
        value: &FormResetRequest,
    ) -> ffi::paperbox_form_reset_request {
        let handle = self.string(&value.handle);
        ffi::paperbox_form_reset_request { handle }
    }

    pub(crate) fn form_button_click_request(
        &mut self,
        value: &FormButtonClickRequest,
    ) -> ffi::paperbox_form_button_click_request {
        let handle = self.string(&value.handle);
        ffi::paperbox_form_button_click_request { handle }
    }
}

pub(crate) fn from_raw_point(value: &ffi::paperbox_point) -> Point {
    Point {
        x: value.x,
        y: value.y,
    }
}

fn from_raw_points(value: &ffi::paperbox_point_list) -> Vec<Point> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_point).collect()
}

fn from_raw_point_lists(value: &ffi::paperbox_point_list_list) -> Vec<Vec<Point>> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_points).collect()
}

fn from_raw_quad(value: &ffi::paperbox_quad) -> Quad {
    Quad {
        upper_left: from_raw_point(&value.upper_left),
        upper_right: from_raw_point(&value.upper_right),
        lower_right: from_raw_point(&value.lower_right),
        lower_left: from_raw_point(&value.lower_left),
    }
}

fn from_raw_quads(value: &ffi::paperbox_quad_list) -> Vec<Quad> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_quad).collect()
}

fn from_raw_i32_list(value: &ffi::paperbox_i32_list) -> Vec<i32> {
    unsafe { raw_slice(value.items.cast_const(), value.length) }.to_vec()
}

fn from_raw_i64_list(value: &ffi::paperbox_i64_list) -> Vec<i64> {
    unsafe { raw_slice(value.items.cast_const(), value.length) }.to_vec()
}

fn from_raw_string_list(value: &ffi::paperbox_string_list) -> Vec<String> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(|item| copy_raw_string(*item)).collect()
}

fn from_raw_timestamp(value: &ffi::paperbox_timestamp) -> Timestamp {
    Timestamp {
        valid: value.valid,
        unix_milliseconds: value.unix_milliseconds,
    }
}

fn from_raw_normalized_rect(value: &ffi::paperbox_normalized_rect) -> NormalizedRect {
    NormalizedRect {
        left: value.left,
        top: value.top,
        right: value.right,
        bottom: value.bottom,
    }
}

fn from_raw_viewport(value: &ffi::paperbox_viewport) -> Viewport {
    Viewport {
        page: value.page,
        normalized_x: value.normalized_x,
        normalized_y: value.normalized_y,
        coordinate_mask: value.coordinate_mask,
    }
}

pub(crate) fn from_raw_resolved_link(value: &ffi::paperbox_resolved_link) -> ResolvedLink {
    ResolvedLink {
        external: value.external,
        uri: copy_raw_string(value.uri),
        viewport: from_raw_viewport(&value.viewport),
        valid: value.valid,
    }
}

fn from_raw_link(value: &ffi::paperbox_link) -> Link {
    Link {
        left: value.left,
        top: value.top,
        right: value.right,
        bottom: value.bottom,
        target: from_raw_resolved_link(&value.target),
    }
}

fn from_raw_link_list(value: &ffi::paperbox_link_list) -> Vec<Link> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_link).collect()
}

pub(crate) fn from_raw_text_box(value: &ffi::paperbox_text_box) -> TextBox {
    TextBox {
        text: copy_raw_string(value.text),
        left: value.left,
        top: value.top,
        right: value.right,
        bottom: value.bottom,
        end_of_line: value.end_of_line,
    }
}

pub(crate) fn from_raw_text_box_list(value: &ffi::paperbox_text_box_list) -> Vec<TextBox> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_text_box).collect()
}

pub(crate) fn from_raw_ocr_result(value: &ffi::paperbox_ocr_result) -> OcrResult {
    OcrResult {
        status: OcrStatus::from_raw(value.status),
        boxes: from_raw_text_box_list(&value.boxes),
    }
}

fn from_raw_font(value: &ffi::paperbox_font) -> Font {
    Font {
        name: copy_raw_string(value.name),
        file: copy_raw_string(value.file),
        r#type: FontType::from_raw(value.r#type),
        embed_type: FontEmbedType::from_raw(value.embed_type),
    }
}

pub(crate) fn from_raw_font_list(value: &ffi::paperbox_font_list) -> Vec<Font> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_font).collect()
}

fn from_raw_embedded_file(value: &ffi::paperbox_embedded_file) -> EmbeddedFile {
    EmbeddedFile {
        name: copy_raw_string(value.name),
        description: copy_raw_string(value.description),
        size: value.size,
        creation_date: from_raw_timestamp(&value.creation_date),
        modification_date: from_raw_timestamp(&value.modification_date),
        data: copy_raw_bytes(value.data),
        content_too_large: value.content_too_large,
    }
}

pub(crate) fn from_raw_embedded_file_list(
    value: &ffi::paperbox_embedded_file_list,
) -> Vec<EmbeddedFile> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_embedded_file).collect()
}

fn from_raw_page_geometry(value: &ffi::paperbox_page_geometry) -> PageGeometry {
    PageGeometry {
        width_points: value.width_points,
        height_points: value.height_points,
        duration: value.duration,
        label: copy_raw_string(value.label),
    }
}

fn from_raw_document_capabilities(
    value: &ffi::paperbox_document_capabilities,
) -> DocumentCapabilities {
    DocumentCapabilities {
        save_changes: value.save_changes,
        edit_annotations: value.edit_annotations,
        sign: value.sign,
        layers: value.layers,
    }
}

fn from_raw_metadata_entry(value: &ffi::paperbox_metadata_entry) -> MetadataEntry {
    MetadataEntry {
        key: copy_raw_string(value.key),
        value: copy_raw_string(value.value),
    }
}

fn from_raw_metadata_entries(value: &ffi::paperbox_metadata_entry_list) -> Vec<MetadataEntry> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_metadata_entry).collect()
}

pub(crate) fn from_raw_document_metadata(
    value: &ffi::paperbox_document_metadata,
) -> DocumentMetadata {
    DocumentMetadata {
        values: from_raw_metadata_entries(&value.values),
        page_count: value.page_count,
        mime_type: copy_raw_string(value.mime_type),
        capabilities: from_raw_document_capabilities(&value.capabilities),
    }
}

fn from_raw_outline_node(value: &ffi::paperbox_outline_node) -> OutlineNode {
    OutlineNode {
        title: copy_raw_string(value.title),
        open: value.open,
        link: from_raw_resolved_link(&value.link),
        children: from_raw_outline_nodes(&value.children),
    }
}

pub(crate) fn from_raw_outline_nodes(value: &ffi::paperbox_outline_node_list) -> Vec<OutlineNode> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_outline_node).collect()
}

fn from_raw_certificate(value: &ffi::paperbox_certificate) -> Option<Certificate> {
    if value.null {
        return None;
    }
    Some(Certificate {
        version: value.version,
        serial_number: copy_raw_bytes(value.serial_number),
        issuer_common_name: copy_raw_string(value.issuer_common_name),
        issuer_distinguished_name: copy_raw_string(value.issuer_distinguished_name),
        issuer_email: copy_raw_string(value.issuer_email),
        issuer_organization: copy_raw_string(value.issuer_organization),
        subject_common_name: copy_raw_string(value.subject_common_name),
        subject_distinguished_name: copy_raw_string(value.subject_distinguished_name),
        subject_email: copy_raw_string(value.subject_email),
        subject_organization: copy_raw_string(value.subject_organization),
        nickname: copy_raw_string(value.nickname),
        validity_start: from_raw_timestamp(&value.validity_start),
        validity_end: from_raw_timestamp(&value.validity_end),
        key_usage: value.key_usage,
        public_key: copy_raw_bytes(value.public_key),
        public_key_type: PublicKeyAlgorithm::from_raw(value.public_key_type),
        public_key_strength: value.public_key_strength,
        self_signed: value.self_signed,
        der: copy_raw_bytes(value.der),
    })
}

fn from_raw_signature_field(value: &ffi::paperbox_signature_field) -> SignatureField {
    SignatureField {
        page: value.page,
        object_number: value.object_number,
        partial_name: copy_raw_string(value.partial_name),
        fully_qualified_name: copy_raw_string(value.fully_qualified_name),
        read_only: value.read_only,
        visible: value.visible,
        signer_name: copy_raw_string(value.signer_name),
        signer_subject_dn: copy_raw_string(value.signer_subject_dn),
        reason: copy_raw_string(value.reason),
        location: copy_raw_string(value.location),
        signing_time: from_raw_timestamp(&value.signing_time),
        sub_filter: copy_raw_string(value.sub_filter),
        left: value.left,
        top: value.top,
        right: value.right,
        bottom: value.bottom,
        signature_status: SignatureStatus::from_raw(value.signature_status),
        certificate_status: CertificateStatus::from_raw(value.certificate_status),
        certificate_status_at_signing_time: CertificateStatus::from_raw(
            value.certificate_status_at_signing_time,
        ),
        certificate_status_current: CertificateStatus::from_raw(value.certificate_status_current),
        certificate_validation_time: from_raw_timestamp(&value.certificate_validation_time),
        has_trusted_timestamp: value.has_trusted_timestamp,
        hash_algorithm: HashAlgorithm::from_raw(value.hash_algorithm),
        certificate: from_raw_certificate(&value.certificate),
        byte_range: from_raw_i64_list(&value.byte_range),
        cms_signature: copy_raw_bytes(value.cms_signature),
        signs_total_document: value.signs_total_document,
        signed_field: value.signed_field,
    }
}

fn from_raw_signature_fields(value: &ffi::paperbox_signature_field_list) -> Vec<SignatureField> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_signature_field).collect()
}

fn from_raw_form_field(value: &ffi::paperbox_form_field) -> FormField {
    FormField {
        handle: copy_raw_string(value.handle),
        page: value.page,
        pdf_object_number: value.pdf_object_number,
        field_object_number: value.field_object_number,
        r#type: FormFieldType::from_raw(value.r#type),
        partial_name: copy_raw_string(value.partial_name),
        ui_name: copy_raw_string(value.ui_name),
        fully_qualified_name: copy_raw_string(value.fully_qualified_name),
        group_name: copy_raw_string(value.group_name),
        rectangle: from_raw_normalized_rect(&value.rectangle),
        read_only: value.read_only,
        visible: value.visible,
        printable: value.printable,
        text: copy_raw_string(value.text),
        maximum_length: value.maximum_length,
        multiline: value.multiline,
        password: value.password,
        format_hint: copy_raw_string(value.format_hint),
        checked: value.checked,
        on_state: copy_raw_string(value.on_state),
        no_toggle_to_off: value.no_toggle_to_off,
        radios_in_unison: value.radios_in_unison,
        button_caption: copy_raw_string(value.button_caption),
        push_button_action: FormPushButtonAction::from_raw(value.push_button_action),
        choices: from_raw_string_list(&value.choices),
        export_values: from_raw_string_list(&value.export_values),
        current_choices: from_raw_i32_list(&value.current_choices),
        editable_combo: value.editable_combo,
        multi_select: value.multi_select,
    }
}

fn from_raw_form_fields(value: &ffi::paperbox_form_field_list) -> Vec<FormField> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_form_field).collect()
}

fn from_raw_form_value(value: &ffi::paperbox_form_value) -> FormValue {
    match value.kind {
        ffi::PAPERBOX_FORM_VALUE_KIND_TEXT => {
            FormValue::Text(copy_raw_string(unsafe { value.data.text.text }))
        }
        ffi::PAPERBOX_FORM_VALUE_KIND_CHECK => {
            FormValue::Check(unsafe { value.data.check.checked })
        }
        ffi::PAPERBOX_FORM_VALUE_KIND_CHOICE_SELECTION => {
            FormValue::ChoiceSelection(from_raw_i32_list(unsafe {
                &value.data.choice_selection.selected_indices
            }))
        }
        ffi::PAPERBOX_FORM_VALUE_KIND_CHOICE_CUSTOM_TEXT => {
            FormValue::ChoiceCustomText(copy_raw_string(unsafe {
                value.data.choice_custom_text.text
            }))
        }
        _ => FormValue::default(),
    }
}

fn from_raw_form_field_state(value: &ffi::paperbox_form_field_state) -> FormFieldState {
    FormFieldState {
        handle: copy_raw_string(value.handle),
        value: from_raw_form_value(&value.value),
    }
}

pub(crate) fn from_raw_form_update_response(
    value: &ffi::paperbox_form_update_response,
) -> FormUpdateResponse {
    let fields = unsafe {
        raw_slice(
            value.affected_fields.items.cast_const(),
            value.affected_fields.length,
        )
    };
    FormUpdateResponse {
        affected_fields: fields.iter().map(from_raw_form_field_state).collect(),
        affected_pages: from_raw_i32_list(&value.affected_pages),
    }
}

fn from_raw_value(value: &ffi::paperbox_value) -> Value {
    match value.kind {
        ffi::PAPERBOX_VALUE_KIND_NULL => Value::Null,
        ffi::PAPERBOX_VALUE_KIND_BOOL => Value::Bool(unsafe { value.data.boolean }),
        ffi::PAPERBOX_VALUE_KIND_INTEGER => Value::Integer(unsafe { value.data.integer }),
        ffi::PAPERBOX_VALUE_KIND_DOUBLE => Value::Double(unsafe { value.data.number }),
        ffi::PAPERBOX_VALUE_KIND_STRING => {
            Value::String(copy_raw_string(unsafe { value.data.string }))
        }
        ffi::PAPERBOX_VALUE_KIND_BYTES => Value::Bytes(copy_raw_bytes(unsafe { value.data.bytes })),
        ffi::PAPERBOX_VALUE_KIND_ARRAY => {
            let list = unsafe { value.data.array };
            let items = unsafe { raw_slice(list.items.cast_const(), list.length) };
            Value::Array(items.iter().map(from_raw_value).collect())
        }
        ffi::PAPERBOX_VALUE_KIND_OBJECT => {
            let list = unsafe { value.data.object };
            let items = unsafe { raw_slice(list.items.cast_const(), list.length) };
            let mut object = BTreeMap::new();
            for entry in items {
                object.insert(copy_raw_string(entry.key), from_raw_value(&entry.value));
            }
            Value::Object(object)
        }
        _ => Value::Null,
    }
}

fn from_raw_annotation_appearance(
    value: &ffi::paperbox_annotation_appearance,
) -> AnnotationAppearance {
    AnnotationAppearance {
        icon: copy_raw_string(value.icon),
        font_name: copy_raw_string(value.font_name),
        font_size: value.font_size,
        text_color: value.text_color,
        border_width: value.border_width,
        alignment: value.alignment,
    }
}

fn from_raw_annotation_style(value: &ffi::paperbox_annotation_style) -> AnnotationStyle {
    AnnotationStyle {
        appearance: value
            .has_appearance
            .then(|| from_raw_annotation_appearance(&value.appearance)),
        border_width: value.has_border_width.then_some(value.border_width),
        interior_color: value.has_interior_color.then_some(value.interior_color),
        intent: value
            .has_intent
            .then(|| AnnotationIntent::from_raw(value.intent)),
        first_line_ending: value
            .has_first_line_ending
            .then(|| AnnotationLineEnding::from_raw(value.first_line_ending)),
        last_line_ending: value
            .has_last_line_ending
            .then(|| AnnotationLineEnding::from_raw(value.last_line_ending)),
        closed: value.has_closed.then_some(value.closed),
    }
}

fn from_raw_annotation_extras(value: &ffi::paperbox_annotation_extras) -> AnnotationExtras {
    let extension_items =
        unsafe { raw_slice(value.extension.items.cast_const(), value.extension.length) };
    let mut extension = BTreeMap::new();
    for entry in extension_items {
        extension.insert(copy_raw_string(entry.key), from_raw_value(&entry.value));
    }
    AnnotationExtras {
        points: from_raw_points(&value.points),
        quads: from_raw_quads(&value.quads),
        ink_paths: from_raw_point_lists(&value.ink_paths),
        callout: from_raw_points(&value.callout),
        style: from_raw_annotation_style(&value.style),
        caret_symbol_p: value.caret_symbol_p,
        extension,
        stamp_image: value
            .has_stamp_image
            .then(|| copy_raw_bytes(value.stamp_image)),
    }
}

fn from_raw_annotation(value: &ffi::paperbox_annotation) -> Annotation {
    Annotation {
        subtype: AnnotationType::from_raw(value.subtype),
        uuid: copy_raw_string(value.uuid),
        x0: value.x0,
        y0: value.y0,
        x1: value.x1,
        y1: value.y1,
        contents: copy_raw_string(value.contents),
        author: copy_raw_string(value.author),
        creation_date: from_raw_timestamp(&value.creation_date),
        modification_date: from_raw_timestamp(&value.modification_date),
        color: value.color,
        flags: AnnotationFlags(value.flags),
        extras: from_raw_annotation_extras(&value.extras),
        native_index: value.native_index,
        pdf_object_number: value.pdf_object_number,
        handle: copy_raw_string(value.handle),
    }
}

fn from_raw_annotations(value: &ffi::paperbox_annotation_list) -> Vec<Annotation> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_annotation).collect()
}

fn from_raw_page_info(value: &ffi::paperbox_page_info) -> PageInfo {
    PageInfo {
        number: value.number,
        geometry: from_raw_page_geometry(&value.geometry),
        annotations: from_raw_annotations(&value.annotations),
        signature_fields: from_raw_signature_fields(&value.signature_fields),
        links: from_raw_link_list(&value.links),
        form_fields: from_raw_form_fields(&value.form_fields),
    }
}

pub(crate) fn from_raw_opened_document(value: &ffi::paperbox_opened_document) -> OpenedDocument {
    let pages = unsafe { raw_slice(value.pages.items.cast_const(), value.pages.length) };
    OpenedDocument {
        pages: pages.iter().map(from_raw_page_info).collect(),
        document_epoch: value.document_epoch,
    }
}

fn from_raw_page_links(value: &ffi::paperbox_page_links) -> PageLinks {
    PageLinks {
        page: value.page,
        links: from_raw_link_list(&value.links),
    }
}

fn from_raw_page_links_list(value: &ffi::paperbox_page_links_list) -> Vec<PageLinks> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_page_links).collect()
}

fn from_raw_layer_entry(value: &ffi::paperbox_layer_entry) -> LayerEntry {
    LayerEntry {
        id: value.id,
        depth: value.depth,
        name: copy_raw_string(value.name),
        r#type: LayerType::from_raw(value.r#type),
        selected: value.selected,
        locked: value.locked,
    }
}

pub(crate) fn from_raw_layers_response(value: &ffi::paperbox_layers_response) -> LayersResponse {
    let entries = unsafe { raw_slice(value.entries.items.cast_const(), value.entries.length) };
    LayersResponse {
        generation: value.generation,
        entries: entries.iter().map(from_raw_layer_entry).collect(),
    }
}

pub(crate) fn from_raw_export_profile(value: &ffi::paperbox_export_profile) -> ExportProfile {
    ExportProfile {
        id: ExportProfileId::from_raw(value.id),
        representation: ExportRepresentation::from_raw(value.representation),
        content: ExportContent::from_raw(value.content),
        supported_flags: ExportFlags(value.supported_flags),
        includes_unsaved_changes: value.includes_unsaved_changes,
        synchronous: value.synchronous,
        asynchronous: value.asynchronous,
        cancellation: ExportCancellation::from_raw(value.cancellation),
    }
}

fn from_raw_output_format_info(value: &ffi::paperbox_output_format_info) -> OutputFormatInfo {
    let profiles = unsafe { raw_slice(value.profiles.items.cast_const(), value.profiles.length) };
    OutputFormatInfo {
        id: copy_raw_string(value.id),
        mime_type: copy_raw_string(value.mime_type),
        extensions: from_raw_string_list(&value.extensions),
        profiles: profiles.iter().map(from_raw_export_profile).collect(),
    }
}

pub(crate) fn from_raw_output_format_list(
    value: &ffi::paperbox_output_format_list,
) -> Vec<OutputFormatInfo> {
    let items = unsafe { raw_slice(value.items.cast_const(), value.length) };
    items.iter().map(from_raw_output_format_info).collect()
}

pub(crate) fn from_raw_sign_response(value: &ffi::paperbox_sign_response) -> SignResponse {
    SignResponse {
        result: SigningResult::from_raw(value.result),
        details: copy_raw_string(value.details),
    }
}

fn from_raw_protection_status(value: &ffi::paperbox_protection_status) -> ProtectionStatus {
    ProtectionStatus {
        id: copy_raw_string(value.id),
        category: ProtectionCategory::from_raw(value.category),
        state: ProtectionState::from_raw(value.state),
        required: value.required,
        version: copy_raw_string(value.version),
        diagnostic: copy_raw_string(value.diagnostic),
    }
}

pub(crate) fn from_raw_sandbox_status(value: &ffi::paperbox_sandbox_status) -> SandboxStatus {
    let protections = unsafe {
        raw_slice(
            value.protections.items.cast_const(),
            value.protections.length,
        )
    };
    SandboxStatus {
        platform: copy_raw_string(value.platform),
        profile: copy_raw_string(value.profile),
        protections: protections.iter().map(from_raw_protection_status).collect(),
        diagnostics: from_raw_string_list(&value.diagnostics),
    }
}

pub(crate) fn from_raw_render_links(value: &ffi::paperbox_render_links) -> RenderLinks {
    RenderLinks {
        generation: value.generation,
        links: from_raw_link_list(&value.links),
        error: copy_raw_string(value.error),
    }
}

pub(crate) fn from_raw_cache_usage(value: &ffi::paperbox_cache_usage) -> CacheUsage {
    CacheUsage {
        ocr_bytes: value.ocr_bytes,
        epub_accelerator_bytes: value.epub_accelerator_bytes,
        pdf_toc_bytes: value.pdf_toc_bytes,
        errors: value.errors,
    }
}

pub(crate) fn from_raw_cache_cleanup(value: &ffi::paperbox_cache_cleanup) -> CacheCleanup {
    CacheCleanup {
        files_removed: value.files_removed,
        dirs_removed: value.dirs_removed,
        errors: value.errors,
    }
}

fn from_raw_event(value: &ffi::paperbox_event) -> Option<Event> {
    match value.kind {
        ffi::PAPERBOX_EVENT_KIND_OPERATION_FAILED => {
            let event = unsafe { value.data.operation_failed };
            Some(Event::OperationFailed {
                message: copy_raw_string(event.message),
                code: Status::from_raw(event.code),
            })
        }
        ffi::PAPERBOX_EVENT_KIND_WORKER_DIED => {
            let event = unsafe { value.data.worker_died };
            Some(Event::WorkerDied {
                exit_code: event.exit_code,
            })
        }
        ffi::PAPERBOX_EVENT_KIND_WORKER_RESTARTED => Some(Event::WorkerRestarted),
        ffi::PAPERBOX_EVENT_KIND_WORKER_UNAVAILABLE => Some(Event::WorkerUnavailable),
        ffi::PAPERBOX_EVENT_KIND_OCR_DONE => {
            let event = unsafe { value.data.ocr_done };
            Some(Event::OcrDone {
                job_id: event.job_id,
                page: event.page,
            })
        }
        ffi::PAPERBOX_EVENT_KIND_PAGE_LINKS_READY => {
            let event = unsafe { value.data.page_links_ready };
            Some(Event::PageLinksReady {
                epoch: event.epoch,
                pages: from_raw_page_links_list(&event.pages),
                resource_limited: event.resource_limited,
                error: copy_raw_string(event.error),
            })
        }
        ffi::PAPERBOX_EVENT_KIND_EXPORT_PROGRESS => {
            let event = unsafe { value.data.export_progress };
            Some(Event::ExportProgress {
                job_id: event.job_id,
                completed: event.completed,
                total: event.total,
                phase: ExportPhase::from_raw(event.phase),
                error: copy_raw_string(event.error),
            })
        }
        _ => None,
    }
}

pub(crate) fn from_raw_event_list(value: &ffi::paperbox_event_list) -> Vec<Event> {
    let events = unsafe { raw_slice(value.items.cast_const(), value.length) };
    events.iter().filter_map(from_raw_event).collect()
}
