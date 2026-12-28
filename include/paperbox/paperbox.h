// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_PAPERBOX_H
#define PAPERBOX_PAPERBOX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Resource and settings limits enforced by the public API and worker.
#define PAPERBOX_MAX_SHARED_FRAME_BYTES (128U * 1024U * 1024U)
#define PAPERBOX_MAX_TILED_RENDER_DIMENSION 65534
#define PAPERBOX_MAX_DOCUMENT_ANTIALIASING 8
#define PAPERBOX_MAX_DOCUMENT_IMAGE_QUALITY 2
#define PAPERBOX_MIN_DOCUMENT_MEMORY_CACHE_BYTES (32LL * 1024LL * 1024LL)
#define PAPERBOX_MAX_DOCUMENT_MEMORY_CACHE_BYTES (256LL * 1024LL * 1024LL)
#define PAPERBOX_MAX_SIGNATURE_EMBLEM_DIMENSION 1024U
#define PAPERBOX_MIN_EPUB_FONT_SIZE 10
#define PAPERBOX_MAX_EPUB_FONT_SIZE 20
#define PAPERBOX_MAX_EPUB_CUSTOM_CSS_CHARACTERS 1000U
#define PAPERBOX_MAX_ANNOTATIONS_PER_PAGE 2048U
#define PAPERBOX_MAX_ANNOTATIONS_PER_DOCUMENT 32768U
#define PAPERBOX_MAX_ANNOTATION_POINTS 4096U
#define PAPERBOX_MAX_ANNOTATION_QUADS 4096U
#define PAPERBOX_MAX_ANNOTATION_INK_PATHS 1024U
#define PAPERBOX_MAX_ANNOTATION_CALLOUT_POINTS 3U
#define PAPERBOX_MAX_ANNOTATION_INK_POINTS 32768U
#define PAPERBOX_MAX_STAMP_IMAGE_BYTES (4U * 1024U * 1024U)
#define PAPERBOX_MAX_STAMP_IMAGE_DIMENSION 1024U

/// OCR resolution presets shared by callers and the cache.
#define PAPERBOX_OCR_FAST_DPI 150
#define PAPERBOX_OCR_BALANCED_DPI 225
#define PAPERBOX_OCR_ACCURACY_DPI 300

/// Idle-trim aggressiveness levels for the worker's memory trim on idle.
#define PAPERBOX_IDLE_TRIM_OFF 0
#define PAPERBOX_IDLE_TRIM_CONSERVATIVE 1
#define PAPERBOX_IDLE_TRIM_BALANCED 2
#define PAPERBOX_IDLE_TRIM_AGGRESSIVE 3

/// Viewing-palette colors.
#define PAPERBOX_THEME_DEFAULT_BACKGROUND 0xFFFFFFU
#define PAPERBOX_THEME_TWILIGHT_BACKGROUND 0xD0CAB8U
#define PAPERBOX_THEME_TWILIGHT_FOREGROUND 0x000000U
#define PAPERBOX_THEME_DUSK_BACKGROUND 0x303134U
#define PAPERBOX_THEME_DARK_BACKGROUND 0x202124U
#define PAPERBOX_THEME_DARK_FOREGROUND 0xDADCE0U

/// Destination-coordinate presence bits for paperbox_viewport::coordinate_mask.
#define PAPERBOX_VIEWPORT_COORDINATE_X (1U << 0)
#define PAPERBOX_VIEWPORT_COORDINATE_Y (1U << 1)

/// Signature appearance element bitmasks.
#define PAPERBOX_SIGNATURE_ELEMENT_DEFAULT 0x7FU
#define PAPERBOX_SIGNATURE_ELEMENT_SIMPLE 0x0CU

/// Convenience initializer for a borrowed string literal.
#define PAPERBOX_STRING_LITERAL(value) { (value), sizeof(value) - 1U }

/// Borrowed UTF-8 bytes. data may be null when length is zero. Returned values
/// are owned by their containing object until that object's clear function is
/// called.
typedef struct paperbox_string {
    const char* data;
    size_t length;
} paperbox_string;

/// Borrowed byte buffer. data may be null when length is zero. Returned values
/// are owned by their containing object until that object's clear function is
/// called.
typedef struct paperbox_bytes {
    const uint8_t* data;
    size_t length;
} paperbox_bytes;

typedef struct paperbox_string_list {
    paperbox_string* items;
    size_t length;
} paperbox_string_list;

typedef struct paperbox_i32_list {
    int32_t* items;
    size_t length;
} paperbox_i32_list;

typedef struct paperbox_i64_list {
    int64_t* items;
    size_t length;
} paperbox_i64_list;

/// Operation status. PAPERBOX_STATUS_OK is never used as an operation failure.
/// Every operation with an out parameter resets that parameter to empty before
/// returning, including on failure. Callers must zero-initialize an output or
/// clear its previous contents before reusing it.
typedef enum paperbox_status {
    PAPERBOX_STATUS_OK = 0,
    PAPERBOX_STATUS_INVALID_REQUEST = 1,
    PAPERBOX_STATUS_NOT_OPEN = 2,
    PAPERBOX_STATUS_PERMISSION_DENIED = 3,
    PAPERBOX_STATUS_NOT_FOUND = 4,
    PAPERBOX_STATUS_RESOURCE_LIMIT = 5,
    PAPERBOX_STATUS_CANCELLED = 6,
    PAPERBOX_STATUS_UNAVAILABLE = 7,
    PAPERBOX_STATUS_INTERNAL = 8,
    PAPERBOX_STATUS_PASSWORD_REQUIRED = 9,
    PAPERBOX_STATUS_IO = 10,
    PAPERBOX_STATUS_STALE_DOCUMENT = 11,
} paperbox_status;

/// Stable category and diagnostic for a failed operation.
typedef struct paperbox_error {
    paperbox_status code;
    paperbox_string message;
} paperbox_error;

typedef enum paperbox_state {
    PAPERBOX_STATE_STOPPED = 0,
    PAPERBOX_STATE_READY = 1,
    PAPERBOX_STATE_RECOVERING = 2,
    PAPERBOX_STATE_FAILED = 3,
} paperbox_state;

typedef enum paperbox_document_type {
    PAPERBOX_DOCUMENT_TYPE_PDF = 0,
    PAPERBOX_DOCUMENT_TYPE_EPUB = 1,
    PAPERBOX_DOCUMENT_TYPE_MOBI = 2,
    PAPERBOX_DOCUMENT_TYPE_KINDLE = 3,
    PAPERBOX_DOCUMENT_TYPE_XPS = 4,
    PAPERBOX_DOCUMENT_TYPE_UNKNOWN = 255,
} paperbox_document_type;

typedef enum paperbox_ocr_status {
    PAPERBOX_OCR_STATUS_SUCCESS = 0,
    PAPERBOX_OCR_STATUS_CANCELLED = 1,
    PAPERBOX_OCR_STATUS_FAILED = 2,
    PAPERBOX_OCR_STATUS_UNAVAILABLE = 3,
} paperbox_ocr_status;

