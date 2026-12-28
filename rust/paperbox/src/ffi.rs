// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#![allow(non_camel_case_types)]

use std::os::raw::{c_char, c_int, c_void};

pub type paperbox_status = c_int;
pub const PAPERBOX_STATUS_OK: paperbox_status = 0;
pub const PAPERBOX_STATUS_INVALID_REQUEST: paperbox_status = 1;
pub const PAPERBOX_STATUS_NOT_OPEN: paperbox_status = 2;
pub const PAPERBOX_STATUS_PERMISSION_DENIED: paperbox_status = 3;
pub const PAPERBOX_STATUS_NOT_FOUND: paperbox_status = 4;
pub const PAPERBOX_STATUS_RESOURCE_LIMIT: paperbox_status = 5;
pub const PAPERBOX_STATUS_CANCELLED: paperbox_status = 6;
pub const PAPERBOX_STATUS_UNAVAILABLE: paperbox_status = 7;
pub const PAPERBOX_STATUS_INTERNAL: paperbox_status = 8;
pub const PAPERBOX_STATUS_PASSWORD_REQUIRED: paperbox_status = 9;
pub const PAPERBOX_STATUS_IO: paperbox_status = 10;
pub const PAPERBOX_STATUS_STALE_DOCUMENT: paperbox_status = 11;

pub type paperbox_state = c_int;
pub const PAPERBOX_STATE_STOPPED: paperbox_state = 0;
pub const PAPERBOX_STATE_READY: paperbox_state = 1;
pub const PAPERBOX_STATE_RECOVERING: paperbox_state = 2;
pub const PAPERBOX_STATE_FAILED: paperbox_state = 3;

pub type paperbox_document_type = c_int;
pub const PAPERBOX_DOCUMENT_TYPE_PDF: paperbox_document_type = 0;
pub const PAPERBOX_DOCUMENT_TYPE_EPUB: paperbox_document_type = 1;
pub const PAPERBOX_DOCUMENT_TYPE_MOBI: paperbox_document_type = 2;
pub const PAPERBOX_DOCUMENT_TYPE_KINDLE: paperbox_document_type = 3;
pub const PAPERBOX_DOCUMENT_TYPE_XPS: paperbox_document_type = 4;
pub const PAPERBOX_DOCUMENT_TYPE_UNKNOWN: paperbox_document_type = 255;

pub type paperbox_ocr_status = c_int;
pub const PAPERBOX_OCR_STATUS_SUCCESS: paperbox_ocr_status = 0;
pub const PAPERBOX_OCR_STATUS_CANCELLED: paperbox_ocr_status = 1;
pub const PAPERBOX_OCR_STATUS_FAILED: paperbox_ocr_status = 2;
pub const PAPERBOX_OCR_STATUS_UNAVAILABLE: paperbox_ocr_status = 3;

pub type paperbox_annotation_type = c_int;
pub const PAPERBOX_ANNOTATION_TYPE_TEXT: paperbox_annotation_type = 0;
pub const PAPERBOX_ANNOTATION_TYPE_LINK: paperbox_annotation_type = 1;
pub const PAPERBOX_ANNOTATION_TYPE_FREE_TEXT: paperbox_annotation_type = 2;
pub const PAPERBOX_ANNOTATION_TYPE_LINE: paperbox_annotation_type = 3;
pub const PAPERBOX_ANNOTATION_TYPE_SQUARE: paperbox_annotation_type = 4;
pub const PAPERBOX_ANNOTATION_TYPE_CIRCLE: paperbox_annotation_type = 5;
pub const PAPERBOX_ANNOTATION_TYPE_POLYGON: paperbox_annotation_type = 6;
pub const PAPERBOX_ANNOTATION_TYPE_POLY_LINE: paperbox_annotation_type = 7;
pub const PAPERBOX_ANNOTATION_TYPE_HIGHLIGHT: paperbox_annotation_type = 8;
pub const PAPERBOX_ANNOTATION_TYPE_UNDERLINE: paperbox_annotation_type = 9;
pub const PAPERBOX_ANNOTATION_TYPE_SQUIGGLY: paperbox_annotation_type = 10;
pub const PAPERBOX_ANNOTATION_TYPE_STRIKE_OUT: paperbox_annotation_type = 11;
pub const PAPERBOX_ANNOTATION_TYPE_REDACT: paperbox_annotation_type = 12;
pub const PAPERBOX_ANNOTATION_TYPE_STAMP: paperbox_annotation_type = 13;
pub const PAPERBOX_ANNOTATION_TYPE_CARET: paperbox_annotation_type = 14;
pub const PAPERBOX_ANNOTATION_TYPE_INK: paperbox_annotation_type = 15;
pub const PAPERBOX_ANNOTATION_TYPE_POPUP: paperbox_annotation_type = 16;
pub const PAPERBOX_ANNOTATION_TYPE_FILE_ATTACHMENT: paperbox_annotation_type = 17;
pub const PAPERBOX_ANNOTATION_TYPE_SOUND: paperbox_annotation_type = 18;
pub const PAPERBOX_ANNOTATION_TYPE_MOVIE: paperbox_annotation_type = 19;
pub const PAPERBOX_ANNOTATION_TYPE_RICH_MEDIA: paperbox_annotation_type = 20;
pub const PAPERBOX_ANNOTATION_TYPE_WIDGET: paperbox_annotation_type = 21;
pub const PAPERBOX_ANNOTATION_TYPE_SCREEN: paperbox_annotation_type = 22;
pub const PAPERBOX_ANNOTATION_TYPE_PRINTER_MARK: paperbox_annotation_type = 23;
pub const PAPERBOX_ANNOTATION_TYPE_TRAP_NET: paperbox_annotation_type = 24;
pub const PAPERBOX_ANNOTATION_TYPE_WATERMARK: paperbox_annotation_type = 25;
pub const PAPERBOX_ANNOTATION_TYPE_THREE_D: paperbox_annotation_type = 26;
pub const PAPERBOX_ANNOTATION_TYPE_PROJECTION: paperbox_annotation_type = 27;
pub const PAPERBOX_ANNOTATION_TYPE_UNKNOWN: paperbox_annotation_type = -1;

pub type paperbox_annotation_flag = c_int;
pub const PAPERBOX_ANNOTATION_FLAG_INVISIBLE: paperbox_annotation_flag = 1 << 0;
pub const PAPERBOX_ANNOTATION_FLAG_HIDDEN: paperbox_annotation_flag = 1 << 1;
pub const PAPERBOX_ANNOTATION_FLAG_PRINT: paperbox_annotation_flag = 1 << 2;
pub const PAPERBOX_ANNOTATION_FLAG_NO_ZOOM: paperbox_annotation_flag = 1 << 3;
pub const PAPERBOX_ANNOTATION_FLAG_NO_ROTATE: paperbox_annotation_flag = 1 << 4;
pub const PAPERBOX_ANNOTATION_FLAG_NO_VIEW: paperbox_annotation_flag = 1 << 5;
pub const PAPERBOX_ANNOTATION_FLAG_READ_ONLY: paperbox_annotation_flag = 1 << 6;
pub const PAPERBOX_ANNOTATION_FLAG_LOCKED: paperbox_annotation_flag = 1 << 7;
pub const PAPERBOX_ANNOTATION_FLAG_TOGGLE_NO_VIEW: paperbox_annotation_flag = 1 << 8;
pub const PAPERBOX_ANNOTATION_FLAG_LOCKED_CONTENTS: paperbox_annotation_flag = 1 << 9;