typedef enum paperbox_annotation_type {
    PAPERBOX_ANNOTATION_TYPE_TEXT = 0,
    PAPERBOX_ANNOTATION_TYPE_LINK = 1,
    PAPERBOX_ANNOTATION_TYPE_FREE_TEXT = 2,
    PAPERBOX_ANNOTATION_TYPE_LINE = 3,
    PAPERBOX_ANNOTATION_TYPE_SQUARE = 4,
    PAPERBOX_ANNOTATION_TYPE_CIRCLE = 5,
    PAPERBOX_ANNOTATION_TYPE_POLYGON = 6,
    PAPERBOX_ANNOTATION_TYPE_POLY_LINE = 7,
    PAPERBOX_ANNOTATION_TYPE_HIGHLIGHT = 8,
    PAPERBOX_ANNOTATION_TYPE_UNDERLINE = 9,
    PAPERBOX_ANNOTATION_TYPE_SQUIGGLY = 10,
    PAPERBOX_ANNOTATION_TYPE_STRIKE_OUT = 11,
    PAPERBOX_ANNOTATION_TYPE_REDACT = 12,
    PAPERBOX_ANNOTATION_TYPE_STAMP = 13,
    PAPERBOX_ANNOTATION_TYPE_CARET = 14,
    PAPERBOX_ANNOTATION_TYPE_INK = 15,
    PAPERBOX_ANNOTATION_TYPE_POPUP = 16,
    PAPERBOX_ANNOTATION_TYPE_FILE_ATTACHMENT = 17,
    PAPERBOX_ANNOTATION_TYPE_SOUND = 18,
    PAPERBOX_ANNOTATION_TYPE_MOVIE = 19,
    PAPERBOX_ANNOTATION_TYPE_RICH_MEDIA = 20,
    PAPERBOX_ANNOTATION_TYPE_WIDGET = 21,
    PAPERBOX_ANNOTATION_TYPE_SCREEN = 22,
    PAPERBOX_ANNOTATION_TYPE_PRINTER_MARK = 23,
    PAPERBOX_ANNOTATION_TYPE_TRAP_NET = 24,
    PAPERBOX_ANNOTATION_TYPE_WATERMARK = 25,
    PAPERBOX_ANNOTATION_TYPE_THREE_D = 26,
    PAPERBOX_ANNOTATION_TYPE_PROJECTION = 27,
    PAPERBOX_ANNOTATION_TYPE_UNKNOWN = -1,
} paperbox_annotation_type;

typedef enum paperbox_annotation_flag {
    PAPERBOX_ANNOTATION_FLAG_INVISIBLE = 1 << 0,
    PAPERBOX_ANNOTATION_FLAG_HIDDEN = 1 << 1,
    PAPERBOX_ANNOTATION_FLAG_PRINT = 1 << 2,
    PAPERBOX_ANNOTATION_FLAG_NO_ZOOM = 1 << 3,
    PAPERBOX_ANNOTATION_FLAG_NO_ROTATE = 1 << 4,
    PAPERBOX_ANNOTATION_FLAG_NO_VIEW = 1 << 5,
    PAPERBOX_ANNOTATION_FLAG_READ_ONLY = 1 << 6,
    PAPERBOX_ANNOTATION_FLAG_LOCKED = 1 << 7,
    PAPERBOX_ANNOTATION_FLAG_TOGGLE_NO_VIEW = 1 << 8,
    PAPERBOX_ANNOTATION_FLAG_LOCKED_CONTENTS = 1 << 9,
} paperbox_annotation_flag;

typedef enum paperbox_annotation_line_ending {
    PAPERBOX_ANNOTATION_LINE_ENDING_NONE = 0,
    PAPERBOX_ANNOTATION_LINE_ENDING_SQUARE = 1,
    PAPERBOX_ANNOTATION_LINE_ENDING_CIRCLE = 2,
    PAPERBOX_ANNOTATION_LINE_ENDING_DIAMOND = 3,
    PAPERBOX_ANNOTATION_LINE_ENDING_OPEN_ARROW = 4,
    PAPERBOX_ANNOTATION_LINE_ENDING_CLOSED_ARROW = 5,
    PAPERBOX_ANNOTATION_LINE_ENDING_BUTT = 6,
    PAPERBOX_ANNOTATION_LINE_ENDING_R_OPEN_ARROW = 7,
    PAPERBOX_ANNOTATION_LINE_ENDING_R_CLOSED_ARROW = 8,
    PAPERBOX_ANNOTATION_LINE_ENDING_SLASH = 9,
} paperbox_annotation_line_ending;

typedef enum paperbox_annotation_intent {
    PAPERBOX_ANNOTATION_INTENT_DEFAULT = 0,
    PAPERBOX_ANNOTATION_INTENT_FREE_TEXT_CALLOUT = 1,
    PAPERBOX_ANNOTATION_INTENT_FREE_TEXT_TYPEWRITER = 2,
    PAPERBOX_ANNOTATION_INTENT_LINE_ARROW = 3,
    PAPERBOX_ANNOTATION_INTENT_LINE_DIMENSION = 4,
    PAPERBOX_ANNOTATION_INTENT_POLY_LINE_DIMENSION = 5,
    PAPERBOX_ANNOTATION_INTENT_POLYGON_CLOUD = 6,
    PAPERBOX_ANNOTATION_INTENT_POLYGON_DIMENSION = 7,
    PAPERBOX_ANNOTATION_INTENT_STAMP_IMAGE = 8,
    PAPERBOX_ANNOTATION_INTENT_STAMP_SNAPSHOT = 9,
    PAPERBOX_ANNOTATION_INTENT_UNKNOWN = 255,
} paperbox_annotation_intent;

typedef enum paperbox_font_type {
    PAPERBOX_FONT_TYPE_UNKNOWN = 0,
    PAPERBOX_FONT_TYPE_TYPE1 = 1,
    PAPERBOX_FONT_TYPE_TYPE1C = 2,
    PAPERBOX_FONT_TYPE_TYPE1COT = 3,
    PAPERBOX_FONT_TYPE_TYPE3 = 4,
    PAPERBOX_FONT_TYPE_TRUE_TYPE = 5,
    PAPERBOX_FONT_TYPE_TRUE_TYPE_OT = 6,
    PAPERBOX_FONT_TYPE_CID_TYPE0 = 7,
    PAPERBOX_FONT_TYPE_CID_TYPE0C = 8,
    PAPERBOX_FONT_TYPE_CID_TYPE0COT = 9,
    PAPERBOX_FONT_TYPE_CID_TRUE_TYPE = 10,
    PAPERBOX_FONT_TYPE_CID_TRUE_TYPE_OT = 11,
} paperbox_font_type;

typedef enum paperbox_font_embed_type {
    PAPERBOX_FONT_EMBED_TYPE_NOT_EMBEDDED = 0,
    PAPERBOX_FONT_EMBED_TYPE_EMBEDDED_SUBSET = 1,
    PAPERBOX_FONT_EMBED_TYPE_FULLY_EMBEDDED = 2,
} paperbox_font_embed_type;

typedef enum paperbox_epub_page_size {
    PAPERBOX_EPUB_PAGE_SIZE_B5 = 0,
    PAPERBOX_EPUB_PAGE_SIZE_A5 = 1,
    PAPERBOX_EPUB_PAGE_SIZE_SIX_BY_NINE = 2,
    PAPERBOX_EPUB_PAGE_SIZE_LETTER = 3,
    PAPERBOX_EPUB_PAGE_SIZE_A3 = 4,
} paperbox_epub_page_size;

typedef enum paperbox_epub_font_family {
    PAPERBOX_EPUB_FONT_FAMILY_DEFAULT = 0,
    PAPERBOX_EPUB_FONT_FAMILY_SERIF = 1,
    PAPERBOX_EPUB_FONT_FAMILY_SANS_SERIF = 2,
    PAPERBOX_EPUB_FONT_FAMILY_MONOSPACE = 3,
} paperbox_epub_font_family;

typedef enum paperbox_epub_line_spacing {
    PAPERBOX_EPUB_LINE_SPACING_DENSE = 0,
    PAPERBOX_EPUB_LINE_SPACING_NORMAL = 1,
    PAPERBOX_EPUB_LINE_SPACING_SPARSE = 2,
} paperbox_epub_line_spacing;

typedef enum paperbox_document_theme {
    PAPERBOX_DOCUMENT_THEME_DEFAULT = 0,
    PAPERBOX_DOCUMENT_THEME_TWILIGHT = 1,
    PAPERBOX_DOCUMENT_THEME_DUSK = 2,
    PAPERBOX_DOCUMENT_THEME_DARK = 3,
} paperbox_document_theme;

typedef enum paperbox_export_representation {
    PAPERBOX_EXPORT_REPRESENTATION_NATIVE = 0,
    PAPERBOX_EXPORT_REPRESENTATION_VECTOR = 1,
    PAPERBOX_EXPORT_REPRESENTATION_RASTER = 2,
    PAPERBOX_EXPORT_REPRESENTATION_TEXT = 3,
    PAPERBOX_EXPORT_REPRESENTATION_ORIGINAL_SOURCE = 4,
} paperbox_export_representation;

typedef enum paperbox_export_content {
    PAPERBOX_EXPORT_CONTENT_LIVE_DOCUMENT = 0,
    PAPERBOX_EXPORT_CONTENT_ORIGINAL_SOURCE = 1,
} paperbox_export_content;

typedef enum paperbox_export_cancellation {
    PAPERBOX_EXPORT_CANCELLATION_QUEUED_ONLY = 0,
    PAPERBOX_EXPORT_CANCELLATION_ACTIVE_COOPERATIVE = 1,
    PAPERBOX_EXPORT_CANCELLATION_DRAIN_AND_DISCARD = 2,
} paperbox_export_cancellation;

typedef enum paperbox_export_profile_id {
    PAPERBOX_EXPORT_PROFILE_ID_INVALID = 0,
    PAPERBOX_EXPORT_PROFILE_ID_NATIVE = 1,
    PAPERBOX_EXPORT_PROFILE_ID_PRINT = 2,
    PAPERBOX_EXPORT_PROFILE_ID_FLATTENED = 3,
    PAPERBOX_EXPORT_PROFILE_ID_WITH_REFERENCES = 4,
    PAPERBOX_EXPORT_PROFILE_ID_SOURCE_WITH_REFERENCES = 5,
    PAPERBOX_EXPORT_PROFILE_ID_CONVERTED = 6,
} paperbox_export_profile_id;

typedef enum paperbox_export_flag {
    PAPERBOX_EXPORT_FLAG_PAGE_SELECTION = 1,
    PAPERBOX_EXPORT_FLAG_INCLUDE_ANNOTATIONS = 2,
    PAPERBOX_EXPORT_FLAG_FLATTEN_ANNOTATIONS = 4,
    PAPERBOX_EXPORT_FLAG_INCLUDE_REFERENCES = 8,
} paperbox_export_flag;

typedef enum paperbox_export_phase {
    PAPERBOX_EXPORT_PHASE_CREATING_PAGES = 0,
    PAPERBOX_EXPORT_PHASE_FINALIZING = 1,
    PAPERBOX_EXPORT_PHASE_SUCCEEDED = 2,
    PAPERBOX_EXPORT_PHASE_FAILED = 3,
} paperbox_export_phase;

typedef enum paperbox_protection_category {
    PAPERBOX_PROTECTION_CATEGORY_FILESYSTEM = 0,
    PAPERBOX_PROTECTION_CATEGORY_NETWORK = 1,
    PAPERBOX_PROTECTION_CATEGORY_SYSCALL = 2,
    PAPERBOX_PROTECTION_CATEGORY_PROCESS = 3,
    PAPERBOX_PROTECTION_CATEGORY_RESOURCES = 4,
    PAPERBOX_PROTECTION_CATEGORY_MEMORY = 5,
    PAPERBOX_PROTECTION_CATEGORY_TRANSPORT = 6,
    PAPERBOX_PROTECTION_CATEGORY_OTHER = 7,
} paperbox_protection_category;

typedef enum paperbox_protection_state {
    PAPERBOX_PROTECTION_STATE_UNKNOWN = 0,
    PAPERBOX_PROTECTION_STATE_ENFORCED = 1,
    PAPERBOX_PROTECTION_STATE_UNAVAILABLE = 2,
    PAPERBOX_PROTECTION_STATE_DISABLED = 3,
    PAPERBOX_PROTECTION_STATE_FAILED = 4,
} paperbox_protection_state;

typedef enum paperbox_public_key_algorithm {
    PAPERBOX_PUBLIC_KEY_ALGORITHM_RSA = 0,
    PAPERBOX_PUBLIC_KEY_ALGORITHM_DSA = 1,
    PAPERBOX_PUBLIC_KEY_ALGORITHM_EC = 2,
    PAPERBOX_PUBLIC_KEY_ALGORITHM_UNKNOWN = 3,
} paperbox_public_key_algorithm;

typedef enum paperbox_signature_status {
    PAPERBOX_SIGNATURE_STATUS_UNKNOWN = 0,
    PAPERBOX_SIGNATURE_STATUS_VALID = 1,
    PAPERBOX_SIGNATURE_STATUS_INVALID = 2,
    PAPERBOX_SIGNATURE_STATUS_DIGEST_MISMATCH = 3,
    PAPERBOX_SIGNATURE_STATUS_DECODING_ERROR = 4,
    PAPERBOX_SIGNATURE_STATUS_GENERIC_ERROR = 5,
    PAPERBOX_SIGNATURE_STATUS_NOT_FOUND = 6,
    PAPERBOX_SIGNATURE_STATUS_NOT_VERIFIED = 7,
} paperbox_signature_status;

typedef enum paperbox_certificate_status {
    PAPERBOX_CERTIFICATE_STATUS_UNKNOWN = 0,
    PAPERBOX_CERTIFICATE_STATUS_TRUSTED = 1,
    PAPERBOX_CERTIFICATE_STATUS_UNTRUSTED_ISSUER = 2,
    PAPERBOX_CERTIFICATE_STATUS_UNKNOWN_ISSUER = 3,
    PAPERBOX_CERTIFICATE_STATUS_REVOKED = 4,
    PAPERBOX_CERTIFICATE_STATUS_EXPIRED = 5,
    PAPERBOX_CERTIFICATE_STATUS_GENERIC_ERROR = 6,
    PAPERBOX_CERTIFICATE_STATUS_NOT_VERIFIED = 7,
    PAPERBOX_CERTIFICATE_STATUS_VERIFICATION_IN_PROGRESS = 8,
} paperbox_certificate_status;

typedef enum paperbox_hash_algorithm {
    PAPERBOX_HASH_ALGORITHM_UNKNOWN = 0,
    PAPERBOX_HASH_ALGORITHM_MD2 = 1,
    PAPERBOX_HASH_ALGORITHM_MD5 = 2,
    PAPERBOX_HASH_ALGORITHM_SHA1 = 3,
    PAPERBOX_HASH_ALGORITHM_SHA256 = 4,
    PAPERBOX_HASH_ALGORITHM_SHA384 = 5,
    PAPERBOX_HASH_ALGORITHM_SHA512 = 6,
    PAPERBOX_HASH_ALGORITHM_SHA224 = 7,
} paperbox_hash_algorithm;