pub type paperbox_annotation_line_ending = c_int;
pub const PAPERBOX_ANNOTATION_LINE_ENDING_NONE: paperbox_annotation_line_ending = 0;
pub const PAPERBOX_ANNOTATION_LINE_ENDING_SQUARE: paperbox_annotation_line_ending = 1;
pub const PAPERBOX_ANNOTATION_LINE_ENDING_CIRCLE: paperbox_annotation_line_ending = 2;
pub const PAPERBOX_ANNOTATION_LINE_ENDING_DIAMOND: paperbox_annotation_line_ending = 3;
pub const PAPERBOX_ANNOTATION_LINE_ENDING_OPEN_ARROW: paperbox_annotation_line_ending = 4;
pub const PAPERBOX_ANNOTATION_LINE_ENDING_CLOSED_ARROW: paperbox_annotation_line_ending = 5;
pub const PAPERBOX_ANNOTATION_LINE_ENDING_BUTT: paperbox_annotation_line_ending = 6;
pub const PAPERBOX_ANNOTATION_LINE_ENDING_R_OPEN_ARROW: paperbox_annotation_line_ending = 7;
pub const PAPERBOX_ANNOTATION_LINE_ENDING_R_CLOSED_ARROW: paperbox_annotation_line_ending = 8;
pub const PAPERBOX_ANNOTATION_LINE_ENDING_SLASH: paperbox_annotation_line_ending = 9;

pub type paperbox_annotation_intent = c_int;
pub const PAPERBOX_ANNOTATION_INTENT_DEFAULT: paperbox_annotation_intent = 0;
pub const PAPERBOX_ANNOTATION_INTENT_FREE_TEXT_CALLOUT: paperbox_annotation_intent = 1;
pub const PAPERBOX_ANNOTATION_INTENT_FREE_TEXT_TYPEWRITER: paperbox_annotation_intent = 2;
pub const PAPERBOX_ANNOTATION_INTENT_LINE_ARROW: paperbox_annotation_intent = 3;
pub const PAPERBOX_ANNOTATION_INTENT_LINE_DIMENSION: paperbox_annotation_intent = 4;
pub const PAPERBOX_ANNOTATION_INTENT_POLY_LINE_DIMENSION: paperbox_annotation_intent = 5;
pub const PAPERBOX_ANNOTATION_INTENT_POLYGON_CLOUD: paperbox_annotation_intent = 6;
pub const PAPERBOX_ANNOTATION_INTENT_POLYGON_DIMENSION: paperbox_annotation_intent = 7;
pub const PAPERBOX_ANNOTATION_INTENT_STAMP_IMAGE: paperbox_annotation_intent = 8;
pub const PAPERBOX_ANNOTATION_INTENT_STAMP_SNAPSHOT: paperbox_annotation_intent = 9;
pub const PAPERBOX_ANNOTATION_INTENT_UNKNOWN: paperbox_annotation_intent = 255;

pub type paperbox_font_type = c_int;
pub const PAPERBOX_FONT_TYPE_UNKNOWN: paperbox_font_type = 0;
pub const PAPERBOX_FONT_TYPE_TYPE1: paperbox_font_type = 1;
pub const PAPERBOX_FONT_TYPE_TYPE1C: paperbox_font_type = 2;
pub const PAPERBOX_FONT_TYPE_TYPE1COT: paperbox_font_type = 3;
pub const PAPERBOX_FONT_TYPE_TYPE3: paperbox_font_type = 4;
pub const PAPERBOX_FONT_TYPE_TRUE_TYPE: paperbox_font_type = 5;
pub const PAPERBOX_FONT_TYPE_TRUE_TYPE_OT: paperbox_font_type = 6;
pub const PAPERBOX_FONT_TYPE_CID_TYPE0: paperbox_font_type = 7;
pub const PAPERBOX_FONT_TYPE_CID_TYPE0C: paperbox_font_type = 8;
pub const PAPERBOX_FONT_TYPE_CID_TYPE0COT: paperbox_font_type = 9;
pub const PAPERBOX_FONT_TYPE_CID_TRUE_TYPE: paperbox_font_type = 10;
pub const PAPERBOX_FONT_TYPE_CID_TRUE_TYPE_OT: paperbox_font_type = 11;

pub type paperbox_font_embed_type = c_int;
pub const PAPERBOX_FONT_EMBED_TYPE_NOT_EMBEDDED: paperbox_font_embed_type = 0;
pub const PAPERBOX_FONT_EMBED_TYPE_EMBEDDED_SUBSET: paperbox_font_embed_type = 1;
pub const PAPERBOX_FONT_EMBED_TYPE_FULLY_EMBEDDED: paperbox_font_embed_type = 2;

pub type paperbox_epub_page_size = c_int;
pub const PAPERBOX_EPUB_PAGE_SIZE_B5: paperbox_epub_page_size = 0;
pub const PAPERBOX_EPUB_PAGE_SIZE_A5: paperbox_epub_page_size = 1;
pub const PAPERBOX_EPUB_PAGE_SIZE_SIX_BY_NINE: paperbox_epub_page_size = 2;
pub const PAPERBOX_EPUB_PAGE_SIZE_LETTER: paperbox_epub_page_size = 3;
pub const PAPERBOX_EPUB_PAGE_SIZE_A3: paperbox_epub_page_size = 4;

pub type paperbox_epub_font_family = c_int;
pub const PAPERBOX_EPUB_FONT_FAMILY_DEFAULT: paperbox_epub_font_family = 0;
pub const PAPERBOX_EPUB_FONT_FAMILY_SERIF: paperbox_epub_font_family = 1;
pub const PAPERBOX_EPUB_FONT_FAMILY_SANS_SERIF: paperbox_epub_font_family = 2;
pub const PAPERBOX_EPUB_FONT_FAMILY_MONOSPACE: paperbox_epub_font_family = 3;

pub type paperbox_epub_line_spacing = c_int;
pub const PAPERBOX_EPUB_LINE_SPACING_DENSE: paperbox_epub_line_spacing = 0;
pub const PAPERBOX_EPUB_LINE_SPACING_NORMAL: paperbox_epub_line_spacing = 1;
pub const PAPERBOX_EPUB_LINE_SPACING_SPARSE: paperbox_epub_line_spacing = 2;

pub type paperbox_document_theme = c_int;
pub const PAPERBOX_DOCUMENT_THEME_DEFAULT: paperbox_document_theme = 0;
pub const PAPERBOX_DOCUMENT_THEME_TWILIGHT: paperbox_document_theme = 1;
pub const PAPERBOX_DOCUMENT_THEME_DUSK: paperbox_document_theme = 2;
pub const PAPERBOX_DOCUMENT_THEME_DARK: paperbox_document_theme = 3;