typedef enum paperbox_signing_result {
    PAPERBOX_SIGNING_RESULT_SUCCESS = 0,
    PAPERBOX_SIGNING_RESULT_GENERIC_ERROR = 1,
    PAPERBOX_SIGNING_RESULT_FIELD_ALREADY_SIGNED = 2,
    PAPERBOX_SIGNING_RESULT_KEY_MISSING = 3,
    PAPERBOX_SIGNING_RESULT_WRITE_FAILED = 4,
    PAPERBOX_SIGNING_RESULT_USER_CANCELLED = 5,
    PAPERBOX_SIGNING_RESULT_BAD_PASSPHRASE = 6,
} paperbox_signing_result;

typedef enum paperbox_form_field_type {
    PAPERBOX_FORM_FIELD_TYPE_TEXT = 0,
    PAPERBOX_FORM_FIELD_TYPE_CHECK_BOX = 1,
    PAPERBOX_FORM_FIELD_TYPE_RADIO_BUTTON = 2,
    PAPERBOX_FORM_FIELD_TYPE_COMBO_BOX = 3,
    PAPERBOX_FORM_FIELD_TYPE_LIST_BOX = 4,
    PAPERBOX_FORM_FIELD_TYPE_PUSH_BUTTON = 5,
} paperbox_form_field_type;

typedef enum paperbox_form_push_button_action {
    PAPERBOX_FORM_PUSH_BUTTON_ACTION_NONE = 0,
    PAPERBOX_FORM_PUSH_BUTTON_ACTION_RESET = 1,
    PAPERBOX_FORM_PUSH_BUTTON_ACTION_JAVASCRIPT = 2,
} paperbox_form_push_button_action;

typedef enum paperbox_layer_type {
    PAPERBOX_LAYER_TYPE_LABEL = 0,
    PAPERBOX_LAYER_TYPE_CHECK_BOX = 1,
    PAPERBOX_LAYER_TYPE_RADIO_BUTTON = 2,
} paperbox_layer_type;

typedef enum paperbox_cache_kind {
    PAPERBOX_CACHE_KIND_ALL = 0,
    PAPERBOX_CACHE_KIND_OCR = 1,
    PAPERBOX_CACHE_KIND_EPUB_ACCELERATOR = 2,
    PAPERBOX_CACHE_KIND_PDF_TOC = 3,
} paperbox_cache_kind;

typedef enum paperbox_log_level {
    PAPERBOX_LOG_LEVEL_CRITICAL = 0,
    PAPERBOX_LOG_LEVEL_WARNING = 1,
    PAPERBOX_LOG_LEVEL_DEBUG = 2,
} paperbox_log_level;

typedef enum paperbox_value_kind {
    PAPERBOX_VALUE_KIND_NULL = 0,
    PAPERBOX_VALUE_KIND_BOOL = 1,
    PAPERBOX_VALUE_KIND_INTEGER = 2,
    PAPERBOX_VALUE_KIND_DOUBLE = 3,
    PAPERBOX_VALUE_KIND_STRING = 4,
    PAPERBOX_VALUE_KIND_BYTES = 5,
    PAPERBOX_VALUE_KIND_ARRAY = 6,
    PAPERBOX_VALUE_KIND_OBJECT = 7,
} paperbox_value_kind;

typedef enum paperbox_form_value_kind {
    PAPERBOX_FORM_VALUE_KIND_TEXT = 0,
    PAPERBOX_FORM_VALUE_KIND_CHECK = 1,
    PAPERBOX_FORM_VALUE_KIND_CHOICE_SELECTION = 2,
    PAPERBOX_FORM_VALUE_KIND_CHOICE_CUSTOM_TEXT = 3,
} paperbox_form_value_kind;

typedef enum paperbox_event_kind {
    PAPERBOX_EVENT_KIND_OPERATION_FAILED = 0,
    PAPERBOX_EVENT_KIND_WORKER_DIED = 1,
    PAPERBOX_EVENT_KIND_WORKER_RESTARTED = 2,
    PAPERBOX_EVENT_KIND_WORKER_UNAVAILABLE = 3,
    PAPERBOX_EVENT_KIND_OCR_DONE = 4,
    PAPERBOX_EVENT_KIND_PAGE_LINKS_READY = 5,
    PAPERBOX_EVENT_KIND_EXPORT_PROGRESS = 6,
} paperbox_event_kind;

typedef struct paperbox_timestamp {
    bool valid;
    int64_t unix_milliseconds;
} paperbox_timestamp;

typedef struct paperbox_text_box {
    paperbox_string text;
    double left;
    double top;
    double right;
    double bottom;
    bool end_of_line;
} paperbox_text_box;

typedef struct paperbox_text_box_list {
    paperbox_text_box* items;
    size_t length;
} paperbox_text_box_list;

typedef struct paperbox_ocr_result {
    paperbox_ocr_status status;
    paperbox_text_box_list boxes;
} paperbox_ocr_result;

typedef struct paperbox_point {
    double x;
    double y;
} paperbox_point;

typedef struct paperbox_point_list {
    paperbox_point* items;
    size_t length;
} paperbox_point_list;

typedef struct paperbox_point_list_list {
    paperbox_point_list* items;
    size_t length;
} paperbox_point_list_list;

typedef struct paperbox_quad {
    paperbox_point upper_left;
    paperbox_point upper_right;
    paperbox_point lower_right;
    paperbox_point lower_left;
} paperbox_quad;

typedef struct paperbox_quad_list {
    paperbox_quad* items;
    size_t length;
} paperbox_quad_list;

typedef struct paperbox_normalized_rect {
    double left;
    double top;
    double right;
    double bottom;
} paperbox_normalized_rect;

typedef struct paperbox_viewport {
    int32_t page;
    double normalized_x;
    double normalized_y;
    uint8_t coordinate_mask;
} paperbox_viewport;

typedef struct paperbox_resolved_link {
    bool external;
    paperbox_string uri;
    paperbox_viewport viewport;
    bool valid;
} paperbox_resolved_link;

typedef struct paperbox_link {
    double left;
    double top;
    double right;
    double bottom;
    paperbox_resolved_link target;
} paperbox_link;

typedef struct paperbox_link_list {
    paperbox_link* items;
    size_t length;
} paperbox_link_list;

typedef struct paperbox_render_tile {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} paperbox_render_tile;

typedef struct paperbox_page_render_request {
    int32_t page;
    int32_t width;
    int32_t height;
    bool has_tile;
    paperbox_render_tile tile;
    bool include_links;
    bool has_document_epoch;
    uint64_t document_epoch;
} paperbox_page_render_request;

typedef struct paperbox_render_links {
    uint64_t generation;
    paperbox_link_list links;
    paperbox_string error;
} paperbox_render_links;

typedef struct paperbox_frame paperbox_frame;

typedef struct paperbox_rendered_page {
    paperbox_frame* frame;
    paperbox_render_links links;
    uint64_t document_epoch;
} paperbox_rendered_page;

typedef struct paperbox_render_job paperbox_render_job;

typedef struct paperbox_font {
    paperbox_string name;
    paperbox_string file;
    paperbox_font_type type;
    paperbox_font_embed_type embed_type;
} paperbox_font;

typedef struct paperbox_font_list {
    paperbox_font* items;
    size_t length;
} paperbox_font_list;