pub type paperbox_export_representation = c_int;
pub const PAPERBOX_EXPORT_REPRESENTATION_NATIVE: paperbox_export_representation = 0;
pub const PAPERBOX_EXPORT_REPRESENTATION_VECTOR: paperbox_export_representation = 1;
pub const PAPERBOX_EXPORT_REPRESENTATION_RASTER: paperbox_export_representation = 2;
pub const PAPERBOX_EXPORT_REPRESENTATION_TEXT: paperbox_export_representation = 3;
pub const PAPERBOX_EXPORT_REPRESENTATION_ORIGINAL_SOURCE: paperbox_export_representation = 4;

pub type paperbox_export_content = c_int;
pub const PAPERBOX_EXPORT_CONTENT_LIVE_DOCUMENT: paperbox_export_content = 0;
pub const PAPERBOX_EXPORT_CONTENT_ORIGINAL_SOURCE: paperbox_export_content = 1;

pub type paperbox_export_cancellation = c_int;
pub const PAPERBOX_EXPORT_CANCELLATION_QUEUED_ONLY: paperbox_export_cancellation = 0;
pub const PAPERBOX_EXPORT_CANCELLATION_ACTIVE_COOPERATIVE: paperbox_export_cancellation = 1;
pub const PAPERBOX_EXPORT_CANCELLATION_DRAIN_AND_DISCARD: paperbox_export_cancellation = 2;

pub type paperbox_export_profile_id = c_int;
pub const PAPERBOX_EXPORT_PROFILE_ID_INVALID: paperbox_export_profile_id = 0;
pub const PAPERBOX_EXPORT_PROFILE_ID_NATIVE: paperbox_export_profile_id = 1;
pub const PAPERBOX_EXPORT_PROFILE_ID_PRINT: paperbox_export_profile_id = 2;
pub const PAPERBOX_EXPORT_PROFILE_ID_FLATTENED: paperbox_export_profile_id = 3;
pub const PAPERBOX_EXPORT_PROFILE_ID_WITH_REFERENCES: paperbox_export_profile_id = 4;
pub const PAPERBOX_EXPORT_PROFILE_ID_SOURCE_WITH_REFERENCES: paperbox_export_profile_id = 5;
pub const PAPERBOX_EXPORT_PROFILE_ID_CONVERTED: paperbox_export_profile_id = 6;

pub type paperbox_export_flag = c_int;
pub const PAPERBOX_EXPORT_FLAG_PAGE_SELECTION: u32 = 1;
pub const PAPERBOX_EXPORT_FLAG_INCLUDE_ANNOTATIONS: u32 = 2;
pub const PAPERBOX_EXPORT_FLAG_FLATTEN_ANNOTATIONS: u32 = 4;
pub const PAPERBOX_EXPORT_FLAG_INCLUDE_REFERENCES: u32 = 8;

pub type paperbox_export_phase = c_int;
pub const PAPERBOX_EXPORT_PHASE_CREATING_PAGES: paperbox_export_phase = 0;
pub const PAPERBOX_EXPORT_PHASE_FINALIZING: paperbox_export_phase = 1;
pub const PAPERBOX_EXPORT_PHASE_SUCCEEDED: paperbox_export_phase = 2;
pub const PAPERBOX_EXPORT_PHASE_FAILED: paperbox_export_phase = 3;

pub type paperbox_protection_category = c_int;
pub const PAPERBOX_PROTECTION_CATEGORY_FILESYSTEM: paperbox_protection_category = 0;
pub const PAPERBOX_PROTECTION_CATEGORY_NETWORK: paperbox_protection_category = 1;
pub const PAPERBOX_PROTECTION_CATEGORY_SYSCALL: paperbox_protection_category = 2;
pub const PAPERBOX_PROTECTION_CATEGORY_PROCESS: paperbox_protection_category = 3;
pub const PAPERBOX_PROTECTION_CATEGORY_RESOURCES: paperbox_protection_category = 4;
pub const PAPERBOX_PROTECTION_CATEGORY_MEMORY: paperbox_protection_category = 5;
pub const PAPERBOX_PROTECTION_CATEGORY_TRANSPORT: paperbox_protection_category = 6;
pub const PAPERBOX_PROTECTION_CATEGORY_OTHER: paperbox_protection_category = 7;

pub type paperbox_protection_state = c_int;
pub const PAPERBOX_PROTECTION_STATE_UNKNOWN: paperbox_protection_state = 0;
pub const PAPERBOX_PROTECTION_STATE_ENFORCED: paperbox_protection_state = 1;
pub const PAPERBOX_PROTECTION_STATE_UNAVAILABLE: paperbox_protection_state = 2;
pub const PAPERBOX_PROTECTION_STATE_DISABLED: paperbox_protection_state = 3;
pub const PAPERBOX_PROTECTION_STATE_FAILED: paperbox_protection_state = 4;

pub type paperbox_public_key_algorithm = c_int;
pub const PAPERBOX_PUBLIC_KEY_ALGORITHM_RSA: paperbox_public_key_algorithm = 0;
pub const PAPERBOX_PUBLIC_KEY_ALGORITHM_DSA: paperbox_public_key_algorithm = 1;
pub const PAPERBOX_PUBLIC_KEY_ALGORITHM_EC: paperbox_public_key_algorithm = 2;
pub const PAPERBOX_PUBLIC_KEY_ALGORITHM_UNKNOWN: paperbox_public_key_algorithm = 3;

pub type paperbox_signature_status = c_int;
pub const PAPERBOX_SIGNATURE_STATUS_UNKNOWN: paperbox_signature_status = 0;
pub const PAPERBOX_SIGNATURE_STATUS_VALID: paperbox_signature_status = 1;
pub const PAPERBOX_SIGNATURE_STATUS_INVALID: paperbox_signature_status = 2;
pub const PAPERBOX_SIGNATURE_STATUS_DIGEST_MISMATCH: paperbox_signature_status = 3;
pub const PAPERBOX_SIGNATURE_STATUS_DECODING_ERROR: paperbox_signature_status = 4;
pub const PAPERBOX_SIGNATURE_STATUS_GENERIC_ERROR: paperbox_signature_status = 5;
pub const PAPERBOX_SIGNATURE_STATUS_NOT_FOUND: paperbox_signature_status = 6;
pub const PAPERBOX_SIGNATURE_STATUS_NOT_VERIFIED: paperbox_signature_status = 7;

pub type paperbox_certificate_status = c_int;
pub const PAPERBOX_CERTIFICATE_STATUS_UNKNOWN: paperbox_certificate_status = 0;
pub const PAPERBOX_CERTIFICATE_STATUS_TRUSTED: paperbox_certificate_status = 1;
pub const PAPERBOX_CERTIFICATE_STATUS_UNTRUSTED_ISSUER: paperbox_certificate_status = 2;
pub const PAPERBOX_CERTIFICATE_STATUS_UNKNOWN_ISSUER: paperbox_certificate_status = 3;
pub const PAPERBOX_CERTIFICATE_STATUS_REVOKED: paperbox_certificate_status = 4;
pub const PAPERBOX_CERTIFICATE_STATUS_EXPIRED: paperbox_certificate_status = 5;
pub const PAPERBOX_CERTIFICATE_STATUS_GENERIC_ERROR: paperbox_certificate_status = 6;
pub const PAPERBOX_CERTIFICATE_STATUS_NOT_VERIFIED: paperbox_certificate_status = 7;
pub const PAPERBOX_CERTIFICATE_STATUS_VERIFICATION_IN_PROGRESS: paperbox_certificate_status = 8;