typedef struct paperbox_embedded_file {
    paperbox_string name;
    paperbox_string description;
    int64_t size;
    paperbox_timestamp creation_date;
    paperbox_timestamp modification_date;
    paperbox_bytes data;
    bool content_too_large;
} paperbox_embedded_file;

typedef struct paperbox_embedded_file_list {
    paperbox_embedded_file* items;
    size_t length;
} paperbox_embedded_file_list;

typedef struct paperbox_page_geometry {
    double width_points;
    double height_points;
    double duration;
    paperbox_string label;
} paperbox_page_geometry;

typedef struct paperbox_epub_layout_settings {
    int32_t font_size;
    paperbox_epub_line_spacing line_spacing;
    paperbox_epub_page_size page_size;
    paperbox_epub_font_family font_family;
    bool ignore_builtin_css;
    paperbox_string custom_css_base64;
} paperbox_epub_layout_settings;

typedef struct paperbox_document_settings {
    int32_t graphics_antialiasing;
    int32_t text_antialiasing;
    int32_t image_quality;
    bool interpolate_images;
    int64_t memory_cache_bytes;
    int32_t idle_trim_aggressiveness;
    uint32_t paper_color_rgb;
    paperbox_epub_layout_settings epub;
    bool form_javascript_enabled;
    bool overprint_simulation;
    paperbox_document_theme document_theme;
} paperbox_document_settings;

typedef struct paperbox_document_capabilities {
    bool save_changes;
    bool edit_annotations;
    bool sign;
    bool layers;
} paperbox_document_capabilities;

typedef struct paperbox_metadata_entry {
    paperbox_string key;
    paperbox_string value;
} paperbox_metadata_entry;

typedef struct paperbox_metadata_entry_list {
    paperbox_metadata_entry* items;
    size_t length;
} paperbox_metadata_entry_list;

typedef struct paperbox_document_metadata {
    paperbox_metadata_entry_list values;
    int32_t page_count;
    paperbox_string mime_type;
    paperbox_document_capabilities capabilities;
} paperbox_document_metadata;

typedef struct paperbox_outline_node paperbox_outline_node;

typedef struct paperbox_outline_node_list {
    paperbox_outline_node* items;
    size_t length;
} paperbox_outline_node_list;

struct paperbox_outline_node {
    paperbox_string title;
    bool open;
    paperbox_resolved_link link;
    paperbox_outline_node_list children;
};

typedef struct paperbox_certificate {
    bool null;
    int32_t version;
    paperbox_bytes serial_number;
    paperbox_string issuer_common_name;
    paperbox_string issuer_distinguished_name;
    paperbox_string issuer_email;
    paperbox_string issuer_organization;
    paperbox_string subject_common_name;
    paperbox_string subject_distinguished_name;
    paperbox_string subject_email;
    paperbox_string subject_organization;
    paperbox_string nickname;
    paperbox_timestamp validity_start;
    paperbox_timestamp validity_end;
    uint32_t key_usage;
    paperbox_bytes public_key;
    int32_t public_key_type;
    int32_t public_key_strength;
    bool self_signed;
    paperbox_bytes der;
} paperbox_certificate;

typedef struct paperbox_signature_field {
    int32_t page;
    int32_t object_number;
    paperbox_string partial_name;
    paperbox_string fully_qualified_name;
    bool read_only;
    bool visible;
    paperbox_string signer_name;
    paperbox_string signer_subject_dn;
    paperbox_string reason;
    paperbox_string location;
    paperbox_timestamp signing_time;
    paperbox_string sub_filter;
    double left;
    double top;
    double right;
    double bottom;
    paperbox_signature_status signature_status;
    paperbox_certificate_status certificate_status;
    paperbox_certificate_status certificate_status_at_signing_time;
    paperbox_certificate_status certificate_status_current;
    paperbox_timestamp certificate_validation_time;
    bool has_trusted_timestamp;
    paperbox_hash_algorithm hash_algorithm;
    paperbox_certificate certificate;
    paperbox_i64_list byte_range;
    paperbox_bytes cms_signature;
    bool signs_total_document;
    bool signed_field;
} paperbox_signature_field;

typedef struct paperbox_signature_field_list {
    paperbox_signature_field* items;
    size_t length;
} paperbox_signature_field_list;

typedef struct paperbox_form_field {
    paperbox_string handle;
    int32_t page;
    int32_t pdf_object_number;
    int32_t field_object_number;
    paperbox_form_field_type type;
    paperbox_string partial_name;
    paperbox_string ui_name;
    paperbox_string fully_qualified_name;
    paperbox_string group_name;
    paperbox_normalized_rect rectangle;
    bool read_only;
    bool visible;
    bool printable;
    paperbox_string text;
    int32_t maximum_length;
    bool multiline;
    bool password;
    paperbox_string format_hint;
    bool checked;
    paperbox_string on_state;
    bool no_toggle_to_off;
    bool radios_in_unison;
    paperbox_string button_caption;
    paperbox_form_push_button_action push_button_action;
    paperbox_string_list choices;
    paperbox_string_list export_values;
    paperbox_i32_list current_choices;
    bool editable_combo;
    bool multi_select;
} paperbox_form_field;

typedef struct paperbox_form_field_list {
    paperbox_form_field* items;
    size_t length;
} paperbox_form_field_list;

typedef struct paperbox_form_text_value {
    paperbox_string text;
} paperbox_form_text_value;

typedef struct paperbox_form_check_value {
    bool checked;
} paperbox_form_check_value;

typedef struct paperbox_form_choice_selection {
    paperbox_i32_list selected_indices;
} paperbox_form_choice_selection;

typedef struct paperbox_form_choice_custom_text {
    paperbox_string text;
} paperbox_form_choice_custom_text;

typedef struct paperbox_form_value {
    paperbox_form_value_kind kind;

    union {
        paperbox_form_text_value text;
        paperbox_form_check_value check;
        paperbox_form_choice_selection choice_selection;
        paperbox_form_choice_custom_text choice_custom_text;
    } data;
} paperbox_form_value;

typedef struct paperbox_form_update_request {
    paperbox_string handle;
    paperbox_form_value value;
} paperbox_form_update_request;

typedef struct paperbox_form_reset_request {
    paperbox_string handle;
} paperbox_form_reset_request;

typedef struct paperbox_form_button_click_request {
    paperbox_string handle;
} paperbox_form_button_click_request;

typedef struct paperbox_form_field_state {
    paperbox_string handle;
    paperbox_form_value value;
} paperbox_form_field_state;

typedef struct paperbox_form_field_state_list {
    paperbox_form_field_state* items;
    size_t length;
} paperbox_form_field_state_list;

typedef struct paperbox_form_update_response {
    paperbox_form_field_state_list affected_fields;
    paperbox_i32_list affected_pages;
} paperbox_form_update_response;

typedef struct paperbox_value paperbox_value;
typedef struct paperbox_value_object_entry paperbox_value_object_entry;

typedef struct paperbox_value_list {
    paperbox_value* items;
    size_t length;
} paperbox_value_list;

typedef struct paperbox_value_object_list {
    paperbox_value_object_entry* items;
    size_t length;
} paperbox_value_object_list;

struct paperbox_value {
    paperbox_value_kind kind;

    union {
        bool boolean;
        int64_t integer;
        double number;
        paperbox_string string;
        paperbox_bytes bytes;
        paperbox_value_list array;
        paperbox_value_object_list object;
    } data;
};

struct paperbox_value_object_entry {
    paperbox_string key;
    paperbox_value value;
};