pub type paperbox_hash_algorithm = c_int;
pub const PAPERBOX_HASH_ALGORITHM_UNKNOWN: paperbox_hash_algorithm = 0;
pub const PAPERBOX_HASH_ALGORITHM_MD2: paperbox_hash_algorithm = 1;
pub const PAPERBOX_HASH_ALGORITHM_MD5: paperbox_hash_algorithm = 2;
pub const PAPERBOX_HASH_ALGORITHM_SHA1: paperbox_hash_algorithm = 3;
pub const PAPERBOX_HASH_ALGORITHM_SHA256: paperbox_hash_algorithm = 4;
pub const PAPERBOX_HASH_ALGORITHM_SHA384: paperbox_hash_algorithm = 5;
pub const PAPERBOX_HASH_ALGORITHM_SHA512: paperbox_hash_algorithm = 6;
pub const PAPERBOX_HASH_ALGORITHM_SHA224: paperbox_hash_algorithm = 7;

pub type paperbox_signing_result = c_int;
pub const PAPERBOX_SIGNING_RESULT_SUCCESS: paperbox_signing_result = 0;
pub const PAPERBOX_SIGNING_RESULT_GENERIC_ERROR: paperbox_signing_result = 1;
pub const PAPERBOX_SIGNING_RESULT_FIELD_ALREADY_SIGNED: paperbox_signing_result = 2;
pub const PAPERBOX_SIGNING_RESULT_KEY_MISSING: paperbox_signing_result = 3;
pub const PAPERBOX_SIGNING_RESULT_WRITE_FAILED: paperbox_signing_result = 4;
pub const PAPERBOX_SIGNING_RESULT_USER_CANCELLED: paperbox_signing_result = 5;
pub const PAPERBOX_SIGNING_RESULT_BAD_PASSPHRASE: paperbox_signing_result = 6;

pub type paperbox_form_field_type = c_int;
pub const PAPERBOX_FORM_FIELD_TYPE_TEXT: paperbox_form_field_type = 0;
pub const PAPERBOX_FORM_FIELD_TYPE_CHECK_BOX: paperbox_form_field_type = 1;
pub const PAPERBOX_FORM_FIELD_TYPE_RADIO_BUTTON: paperbox_form_field_type = 2;
pub const PAPERBOX_FORM_FIELD_TYPE_COMBO_BOX: paperbox_form_field_type = 3;
pub const PAPERBOX_FORM_FIELD_TYPE_LIST_BOX: paperbox_form_field_type = 4;
pub const PAPERBOX_FORM_FIELD_TYPE_PUSH_BUTTON: paperbox_form_field_type = 5;

pub type paperbox_form_push_button_action = c_int;
pub const PAPERBOX_FORM_PUSH_BUTTON_ACTION_NONE: paperbox_form_push_button_action = 0;
pub const PAPERBOX_FORM_PUSH_BUTTON_ACTION_RESET: paperbox_form_push_button_action = 1;
pub const PAPERBOX_FORM_PUSH_BUTTON_ACTION_JAVASCRIPT: paperbox_form_push_button_action = 2;

pub type paperbox_layer_type = c_int;
pub const PAPERBOX_LAYER_TYPE_LABEL: paperbox_layer_type = 0;
pub const PAPERBOX_LAYER_TYPE_CHECK_BOX: paperbox_layer_type = 1;
pub const PAPERBOX_LAYER_TYPE_RADIO_BUTTON: paperbox_layer_type = 2;

pub type paperbox_cache_kind = c_int;
pub const PAPERBOX_CACHE_KIND_ALL: paperbox_cache_kind = 0;
pub const PAPERBOX_CACHE_KIND_OCR: paperbox_cache_kind = 1;
pub const PAPERBOX_CACHE_KIND_EPUB_ACCELERATOR: paperbox_cache_kind = 2;
pub const PAPERBOX_CACHE_KIND_PDF_TOC: paperbox_cache_kind = 3;

pub type paperbox_log_level = c_int;
pub const PAPERBOX_LOG_LEVEL_CRITICAL: paperbox_log_level = 0;
pub const PAPERBOX_LOG_LEVEL_WARNING: paperbox_log_level = 1;
pub const PAPERBOX_LOG_LEVEL_DEBUG: paperbox_log_level = 2;

pub type paperbox_value_kind = c_int;
pub const PAPERBOX_VALUE_KIND_NULL: paperbox_value_kind = 0;
pub const PAPERBOX_VALUE_KIND_BOOL: paperbox_value_kind = 1;
pub const PAPERBOX_VALUE_KIND_INTEGER: paperbox_value_kind = 2;
pub const PAPERBOX_VALUE_KIND_DOUBLE: paperbox_value_kind = 3;
pub const PAPERBOX_VALUE_KIND_STRING: paperbox_value_kind = 4;
pub const PAPERBOX_VALUE_KIND_BYTES: paperbox_value_kind = 5;
pub const PAPERBOX_VALUE_KIND_ARRAY: paperbox_value_kind = 6;
pub const PAPERBOX_VALUE_KIND_OBJECT: paperbox_value_kind = 7;

pub type paperbox_form_value_kind = c_int;
pub const PAPERBOX_FORM_VALUE_KIND_TEXT: paperbox_form_value_kind = 0;
pub const PAPERBOX_FORM_VALUE_KIND_CHECK: paperbox_form_value_kind = 1;
pub const PAPERBOX_FORM_VALUE_KIND_CHOICE_SELECTION: paperbox_form_value_kind = 2;
pub const PAPERBOX_FORM_VALUE_KIND_CHOICE_CUSTOM_TEXT: paperbox_form_value_kind = 3;