typedef struct paperbox_annotation_appearance {
    paperbox_string icon;
    paperbox_string font_name;
    double font_size;
    uint32_t text_color;
    double border_width;
    int32_t alignment;
} paperbox_annotation_appearance;

typedef struct paperbox_annotation_style {
    bool has_appearance;
    paperbox_annotation_appearance appearance;
    bool has_border_width;
    double border_width;
    bool has_interior_color;
    uint32_t interior_color;
    bool has_intent;
    paperbox_annotation_intent intent;
    bool has_first_line_ending;
    paperbox_annotation_line_ending first_line_ending;
    bool has_last_line_ending;
    paperbox_annotation_line_ending last_line_ending;
    bool has_closed;
    bool closed;
} paperbox_annotation_style;

typedef struct paperbox_annotation_extras {
    paperbox_point_list points;
    paperbox_quad_list quads;
    paperbox_point_list_list ink_paths;
    paperbox_point_list callout;
    paperbox_annotation_style style;
    bool caret_symbol_p;
    paperbox_value_object_list extension;
    bool has_stamp_image;
    paperbox_bytes stamp_image;
} paperbox_annotation_extras;

typedef struct paperbox_annotation {
    paperbox_annotation_type subtype;
    paperbox_string uuid;
    double x0;
    double y0;
    double x1;
    double y1;
    paperbox_string contents;
    paperbox_string author;
    paperbox_timestamp creation_date;
    paperbox_timestamp modification_date;
    uint32_t color;
    int32_t flags;
    paperbox_annotation_extras extras;
    int32_t native_index;
    int32_t pdf_object_number;
    paperbox_string handle;
} paperbox_annotation;

typedef struct paperbox_annotation_list {
    paperbox_annotation* items;
    size_t length;
} paperbox_annotation_list;

typedef struct paperbox_annotation_handle {
    paperbox_string value;
} paperbox_annotation_handle;

typedef struct paperbox_page_info {
    int32_t number;
    paperbox_page_geometry geometry;
    paperbox_annotation_list annotations;
    paperbox_signature_field_list signature_fields;
    paperbox_link_list links;
    paperbox_form_field_list form_fields;
} paperbox_page_info;

typedef struct paperbox_page_info_list {
    paperbox_page_info* items;
    size_t length;
} paperbox_page_info_list;

typedef struct paperbox_page_links {
    int32_t page;
    paperbox_link_list links;
} paperbox_page_links;

typedef struct paperbox_page_links_list {
    paperbox_page_links* items;
    size_t length;
} paperbox_page_links_list;

typedef struct paperbox_layer_entry {
    int32_t id;
    int32_t depth;
    paperbox_string name;
    paperbox_layer_type type;
    bool selected;
    bool locked;
} paperbox_layer_entry;

typedef struct paperbox_layer_entry_list {
    paperbox_layer_entry* items;
    size_t length;
} paperbox_layer_entry_list;

typedef struct paperbox_set_layer_request {
    uint64_t generation;
    int32_t id;
    bool selected;
} paperbox_set_layer_request;

typedef struct paperbox_layers_response {
    uint64_t generation;
    paperbox_layer_entry_list entries;
} paperbox_layers_response;

typedef struct paperbox_export_profile {
    paperbox_export_profile_id id;
    paperbox_export_representation representation;
    paperbox_export_content content;
    uint32_t supported_flags;
    bool includes_unsaved_changes;
    bool synchronous;
    bool asynchronous;
    paperbox_export_cancellation cancellation;
} paperbox_export_profile;

typedef struct paperbox_export_profile_list {
    paperbox_export_profile* items;
    size_t length;
} paperbox_export_profile_list;

typedef struct paperbox_output_format_info {
    paperbox_string id;
    paperbox_string mime_type;
    paperbox_string_list extensions;
    paperbox_export_profile_list profiles;
} paperbox_output_format_info;

typedef struct paperbox_output_format_list {
    paperbox_output_format_info* items;
    size_t length;
} paperbox_output_format_list;

typedef struct paperbox_export_options {
    paperbox_string format_id;
    paperbox_export_profile_id profile_id;
    paperbox_i32_list pages;
    uint32_t flags;
} paperbox_export_options;

typedef struct paperbox_signature_appearance {
    uint8_t elements;
    paperbox_string reason;
    paperbox_string location;
    int64_t signing_epoch_seconds;
    paperbox_string signing_display_date;
    paperbox_bytes background_image;
    bool draw_border;
    paperbox_bytes emblem_image;
} paperbox_signature_appearance;

typedef struct paperbox_sign_options {
    int32_t page;
    paperbox_normalized_rect rectangle;
    paperbox_string certificate_nickname;
    paperbox_string certificate_subject_common_name;
    int32_t existing_field_object_number;
    paperbox_signature_appearance appearance;
} paperbox_sign_options;

typedef struct paperbox_signing_input {
    paperbox_string certificate_nickname;
    uint8_t digest[32];
} paperbox_signing_input;

/// Borrowed callback result. The callback retains ownership of details and cms
/// storage, which must remain valid until paperbox_client_sign_to_file returns;
/// the host reads them after the callback returns. details and cms may be null
/// when their lengths are zero. The provider runs synchronously on the I/O
/// thread without client locks. It must not reenter the client, throw, or
/// longjmp, and must finish within the operation budget.
typedef struct paperbox_cms_result {
    paperbox_signing_result result;
    paperbox_string details;
    paperbox_bytes cms;
} paperbox_cms_result;

typedef void (*paperbox_signing_provider_fn)(void* user_data,
                                             const paperbox_signing_input* input,
                                             paperbox_cms_result* out);

typedef struct paperbox_sign_response {
    paperbox_signing_result result;
    paperbox_string details;
} paperbox_sign_response;

typedef struct paperbox_protection_status {
    paperbox_string id;
    paperbox_protection_category category;
    paperbox_protection_state state;
    bool required;
    paperbox_string version;
    paperbox_string diagnostic;
} paperbox_protection_status;

typedef struct paperbox_protection_status_list {
    paperbox_protection_status* items;
    size_t length;
} paperbox_protection_status_list;

typedef struct paperbox_sandbox_status {
    paperbox_string platform;
    paperbox_string profile;
    paperbox_protection_status_list protections;
    paperbox_string_list diagnostics;
} paperbox_sandbox_status;

typedef struct paperbox_cache_usage {
    uint64_t ocr_bytes;
    uint64_t epub_accelerator_bytes;
    uint64_t pdf_toc_bytes;
    int32_t errors;
} paperbox_cache_usage;

typedef struct paperbox_cache_cleanup {
    int32_t files_removed;
    int32_t dirs_removed;
    int32_t errors;
} paperbox_cache_cleanup;

typedef struct paperbox_launch_options {
    paperbox_string binary;
    paperbox_string_list tess_data_directories;
    paperbox_string cache_root;
    paperbox_string bubblewrap;
} paperbox_launch_options;

typedef struct paperbox_open_options {
    paperbox_document_type type;
    paperbox_string password;
} paperbox_open_options;

typedef struct paperbox_opened_document {
    paperbox_page_info_list pages;
    uint64_t document_epoch;
} paperbox_opened_document;

typedef struct paperbox_operation_failed_event {
    paperbox_string message;
    paperbox_status code;
} paperbox_operation_failed_event;

typedef struct paperbox_worker_died_event {
    int32_t exit_code;
} paperbox_worker_died_event;

typedef struct paperbox_worker_restarted_event {
    uint8_t reserved;
} paperbox_worker_restarted_event;