pub type paperbox_event_kind = c_int;
pub const PAPERBOX_EVENT_KIND_OPERATION_FAILED: paperbox_event_kind = 0;
pub const PAPERBOX_EVENT_KIND_WORKER_DIED: paperbox_event_kind = 1;
pub const PAPERBOX_EVENT_KIND_WORKER_RESTARTED: paperbox_event_kind = 2;
pub const PAPERBOX_EVENT_KIND_WORKER_UNAVAILABLE: paperbox_event_kind = 3;
pub const PAPERBOX_EVENT_KIND_OCR_DONE: paperbox_event_kind = 4;
pub const PAPERBOX_EVENT_KIND_PAGE_LINKS_READY: paperbox_event_kind = 5;
pub const PAPERBOX_EVENT_KIND_EXPORT_PROGRESS: paperbox_event_kind = 6;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_string {
    pub data: *const c_char,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_bytes {
    pub data: *const u8,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_string_list {
    pub items: *mut paperbox_string,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_i32_list {
    pub items: *mut i32,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_i64_list {
    pub items: *mut i64,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_error {
    pub code: paperbox_status,
    pub message: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_timestamp {
    pub valid: bool,
    pub unix_milliseconds: i64,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_text_box {
    pub text: paperbox_string,
    pub left: f64,
    pub top: f64,
    pub right: f64,
    pub bottom: f64,
    pub end_of_line: bool,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_text_box_list {
    pub items: *mut paperbox_text_box,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_ocr_result {
    pub status: paperbox_ocr_status,
    pub boxes: paperbox_text_box_list,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_point {
    pub x: f64,
    pub y: f64,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_point_list {
    pub items: *mut paperbox_point,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_point_list_list {
    pub items: *mut paperbox_point_list,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_quad {
    pub upper_left: paperbox_point,
    pub upper_right: paperbox_point,
    pub lower_right: paperbox_point,
    pub lower_left: paperbox_point,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_quad_list {
    pub items: *mut paperbox_quad,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_normalized_rect {
    pub left: f64,
    pub top: f64,
    pub right: f64,
    pub bottom: f64,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_viewport {
    pub page: i32,
    pub normalized_x: f64,
    pub normalized_y: f64,
    pub coordinate_mask: u8,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_resolved_link {
    pub external: bool,
    pub uri: paperbox_string,
    pub viewport: paperbox_viewport,
    pub valid: bool,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_link {
    pub left: f64,
    pub top: f64,
    pub right: f64,
    pub bottom: f64,
    pub target: paperbox_resolved_link,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_link_list {
    pub items: *mut paperbox_link,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_render_tile {
    pub x: i32,
    pub y: i32,
    pub width: i32,
    pub height: i32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_page_render_request {
    pub page: i32,
    pub width: i32,
    pub height: i32,
    pub has_tile: bool,
    pub tile: paperbox_render_tile,
    pub include_links: bool,
    pub has_document_epoch: bool,
    pub document_epoch: u64,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_render_links {
    pub generation: u64,
    pub links: paperbox_link_list,
    pub error: paperbox_string,
}

#[repr(C)]
pub struct paperbox_frame {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_rendered_page {
    pub frame: *mut paperbox_frame,
    pub links: paperbox_render_links,
    pub document_epoch: u64,
}

#[repr(C)]
pub struct paperbox_render_job {
    _private: [u8; 0],
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_font {
    pub name: paperbox_string,
    pub file: paperbox_string,
    pub r#type: paperbox_font_type,
    pub embed_type: paperbox_font_embed_type,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_font_list {
    pub items: *mut paperbox_font,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_embedded_file {
    pub name: paperbox_string,
    pub description: paperbox_string,
    pub size: i64,
    pub creation_date: paperbox_timestamp,
    pub modification_date: paperbox_timestamp,
    pub data: paperbox_bytes,
    pub content_too_large: bool,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_embedded_file_list {
    pub items: *mut paperbox_embedded_file,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_page_geometry {
    pub width_points: f64,
    pub height_points: f64,
    pub duration: f64,
    pub label: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_epub_layout_settings {
    pub font_size: i32,
    pub line_spacing: paperbox_epub_line_spacing,
    pub page_size: paperbox_epub_page_size,
    pub font_family: paperbox_epub_font_family,
    pub ignore_builtin_css: bool,
    pub custom_css_base64: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_document_settings {
    pub graphics_antialiasing: i32,
    pub text_antialiasing: i32,
    pub image_quality: i32,
    pub interpolate_images: bool,
    pub memory_cache_bytes: i64,
    pub idle_trim_aggressiveness: i32,
    pub paper_color_rgb: u32,
    pub epub: paperbox_epub_layout_settings,
    pub form_javascript_enabled: bool,
    pub overprint_simulation: bool,
    pub document_theme: paperbox_document_theme,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_document_capabilities {
    pub save_changes: bool,
    pub edit_annotations: bool,
    pub sign: bool,
    pub layers: bool,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_metadata_entry {
    pub key: paperbox_string,
    pub value: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_metadata_entry_list {
    pub items: *mut paperbox_metadata_entry,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_document_metadata {
    pub values: paperbox_metadata_entry_list,
    pub page_count: i32,
    pub mime_type: paperbox_string,
    pub capabilities: paperbox_document_capabilities,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_outline_node_list {
    pub items: *mut paperbox_outline_node,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_outline_node {
    pub title: paperbox_string,
    pub open: bool,
    pub link: paperbox_resolved_link,
    pub children: paperbox_outline_node_list,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_certificate {
    pub null: bool,
    pub version: i32,
    pub serial_number: paperbox_bytes,
    pub issuer_common_name: paperbox_string,
    pub issuer_distinguished_name: paperbox_string,
    pub issuer_email: paperbox_string,
    pub issuer_organization: paperbox_string,
    pub subject_common_name: paperbox_string,
    pub subject_distinguished_name: paperbox_string,
    pub subject_email: paperbox_string,
    pub subject_organization: paperbox_string,
    pub nickname: paperbox_string,
    pub validity_start: paperbox_timestamp,
    pub validity_end: paperbox_timestamp,
    pub key_usage: u32,
    pub public_key: paperbox_bytes,
    pub public_key_type: i32,
    pub public_key_strength: i32,
    pub self_signed: bool,
    pub der: paperbox_bytes,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_signature_field {
    pub page: i32,
    pub object_number: i32,
    pub partial_name: paperbox_string,
    pub fully_qualified_name: paperbox_string,
    pub read_only: bool,
    pub visible: bool,
    pub signer_name: paperbox_string,
    pub signer_subject_dn: paperbox_string,
    pub reason: paperbox_string,
    pub location: paperbox_string,
    pub signing_time: paperbox_timestamp,
    pub sub_filter: paperbox_string,
    pub left: f64,
    pub top: f64,
    pub right: f64,
    pub bottom: f64,
    pub signature_status: paperbox_signature_status,
    pub certificate_status: paperbox_certificate_status,
    pub certificate_status_at_signing_time: paperbox_certificate_status,
    pub certificate_status_current: paperbox_certificate_status,
    pub certificate_validation_time: paperbox_timestamp,
    pub has_trusted_timestamp: bool,
    pub hash_algorithm: paperbox_hash_algorithm,
    pub certificate: paperbox_certificate,
    pub byte_range: paperbox_i64_list,
    pub cms_signature: paperbox_bytes,
    pub signs_total_document: bool,
    pub signed_field: bool,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_signature_field_list {
    pub items: *mut paperbox_signature_field,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_field {
    pub handle: paperbox_string,
    pub page: i32,
    pub pdf_object_number: i32,
    pub field_object_number: i32,
    pub r#type: paperbox_form_field_type,
    pub partial_name: paperbox_string,
    pub ui_name: paperbox_string,
    pub fully_qualified_name: paperbox_string,
    pub group_name: paperbox_string,
    pub rectangle: paperbox_normalized_rect,
    pub read_only: bool,
    pub visible: bool,
    pub printable: bool,
    pub text: paperbox_string,
    pub maximum_length: i32,
    pub multiline: bool,
    pub password: bool,
    pub format_hint: paperbox_string,
    pub checked: bool,
    pub on_state: paperbox_string,
    pub no_toggle_to_off: bool,
    pub radios_in_unison: bool,
    pub button_caption: paperbox_string,
    pub push_button_action: paperbox_form_push_button_action,
    pub choices: paperbox_string_list,
    pub export_values: paperbox_string_list,
    pub current_choices: paperbox_i32_list,
    pub editable_combo: bool,
    pub multi_select: bool,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_field_list {
    pub items: *mut paperbox_form_field,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_text_value {
    pub text: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_check_value {
    pub checked: bool,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_choice_selection {
    pub selected_indices: paperbox_i32_list,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_choice_custom_text {
    pub text: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub union paperbox_form_value_data {
    pub text: paperbox_form_text_value,
    pub check: paperbox_form_check_value,
    pub choice_selection: paperbox_form_choice_selection,
    pub choice_custom_text: paperbox_form_choice_custom_text,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_value {
    pub kind: paperbox_form_value_kind,
    pub data: paperbox_form_value_data,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_update_request {
    pub handle: paperbox_string,
    pub value: paperbox_form_value,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_reset_request {
    pub handle: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_button_click_request {
    pub handle: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_field_state {
    pub handle: paperbox_string,
    pub value: paperbox_form_value,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_field_state_list {
    pub items: *mut paperbox_form_field_state,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_form_update_response {
    pub affected_fields: paperbox_form_field_state_list,
    pub affected_pages: paperbox_i32_list,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_value {
    pub kind: paperbox_value_kind,
    pub data: paperbox_value_data,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_value_object_entry {
    pub key: paperbox_string,
    pub value: paperbox_value,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_value_list {
    pub items: *mut paperbox_value,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_value_object_list {
    pub items: *mut paperbox_value_object_entry,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub union paperbox_value_data {
    pub boolean: bool,
    pub integer: i64,
    pub number: f64,
    pub string: paperbox_string,
    pub bytes: paperbox_bytes,
    pub array: paperbox_value_list,
    pub object: paperbox_value_object_list,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_annotation_appearance {
    pub icon: paperbox_string,
    pub font_name: paperbox_string,
    pub font_size: f64,
    pub text_color: u32,
    pub border_width: f64,
    pub alignment: i32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_annotation_style {
    pub has_appearance: bool,
    pub appearance: paperbox_annotation_appearance,
    pub has_border_width: bool,
    pub border_width: f64,
    pub has_interior_color: bool,
    pub interior_color: u32,
    pub has_intent: bool,
    pub intent: paperbox_annotation_intent,
    pub has_first_line_ending: bool,
    pub first_line_ending: paperbox_annotation_line_ending,
    pub has_last_line_ending: bool,
    pub last_line_ending: paperbox_annotation_line_ending,
    pub has_closed: bool,
    pub closed: bool,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_annotation_extras {
    pub points: paperbox_point_list,
    pub quads: paperbox_quad_list,
    pub ink_paths: paperbox_point_list_list,
    pub callout: paperbox_point_list,
    pub style: paperbox_annotation_style,
    pub caret_symbol_p: bool,
    pub extension: paperbox_value_object_list,
    pub has_stamp_image: bool,
    pub stamp_image: paperbox_bytes,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_annotation {
    pub subtype: paperbox_annotation_type,
    pub uuid: paperbox_string,
    pub x0: f64,
    pub y0: f64,
    pub x1: f64,
    pub y1: f64,
    pub contents: paperbox_string,
    pub author: paperbox_string,
    pub creation_date: paperbox_timestamp,
    pub modification_date: paperbox_timestamp,
    pub color: u32,
    pub flags: i32,
    pub extras: paperbox_annotation_extras,
    pub native_index: i32,
    pub pdf_object_number: i32,
    pub handle: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_annotation_list {
    pub items: *mut paperbox_annotation,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_annotation_handle {
    pub value: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_page_info {
    pub number: i32,
    pub geometry: paperbox_page_geometry,
    pub annotations: paperbox_annotation_list,
    pub signature_fields: paperbox_signature_field_list,
    pub links: paperbox_link_list,
    pub form_fields: paperbox_form_field_list,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_page_info_list {
    pub items: *mut paperbox_page_info,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_page_links {
    pub page: i32,
    pub links: paperbox_link_list,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_page_links_list {
    pub items: *mut paperbox_page_links,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_layer_entry {
    pub id: i32,
    pub depth: i32,
    pub name: paperbox_string,
    pub r#type: paperbox_layer_type,
    pub selected: bool,
    pub locked: bool,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_layer_entry_list {
    pub items: *mut paperbox_layer_entry,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_set_layer_request {
    pub generation: u64,
    pub id: i32,
    pub selected: bool,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_layers_response {
    pub generation: u64,
    pub entries: paperbox_layer_entry_list,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_export_profile {
    pub id: paperbox_export_profile_id,
    pub representation: paperbox_export_representation,
    pub content: paperbox_export_content,
    pub supported_flags: u32,
    pub includes_unsaved_changes: bool,
    pub synchronous: bool,
    pub asynchronous: bool,
    pub cancellation: paperbox_export_cancellation,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_export_profile_list {
    pub items: *mut paperbox_export_profile,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_output_format_info {
    pub id: paperbox_string,
    pub mime_type: paperbox_string,
    pub extensions: paperbox_string_list,
    pub profiles: paperbox_export_profile_list,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_output_format_list {
    pub items: *mut paperbox_output_format_info,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_export_options {
    pub format_id: paperbox_string,
    pub profile_id: paperbox_export_profile_id,
    pub pages: paperbox_i32_list,
    pub flags: u32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_signature_appearance {
    pub elements: u8,
    pub reason: paperbox_string,
    pub location: paperbox_string,
    pub signing_epoch_seconds: i64,
    pub signing_display_date: paperbox_string,
    pub background_image: paperbox_bytes,
    pub draw_border: bool,
    pub emblem_image: paperbox_bytes,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_sign_options {
    pub page: i32,
    pub rectangle: paperbox_normalized_rect,
    pub certificate_nickname: paperbox_string,
    pub certificate_subject_common_name: paperbox_string,
    pub existing_field_object_number: i32,
    pub appearance: paperbox_signature_appearance,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_signing_input {
    pub certificate_nickname: paperbox_string,
    pub digest: [u8; 32],
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_cms_result {
    pub result: paperbox_signing_result,
    pub details: paperbox_string,
    pub cms: paperbox_bytes,
}

pub type paperbox_signing_provider_fn = Option<
    unsafe extern "C" fn(
        user_data: *mut c_void,
        input: *const paperbox_signing_input,
        out: *mut paperbox_cms_result,
    ),
>;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_sign_response {
    pub result: paperbox_signing_result,
    pub details: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_protection_status {
    pub id: paperbox_string,
    pub category: paperbox_protection_category,
    pub state: paperbox_protection_state,
    pub required: bool,
    pub version: paperbox_string,
    pub diagnostic: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_protection_status_list {
    pub items: *mut paperbox_protection_status,
    pub length: usize,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_sandbox_status {
    pub platform: paperbox_string,
    pub profile: paperbox_string,
    pub protections: paperbox_protection_status_list,
    pub diagnostics: paperbox_string_list,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_cache_usage {
    pub ocr_bytes: u64,
    pub epub_accelerator_bytes: u64,
    pub pdf_toc_bytes: u64,
    pub errors: i32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_cache_cleanup {
    pub files_removed: i32,
    pub dirs_removed: i32,
    pub errors: i32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_launch_options {
    pub binary: paperbox_string,
    pub tess_data_directories: paperbox_string_list,
    pub cache_root: paperbox_string,
    pub bubblewrap: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_open_options {
    pub r#type: paperbox_document_type,
    pub password: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_opened_document {
    pub pages: paperbox_page_info_list,
    pub document_epoch: u64,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_operation_failed_event {
    pub message: paperbox_string,
    pub code: paperbox_status,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_worker_died_event {
    pub exit_code: i32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_worker_restarted_event {
    pub reserved: u8,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_worker_unavailable_event {
    pub reserved: u8,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_ocr_done_event {
    pub job_id: u64,
    pub page: i32,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_page_links_ready_event {
    pub epoch: u64,
    pub pages: paperbox_page_links_list,
    pub resource_limited: bool,
    pub error: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_export_progress_event {
    pub job_id: u64,
    pub completed: i32,
    pub total: i32,
    pub phase: paperbox_export_phase,
    pub error: paperbox_string,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub union paperbox_event_data {
    pub operation_failed: paperbox_operation_failed_event,
    pub worker_died: paperbox_worker_died_event,
    pub worker_restarted: paperbox_worker_restarted_event,
    pub worker_unavailable: paperbox_worker_unavailable_event,
    pub ocr_done: paperbox_ocr_done_event,
    pub page_links_ready: paperbox_page_links_ready_event,
    pub export_progress: paperbox_export_progress_event,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_event {
    pub kind: paperbox_event_kind,
    pub data: paperbox_event_data,
}

#[repr(C)]
#[derive(Copy, Clone)]
pub struct paperbox_event_list {
    pub items: *mut paperbox_event,
    pub length: usize,
}

#[repr(C)]
pub struct paperbox_client {
    _private: [u8; 0],
}

pub type paperbox_wakeup_fn = Option<unsafe extern "C" fn(user_data: *mut c_void)>;

unsafe extern "C" {
    pub fn paperbox_string_clear(value: *mut paperbox_string);
    pub fn paperbox_bytes_clear(value: *mut paperbox_bytes);
    pub fn paperbox_error_clear(error: *mut paperbox_error);

    pub fn paperbox_launch_options_default() -> paperbox_launch_options;
    pub fn paperbox_open_options_default() -> paperbox_open_options;
    pub fn paperbox_page_render_request_default() -> paperbox_page_render_request;
    pub fn paperbox_epub_layout_settings_default() -> paperbox_epub_layout_settings;
    pub fn paperbox_document_settings_default() -> paperbox_document_settings;
    pub fn paperbox_annotation_appearance_default() -> paperbox_annotation_appearance;
    pub fn paperbox_annotation_style_default() -> paperbox_annotation_style;
    pub fn paperbox_annotation_extras_default() -> paperbox_annotation_extras;
    pub fn paperbox_annotation_default() -> paperbox_annotation;
    pub fn paperbox_export_profile_default() -> paperbox_export_profile;
    pub fn paperbox_export_options_default() -> paperbox_export_options;
    pub fn paperbox_set_layer_request_default() -> paperbox_set_layer_request;
    pub fn paperbox_signature_appearance_default() -> paperbox_signature_appearance;
    pub fn paperbox_sign_options_default() -> paperbox_sign_options;
    pub fn paperbox_form_text_value_default() -> paperbox_form_text_value;
    pub fn paperbox_form_check_value_default() -> paperbox_form_check_value;
    pub fn paperbox_form_choice_selection_default() -> paperbox_form_choice_selection;
    pub fn paperbox_form_choice_custom_text_default() -> paperbox_form_choice_custom_text;
    pub fn paperbox_form_value_default() -> paperbox_form_value;
    pub fn paperbox_form_update_request_default() -> paperbox_form_update_request;
    pub fn paperbox_form_reset_request_default() -> paperbox_form_reset_request;
    pub fn paperbox_form_button_click_request_default() -> paperbox_form_button_click_request;

    pub fn paperbox_is_editable_annotation_type(r#type: paperbox_annotation_type) -> bool;
    pub fn paperbox_annotation_flag_value(flag: paperbox_annotation_flag) -> i32;
    pub fn paperbox_document_type_is_reflowable(r#type: paperbox_document_type) -> bool;
    pub fn paperbox_document_type_to_mime(
        r#type: paperbox_document_type,
        out: *mut paperbox_string,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_document_type_from_mime(mime: *const c_char) -> paperbox_document_type;
    pub fn paperbox_normalized_to_user_space(
        value: paperbox_point,
        page_width_points: f64,
        page_height_points: f64,
    ) -> paperbox_point;
    pub fn paperbox_user_space_to_normalized(
        value: paperbox_point,
        page_width_points: f64,
        page_height_points: f64,
    ) -> paperbox_point;
    pub fn paperbox_theme_background(theme: paperbox_document_theme) -> u32;
    pub fn paperbox_theme_split_rgb(
        color: u32,
        out_red: *mut i32,
        out_green: *mut i32,
        out_blue: *mut i32,
    );
    pub fn paperbox_is_valid_epub_custom_css_base64(encoded: *const c_char, length: usize) -> bool;
    pub fn paperbox_is_valid_layers_response(response: *const paperbox_layers_response) -> bool;
    pub fn paperbox_sandbox_status_is_fully_hardened(
        status: *const paperbox_sandbox_status,
    ) -> bool;
    pub fn paperbox_sandbox_status_is_partially_active(
        status: *const paperbox_sandbox_status,
    ) -> bool;
    pub fn paperbox_find_export_profile(
        formats: *const paperbox_output_format_list,
        options: *const paperbox_export_options,
        asynchronous: bool,
        page_count: i32,
        out_profile: *mut paperbox_export_profile,
        error: *mut paperbox_error,
    ) -> paperbox_status;

    pub fn paperbox_load_cached_ocr(
        root: *const c_char,
        document_hash: *const c_char,
        page: i32,
        language: *const c_char,
        dpi: i32,
        out: *mut paperbox_text_box_list,
    ) -> bool;
    pub fn paperbox_store_cached_ocr(
        root: *const c_char,
        document_hash: *const c_char,
        page: i32,
        language: *const c_char,
        dpi: i32,
        boxes: *const paperbox_text_box,
        box_count: usize,
    ) -> bool;
    pub fn paperbox_measure_cache_usage(root: *const c_char) -> paperbox_cache_usage;
    pub fn paperbox_cache_usage_total_bytes(usage: *const paperbox_cache_usage) -> u64;
    pub fn paperbox_clear_caches(
        root: *const c_char,
        kind: paperbox_cache_kind,
    ) -> paperbox_cache_cleanup;
    pub fn paperbox_prune_caches(
        root: *const c_char,
        cutoff_unix_milliseconds: i64,
    ) -> paperbox_cache_cleanup;
    pub fn paperbox_log_write(
        level: paperbox_log_level,
        component: *const c_char,
        message: *const c_char,
    );

    pub fn paperbox_client_create(error: *mut paperbox_error) -> *mut paperbox_client;
    pub fn paperbox_client_destroy(client: *mut paperbox_client);
    pub fn paperbox_client_start_session(
        client: *mut paperbox_client,
        options: *const paperbox_launch_options,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_stop(client: *mut paperbox_client);
    pub fn paperbox_client_is_connected(client: *const paperbox_client) -> bool;
    pub fn paperbox_client_worker_memory_bytes(
        client: *const paperbox_client,
        out_bytes: *mut u64,
    ) -> bool;
    pub fn paperbox_client_state(client: *const paperbox_client) -> paperbox_state;
    pub fn paperbox_client_restart_count(client: *const paperbox_client) -> u64;
    pub fn paperbox_client_document_epoch(client: *const paperbox_client) -> u64;
    pub fn paperbox_client_sandbox_status(
        client: *const paperbox_client,
        out: *mut paperbox_sandbox_status,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_sandbox_status_clear(status: *mut paperbox_sandbox_status);
    pub fn paperbox_client_engine_version(
        client: *const paperbox_client,
        out: *mut paperbox_string,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_uses_system_mupdf(client: *const paperbox_client) -> bool;
    pub fn paperbox_client_commit_session_ready(client: *mut paperbox_client);
    pub fn paperbox_client_commit_session_failed(client: *mut paperbox_client);
    pub fn paperbox_client_set_event_wakeup(
        client: *mut paperbox_client,
        wakeup: paperbox_wakeup_fn,
        user_data: *mut c_void,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_take_events(
        client: *mut paperbox_client,
        out: *mut paperbox_event_list,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_event_list_clear(events: *mut paperbox_event_list);

    pub fn paperbox_client_open(
        client: *mut paperbox_client,
        path: *const c_char,
        options: *const paperbox_open_options,
        out: *mut paperbox_opened_document,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_open_data(
        client: *mut paperbox_client,
        data: *const u8,
        length: usize,
        options: *const paperbox_open_options,
        out: *mut paperbox_opened_document,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_opened_document_clear(document: *mut paperbox_opened_document);
    pub fn paperbox_client_close(client: *mut paperbox_client) -> bool;
    pub fn paperbox_client_resolve_link(
        client: *const paperbox_client,
        uri: *const c_char,
        out: *mut paperbox_resolved_link,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_resolved_link_clear(link: *mut paperbox_resolved_link);
    pub fn paperbox_client_extract_page_text(
        client: *const paperbox_client,
        page: i32,
        dpi_x: f64,
        dpi_y: f64,
        skip_annots: bool,
        out: *mut paperbox_text_box_list,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_text_box_list_clear(boxes: *mut paperbox_text_box_list);
    pub fn paperbox_client_submit_ocr_page(
        client: *const paperbox_client,
        page: i32,
        language: *const c_char,
        dpi: i32,
        out_job_id: *mut u64,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_take_ocr_result(
        client: *const paperbox_client,
        job_id: u64,
        out: *mut paperbox_ocr_result,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_ocr_result_clear(result: *mut paperbox_ocr_result);
    pub fn paperbox_client_cancel_ocr_jobs(client: *const paperbox_client) -> bool;
    pub fn paperbox_client_fonts(
        client: *const paperbox_client,
        page: i32,
        out: *mut paperbox_font_list,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_font_list_clear(fonts: *mut paperbox_font_list);
    pub fn paperbox_client_embedded_files(
        client: *const paperbox_client,
        out_present: *mut bool,
        out: *mut paperbox_embedded_file_list,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_embedded_file_list_clear(files: *mut paperbox_embedded_file_list);
    pub fn paperbox_client_synopsis(
        client: *const paperbox_client,
        allow_heuristic: bool,
        out_present: *mut bool,
        out_generated_synopsis: *mut bool,
        out: *mut paperbox_outline_node_list,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_outline_node_list_clear(nodes: *mut paperbox_outline_node_list);
    pub fn paperbox_client_layers(
        client: *const paperbox_client,
        out_present: *mut bool,
        out: *mut paperbox_layers_response,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_set_layer(
        client: *const paperbox_client,
        request: *const paperbox_set_layer_request,
        out_present: *mut bool,
        out: *mut paperbox_layers_response,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_layers_response_clear(response: *mut paperbox_layers_response);
    pub fn paperbox_client_get_document_info(
        client: *const paperbox_client,
        keys: *const paperbox_string,
        key_count: usize,
        out: *mut paperbox_document_metadata,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_document_metadata_clear(metadata: *mut paperbox_document_metadata);
    pub fn paperbox_client_add_annotation(
        client: *const paperbox_client,
        page: i32,
        annotation: *const paperbox_annotation,
        out_present: *mut bool,
        out: *mut paperbox_annotation_handle,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_annotation_handle_clear(handle: *mut paperbox_annotation_handle);
    pub fn paperbox_client_modify_annotation(
        client: *const paperbox_client,
        page: i32,
        handle: *const c_char,
        annotation: *const paperbox_annotation,
        appearance: bool,
    ) -> bool;
    pub fn paperbox_client_remove_annotation(
        client: *const paperbox_client,
        page: i32,
        handle: *const c_char,
    ) -> bool;
    pub fn paperbox_client_query_output_formats(
        client: *const paperbox_client,
        out: *mut paperbox_output_format_list,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_output_format_list_clear(formats: *mut paperbox_output_format_list);
    pub fn paperbox_client_export_to_file(
        client: *const paperbox_client,
        target: *const c_char,
        options: *const paperbox_export_options,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_submit_export(
        client: *const paperbox_client,
        target: *const c_char,
        options: *const paperbox_export_options,
        out_job_id: *mut u64,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_sign_to_file(
        client: *const paperbox_client,
        options: *const paperbox_sign_options,
        provider: paperbox_signing_provider_fn,
        user_data: *mut c_void,
        target: *const c_char,
        out: *mut paperbox_sign_response,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_sign_response_clear(response: *mut paperbox_sign_response);
    pub fn paperbox_client_update_form(
        client: *const paperbox_client,
        request: *const paperbox_form_update_request,
        out_present: *mut bool,
        out: *mut paperbox_form_update_response,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_reset_form(
        client: *const paperbox_client,
        request: *const paperbox_form_reset_request,
        out_present: *mut bool,
        out: *mut paperbox_form_update_response,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_click_form_button(
        client: *const paperbox_client,
        request: *const paperbox_form_button_click_request,
        out_present: *mut bool,
        out: *mut paperbox_form_update_response,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_form_update_response_clear(response: *mut paperbox_form_update_response);
    pub fn paperbox_client_apply_settings(
        client: *const paperbox_client,
        settings: *const paperbox_document_settings,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_client_render_async(
        client: *mut paperbox_client,
        request: *const paperbox_page_render_request,
        error: *mut paperbox_error,
    ) -> *mut paperbox_render_job;
    pub fn paperbox_render_job_destroy(job: *mut paperbox_render_job);
    pub fn paperbox_render_job_wait_for(
        job: *const paperbox_render_job,
        timeout_milliseconds: i64,
    ) -> bool;
    pub fn paperbox_render_job_take_result(
        job: *mut paperbox_render_job,
        out: *mut paperbox_rendered_page,
        error: *mut paperbox_error,
    ) -> paperbox_status;
    pub fn paperbox_render_job_cancel(job: *const paperbox_render_job);
    pub fn paperbox_rendered_page_clear(page: *mut paperbox_rendered_page);
    pub fn paperbox_frame_clone(frame: *const paperbox_frame) -> *mut paperbox_frame;
    pub fn paperbox_frame_is_valid(frame: *const paperbox_frame) -> bool;
    pub fn paperbox_frame_width(frame: *const paperbox_frame) -> i32;
    pub fn paperbox_frame_height(frame: *const paperbox_frame) -> i32;
    pub fn paperbox_frame_stride(frame: *const paperbox_frame) -> i32;
    pub fn paperbox_frame_pixels(frame: *const paperbox_frame, out_length: *mut usize)
    -> *const u8;
    pub fn paperbox_frame_destroy(frame: *mut paperbox_frame);
}