typedef struct paperbox_worker_unavailable_event {
    uint8_t reserved;
} paperbox_worker_unavailable_event;

typedef struct paperbox_ocr_done_event {
    uint64_t job_id;
    int32_t page;
} paperbox_ocr_done_event;

typedef struct paperbox_page_links_ready_event {
    uint64_t epoch;
    paperbox_page_links_list pages;
    bool resource_limited;
    paperbox_string error;
} paperbox_page_links_ready_event;

typedef struct paperbox_export_progress_event {
    uint64_t job_id;
    int32_t completed;
    int32_t total;
    paperbox_export_phase phase;
    paperbox_string error;
} paperbox_export_progress_event;

typedef struct paperbox_event {
    paperbox_event_kind kind;

    union {
        paperbox_operation_failed_event operation_failed;
        paperbox_worker_died_event worker_died;
        paperbox_worker_restarted_event worker_restarted;
        paperbox_worker_unavailable_event worker_unavailable;
        paperbox_ocr_done_event ocr_done;
        paperbox_page_links_ready_event page_links_ready;
        paperbox_export_progress_event export_progress;
    } data;
} paperbox_event;

typedef struct paperbox_event_list {
    paperbox_event* items;
    size_t length;
} paperbox_event_list;

typedef struct paperbox_client paperbox_client;
/// Short wakeup invoked on the I/O thread when events become available. It
/// must not reenter the client, throw, or longjmp. user_data must remain valid
/// until the callback is cleared or the client is destroyed. Clearing or
/// replacing a callback waits for an active invocation to finish.
typedef void (*paperbox_wakeup_fn)(void* user_data);

/// Releases a string returned by a Paperbox function and resets it to empty.
void paperbox_string_clear(paperbox_string* value);
/// Releases a byte buffer returned by a Paperbox function and resets it to
/// empty.
void paperbox_bytes_clear(paperbox_bytes* value);
/// Releases an error returned by a Paperbox function and resets it to empty.
void paperbox_error_clear(paperbox_error* error);

paperbox_launch_options paperbox_launch_options_default(void);
paperbox_open_options paperbox_open_options_default(void);
paperbox_page_render_request paperbox_page_render_request_default(void);
paperbox_epub_layout_settings paperbox_epub_layout_settings_default(void);
paperbox_document_settings paperbox_document_settings_default(void);
paperbox_annotation_appearance paperbox_annotation_appearance_default(void);
paperbox_annotation_style paperbox_annotation_style_default(void);
paperbox_annotation_extras paperbox_annotation_extras_default(void);
paperbox_annotation paperbox_annotation_default(void);
paperbox_export_profile paperbox_export_profile_default(void);
paperbox_export_options paperbox_export_options_default(void);
paperbox_set_layer_request paperbox_set_layer_request_default(void);
paperbox_signature_appearance paperbox_signature_appearance_default(void);
paperbox_sign_options paperbox_sign_options_default(void);
paperbox_form_text_value paperbox_form_text_value_default(void);
paperbox_form_check_value paperbox_form_check_value_default(void);
paperbox_form_choice_selection paperbox_form_choice_selection_default(void);
paperbox_form_choice_custom_text paperbox_form_choice_custom_text_default(void);
paperbox_form_value paperbox_form_value_default(void);
paperbox_form_update_request paperbox_form_update_request_default(void);
paperbox_form_reset_request paperbox_form_reset_request_default(void);
paperbox_form_button_click_request paperbox_form_button_click_request_default(void);

/// Model helpers mirroring the C++ public helpers.
bool paperbox_is_editable_annotation_type(paperbox_annotation_type type);
int32_t paperbox_annotation_flag_value(paperbox_annotation_flag flag);
bool paperbox_document_type_is_reflowable(paperbox_document_type type);
paperbox_status
paperbox_document_type_to_mime(paperbox_document_type type, paperbox_string* out, paperbox_error* error);
paperbox_document_type paperbox_document_type_from_mime(const char* mime);
paperbox_point
paperbox_normalized_to_user_space(paperbox_point value, double page_width_points, double page_height_points);
paperbox_point
paperbox_user_space_to_normalized(paperbox_point value, double page_width_points, double page_height_points);
uint32_t paperbox_theme_background(paperbox_document_theme theme);
void paperbox_theme_split_rgb(uint32_t color, int32_t* out_red, int32_t* out_green, int32_t* out_blue);
bool paperbox_is_valid_epub_custom_css_base64(const char* encoded, size_t length);
bool paperbox_is_valid_layers_response(const paperbox_layers_response* response);
bool paperbox_sandbox_status_is_fully_hardened(const paperbox_sandbox_status* status);
bool paperbox_sandbox_status_is_partially_active(const paperbox_sandbox_status* status);
paperbox_status paperbox_find_export_profile(const paperbox_output_format_list* formats,
                                             const paperbox_export_options* options,
                                             bool asynchronous,
                                             int32_t page_count,
                                             paperbox_export_profile* out_profile,
                                             paperbox_error* error);

/// Cache helpers.
bool paperbox_load_cached_ocr(const char* root,
                              const char* document_hash,
                              int32_t page,
                              const char* language,
                              int32_t dpi,
                              paperbox_text_box_list* out);
bool paperbox_store_cached_ocr(const char* root,
                               const char* document_hash,
                               int32_t page,
                               const char* language,
                               int32_t dpi,
                               const paperbox_text_box* boxes,
                               size_t box_count);
paperbox_cache_usage paperbox_measure_cache_usage(const char* root);
uint64_t paperbox_cache_usage_total_bytes(const paperbox_cache_usage* usage);
paperbox_cache_cleanup paperbox_clear_caches(const char* root, paperbox_cache_kind kind);
paperbox_cache_cleanup paperbox_prune_caches(const char* root, int64_t cutoff_unix_milliseconds);

/// Diagnostic logging helper.
void paperbox_log_write(paperbox_log_level level, const char* component, const char* message);

/// Client lifecycle and queries. Calls on one client are thread-safe; the
/// caller must stop using the client before destroying it.
paperbox_client* paperbox_client_create(paperbox_error* error);
void paperbox_client_destroy(paperbox_client* client);
paperbox_status
paperbox_client_start_session(paperbox_client* client, const paperbox_launch_options* options, paperbox_error* error);
void paperbox_client_stop(paperbox_client* client);
bool paperbox_client_is_connected(const paperbox_client* client);
bool paperbox_client_worker_memory_bytes(const paperbox_client* client, uint64_t* out_bytes);
paperbox_state paperbox_client_state(const paperbox_client* client);
uint64_t paperbox_client_restart_count(const paperbox_client* client);
uint64_t paperbox_client_document_epoch(const paperbox_client* client);
paperbox_status
paperbox_client_sandbox_status(const paperbox_client* client, paperbox_sandbox_status* out, paperbox_error* error);
void paperbox_sandbox_status_clear(paperbox_sandbox_status* status);
paperbox_status
paperbox_client_engine_version(const paperbox_client* client, paperbox_string* out, paperbox_error* error);
bool paperbox_client_uses_system_mupdf(const paperbox_client* client);
void paperbox_client_commit_session_ready(paperbox_client* client);
void paperbox_client_commit_session_failed(paperbox_client* client);
paperbox_status paperbox_client_set_event_wakeup(paperbox_client* client,
                                                 paperbox_wakeup_fn wakeup,
                                                 void* user_data,
                                                 paperbox_error* error);
paperbox_status paperbox_client_take_events(paperbox_client* client, paperbox_event_list* out, paperbox_error* error);
void paperbox_event_list_clear(paperbox_event_list* events);

/// Document operations.
paperbox_status paperbox_client_open(paperbox_client* client,
                                     const char* path,
                                     const paperbox_open_options* options,
                                     paperbox_opened_document* out,
                                     paperbox_error* error);
paperbox_status paperbox_client_open_data(paperbox_client* client,
                                          const uint8_t* data,
                                          size_t length,
                                          const paperbox_open_options* options,
                                          paperbox_opened_document* out,
                                          paperbox_error* error);
void paperbox_opened_document_clear(paperbox_opened_document* document);
bool paperbox_client_close(paperbox_client* client);
paperbox_status paperbox_client_resolve_link(const paperbox_client* client,
                                             const char* uri,
                                             paperbox_resolved_link* out,
                                             paperbox_error* error);
void paperbox_resolved_link_clear(paperbox_resolved_link* link);
paperbox_status paperbox_client_extract_page_text(const paperbox_client* client,
                                                  int32_t page,
                                                  double dpi_x,
                                                  double dpi_y,
                                                  bool skip_annots,
                                                  paperbox_text_box_list* out,
                                                  paperbox_error* error);
void paperbox_text_box_list_clear(paperbox_text_box_list* boxes);
paperbox_status paperbox_client_submit_ocr_page(const paperbox_client* client,
                                                int32_t page,
                                                const char* language,
                                                int32_t dpi,
                                                uint64_t* out_job_id,
                                                paperbox_error* error);
paperbox_status paperbox_client_take_ocr_result(const paperbox_client* client,
                                                uint64_t job_id,
                                                paperbox_ocr_result* out,
                                                paperbox_error* error);
void paperbox_ocr_result_clear(paperbox_ocr_result* result);
bool paperbox_client_cancel_ocr_jobs(const paperbox_client* client);
paperbox_status
paperbox_client_fonts(const paperbox_client* client, int32_t page, paperbox_font_list* out, paperbox_error* error);
void paperbox_font_list_clear(paperbox_font_list* fonts);
paperbox_status paperbox_client_embedded_files(const paperbox_client* client,
                                               bool* out_present,
                                               paperbox_embedded_file_list* out,
                                               paperbox_error* error);
void paperbox_embedded_file_list_clear(paperbox_embedded_file_list* files);
paperbox_status paperbox_client_synopsis(const paperbox_client* client,
                                         bool allow_heuristic,
                                         bool* out_present,
                                         bool* out_generated_synopsis,
                                         paperbox_outline_node_list* out,
                                         paperbox_error* error);
void paperbox_outline_node_list_clear(paperbox_outline_node_list* nodes);
paperbox_status paperbox_client_layers(const paperbox_client* client,
                                       bool* out_present,
                                       paperbox_layers_response* out,
                                       paperbox_error* error);
paperbox_status paperbox_client_set_layer(const paperbox_client* client,
                                          const paperbox_set_layer_request* request,
                                          bool* out_present,
                                          paperbox_layers_response* out,
                                          paperbox_error* error);
void paperbox_layers_response_clear(paperbox_layers_response* response);
paperbox_status paperbox_client_get_document_info(const paperbox_client* client,
                                                  const paperbox_string* keys,
                                                  size_t key_count,
                                                  paperbox_document_metadata* out,
                                                  paperbox_error* error);
void paperbox_document_metadata_clear(paperbox_document_metadata* metadata);

/// Annotation mutations.
paperbox_status paperbox_client_add_annotation(const paperbox_client* client,
                                               int32_t page,
                                               const paperbox_annotation* annotation,
                                               bool* out_present,
                                               paperbox_annotation_handle* out,
                                               paperbox_error* error);
void paperbox_annotation_handle_clear(paperbox_annotation_handle* handle);
bool paperbox_client_modify_annotation(const paperbox_client* client,
                                       int32_t page,
                                       const char* handle,
                                       const paperbox_annotation* annotation,
                                       bool appearance);
bool paperbox_client_remove_annotation(const paperbox_client* client, int32_t page, const char* handle);

/// Export operations.
paperbox_status paperbox_client_query_output_formats(const paperbox_client* client,
                                                     paperbox_output_format_list* out,
                                                     paperbox_error* error);
void paperbox_output_format_list_clear(paperbox_output_format_list* formats);
paperbox_status paperbox_client_export_to_file(const paperbox_client* client,
                                               const char* target,
                                               const paperbox_export_options* options,
                                               paperbox_error* error);
paperbox_status paperbox_client_submit_export(const paperbox_client* client,
                                              const char* target,
                                              const paperbox_export_options* options,
                                              uint64_t* out_job_id,
                                              paperbox_error* error);

/// Signing operations.
paperbox_status paperbox_client_sign_to_file(const paperbox_client* client,
                                             const paperbox_sign_options* options,
                                             paperbox_signing_provider_fn provider,
                                             void* user_data,
                                             const char* target,
                                             paperbox_sign_response* out,
                                             paperbox_error* error);
void paperbox_sign_response_clear(paperbox_sign_response* response);

/// Form operations.
paperbox_status paperbox_client_update_form(const paperbox_client* client,
                                            const paperbox_form_update_request* request,
                                            bool* out_present,
                                            paperbox_form_update_response* out,
                                            paperbox_error* error);
paperbox_status paperbox_client_reset_form(const paperbox_client* client,
                                           const paperbox_form_reset_request* request,
                                           bool* out_present,
                                           paperbox_form_update_response* out,
                                           paperbox_error* error);
paperbox_status paperbox_client_click_form_button(const paperbox_client* client,
                                                  const paperbox_form_button_click_request* request,
                                                  bool* out_present,
                                                  paperbox_form_update_response* out,
                                                  paperbox_error* error);
void paperbox_form_update_response_clear(paperbox_form_update_response* response);

/// Apply rendering and layout settings to the connected worker.
paperbox_status paperbox_client_apply_settings(const paperbox_client* client,
                                               const paperbox_document_settings* settings,
                                               paperbox_error* error);

/// Render jobs and retained frames.
paperbox_render_job* paperbox_client_render_async(paperbox_client* client,
                                                  const paperbox_page_render_request* request,
                                                  paperbox_error* error);
void paperbox_render_job_destroy(paperbox_render_job* job);
bool paperbox_render_job_wait_for(const paperbox_render_job* job, int64_t timeout_milliseconds);
paperbox_status
paperbox_render_job_take_result(paperbox_render_job* job, paperbox_rendered_page* out, paperbox_error* error);
void paperbox_render_job_cancel(const paperbox_render_job* job);
/// Releases the page's links, error, and retained frame and resets the page.
void paperbox_rendered_page_clear(paperbox_rendered_page* page);
/// Copies the frame's mapping and lease so it can outlive the rendered page.
paperbox_frame* paperbox_frame_clone(const paperbox_frame* frame);
bool paperbox_frame_is_valid(const paperbox_frame* frame);
int32_t paperbox_frame_width(const paperbox_frame* frame);
int32_t paperbox_frame_height(const paperbox_frame* frame);
int32_t paperbox_frame_stride(const paperbox_frame* frame);
const uint8_t* paperbox_frame_pixels(const paperbox_frame* frame, size_t* out_length);
/// Releases a frame returned by a render result or paperbox_frame_clone().
void paperbox_frame_destroy(paperbox_frame* frame);

#ifdef __cplusplus
}
#endif

#endif
