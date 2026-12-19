// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "internal.hpp"

#include <paperbox/model/geometry.hpp>
#include <paperbox/model/theme_colors.hpp>
#include <paperbox/model/validation.hpp>

#include <chrono>
#include <string>
#include <string_view>

namespace paperbox::capi {
namespace {

CacheKind cacheKindFromC(paperbox_cache_kind kind)
{
    switch (kind) {
    case PAPERBOX_CACHE_KIND_ALL:
        return CacheKind::All;
    case PAPERBOX_CACHE_KIND_OCR:
        return CacheKind::Ocr;
    case PAPERBOX_CACHE_KIND_EPUB_ACCELERATOR:
        return CacheKind::EpubAccelerator;
    case PAPERBOX_CACHE_KIND_PDF_TOC:
        return CacheKind::PdfToc;
    }
    return CacheKind::All;
}

const char* optionalCString(const char* value) noexcept
{
    return value ? value : "";
}

} // namespace

paperbox_cache_usage toC(const CacheUsage& value)
{
    return { .ocr_bytes = value.ocrBytes,
             .epub_accelerator_bytes = value.epubAcceleratorBytes,
             .pdf_toc_bytes = value.pdfTocBytes,
             .errors = value.errors };
}

paperbox_cache_cleanup toC(const CacheCleanup& value)
{
    return { .files_removed = value.filesRemoved, .dirs_removed = value.dirsRemoved, .errors = value.errors };
}

} // namespace paperbox::capi

extern "C" {

paperbox_launch_options paperbox_launch_options_default(void)
{
    return { };
}

paperbox_open_options paperbox_open_options_default(void)
{
    return { .type = PAPERBOX_DOCUMENT_TYPE_PDF, .password = { } };
}

paperbox_page_render_request paperbox_page_render_request_default(void)
{
    return { };
}

paperbox_epub_layout_settings paperbox_epub_layout_settings_default(void)
{
    const paperbox::model::EpubLayoutSettings defaults;
    return { .font_size = defaults.fontSize,
             .line_spacing = static_cast<paperbox_epub_line_spacing>(defaults.lineSpacing),
             .page_size = static_cast<paperbox_epub_page_size>(defaults.pageSize),
             .font_family = static_cast<paperbox_epub_font_family>(defaults.fontFamily),
             .ignore_builtin_css = defaults.ignoreBuiltinCss,
             .custom_css_base64 = { } };
}

paperbox_document_settings paperbox_document_settings_default(void)
{
    const paperbox::model::DocumentSettings defaults;
    paperbox_document_settings result { };
    result.graphics_antialiasing = defaults.graphicsAntialiasing;
    result.text_antialiasing = defaults.textAntialiasing;
    result.image_quality = defaults.imageQuality;
    result.interpolate_images = defaults.interpolateImages;
    result.memory_cache_bytes = defaults.memoryCacheBytes;
    result.idle_trim_aggressiveness = defaults.idleTrimAggressiveness;
    result.paper_color_rgb = defaults.paperColorRgb;
    result.epub = paperbox_epub_layout_settings_default();
    result.form_javascript_enabled = defaults.formJavaScriptEnabled;
    result.overprint_simulation = defaults.overprintSimulation;
    result.document_theme = static_cast<paperbox_document_theme>(defaults.documentTheme);
    return result;
}

paperbox_annotation_appearance paperbox_annotation_appearance_default(void)
{
    return { };
}

paperbox_annotation_style paperbox_annotation_style_default(void)
{
    return { };
}

paperbox_annotation_extras paperbox_annotation_extras_default(void)
{
    paperbox_annotation_extras result { };
    result.style = paperbox_annotation_style_default();
    return result;
}

paperbox_annotation paperbox_annotation_default(void)
{
    const paperbox::model::Annotation defaults;
    paperbox_annotation result { };
    result.subtype = static_cast<paperbox_annotation_type>(defaults.subtype);
    result.color = defaults.color;
    result.flags = defaults.flags;
    result.extras = paperbox_annotation_extras_default();
    result.native_index = defaults.nativeIndex;
    result.pdf_object_number = defaults.pdfObjectNumber;
    return result;
}

paperbox_export_profile paperbox_export_profile_default(void)
{
    const paperbox::model::ExportProfile defaults;
    paperbox_export_profile result { };
    result.id = static_cast<paperbox_export_profile_id>(defaults.id);
    result.representation = static_cast<paperbox_export_representation>(defaults.representation);
    result.content = static_cast<paperbox_export_content>(defaults.content);
    result.supported_flags = defaults.supportedFlags;
    result.includes_unsaved_changes = defaults.includesUnsavedChanges;
    result.synchronous = defaults.synchronous;
    result.asynchronous = defaults.asynchronous;
    result.cancellation = static_cast<paperbox_export_cancellation>(defaults.cancellation);
    return result;
}

paperbox_export_options paperbox_export_options_default(void)
{
    paperbox_export_options result { };
    result.profile_id = PAPERBOX_EXPORT_PROFILE_ID_INVALID;
    return result;
}

paperbox_set_layer_request paperbox_set_layer_request_default(void)
{
    const paperbox::model::SetLayerRequest defaults;
    return { .generation = defaults.generation, .id = defaults.id, .selected = defaults.selected };
}

paperbox_signature_appearance paperbox_signature_appearance_default(void)
{
    const paperbox::model::SignatureAppearance defaults;
    paperbox_signature_appearance result { };
    result.elements = defaults.elements;
    return result;
}

paperbox_sign_options paperbox_sign_options_default(void)
{
    const paperbox::model::SignOptions defaults;
    return { .page = defaults.page,
             .rectangle = { },
             .certificate_nickname = { },
             .certificate_subject_common_name = { },
             .existing_field_object_number = defaults.existingFieldObjectNumber,
             .appearance = paperbox_signature_appearance_default() };
}

paperbox_form_text_value paperbox_form_text_value_default(void)
{
    return { };
}

paperbox_form_check_value paperbox_form_check_value_default(void)
{
    return { };
}

paperbox_form_choice_selection paperbox_form_choice_selection_default(void)
{
    return { };
}

paperbox_form_choice_custom_text paperbox_form_choice_custom_text_default(void)
{
    return { };
}

paperbox_form_value paperbox_form_value_default(void)
{
    paperbox_form_value result { };
    result.kind = PAPERBOX_FORM_VALUE_KIND_TEXT;
    return result;
}

paperbox_form_update_request paperbox_form_update_request_default(void)
{
    paperbox_form_update_request result { };
    result.value = paperbox_form_value_default();
    return result;
}

paperbox_form_reset_request paperbox_form_reset_request_default(void)
{
    return { };
}

paperbox_form_button_click_request paperbox_form_button_click_request_default(void)
{
    return { };
}

bool paperbox_is_editable_annotation_type(paperbox_annotation_type type)
{
    return paperbox::model::isEditableAnnotationType(static_cast<paperbox::model::AnnotationType>(type));
}

int32_t paperbox_annotation_flag_value(paperbox_annotation_flag flag)
{
    return paperbox::model::annotationFlagValue(static_cast<paperbox::model::AnnotationFlag>(flag));
}

bool paperbox_document_type_is_reflowable(paperbox_document_type type)
{
    return paperbox::model::isReflowableDocument(static_cast<paperbox::model::DocumentType>(type));
}

paperbox_status paperbox_document_type_to_mime(paperbox_document_type type, paperbox_string* out, paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_string& result) {
        result = paperbox::capi::toCString(
            paperbox::model::documentTypeToMime(static_cast<paperbox::model::DocumentType>(type)));
    });
}

paperbox_document_type paperbox_document_type_from_mime(const char* mime)
{
    try {
        return static_cast<paperbox_document_type>(
            paperbox::model::documentTypeFromMime(paperbox::capi::optionalCString(mime)));
    } catch (...) {
        return PAPERBOX_DOCUMENT_TYPE_UNKNOWN;
    }
}

paperbox_point
paperbox_normalized_to_user_space(paperbox_point value, double page_width_points, double page_height_points)
{
    const auto result =
        paperbox::model::normalizedToUserSpace({ value.x, value.y }, page_width_points, page_height_points);
    return { result.x, result.y };
}

paperbox_point
paperbox_user_space_to_normalized(paperbox_point value, double page_width_points, double page_height_points)
{
    const auto result =
        paperbox::model::userSpaceToNormalized({ value.x, value.y }, page_width_points, page_height_points);
    return { result.x, result.y };
}

uint32_t paperbox_theme_background(paperbox_document_theme theme)
{
    return paperbox::model::theme_color::getBackground(static_cast<paperbox::model::DocumentTheme>(theme));
}

void paperbox_theme_split_rgb(uint32_t color, int32_t* out_red, int32_t* out_green, int32_t* out_blue)
{
    const auto channels = paperbox::model::theme_color::splitRgb(color);
    if (out_red)
        *out_red = channels[0];
    if (out_green)
        *out_green = channels[1];
    if (out_blue)
        *out_blue = channels[2];
}

bool paperbox_is_valid_epub_custom_css_base64(const char* encoded, size_t length)
{
    if (length != 0 && !encoded)
        return false;
    try {
        const auto input = length == 0 ? std::string_view { } : std::string_view(encoded, length);
        return paperbox::model::isValidEpubCustomCssBase64(input);
    } catch (...) {
        return false;
    }
}

bool paperbox_is_valid_layers_response(const paperbox_layers_response* response)
{
    if (!response)
        return false;
    try {
        return paperbox::model::isValidLayersResponse(paperbox::capi::fromC(*response));
    } catch (...) {
        return false;
    }
}

bool paperbox_sandbox_status_is_fully_hardened(const paperbox_sandbox_status* status)
{
    if (!status)
        return false;
    try {
        return paperbox::capi::fromC(*status).isFullyHardened();
    } catch (...) {
        return false;
    }
}

bool paperbox_sandbox_status_is_partially_active(const paperbox_sandbox_status* status)
{
    if (!status)
        return false;
    try {
        return paperbox::capi::fromC(*status).isPartiallyActive();
    } catch (...) {
        return false;
    }
}

paperbox_status paperbox_find_export_profile(const paperbox_output_format_list* formats,
                                             const paperbox_export_options* options,
                                             bool asynchronous,
                                             int32_t page_count,
                                             paperbox_export_profile* out_profile,
                                             paperbox_error* error)
{
    if (out_profile)
        *out_profile = { };
    return paperbox::capi::callStatus(error, [&] {
        if (!out_profile)
            throw paperbox::capi::InvalidInput("output profile pointer is null");
        if (!formats)
            throw paperbox::capi::InvalidInput("format list pointer is null");
        if (!options)
            throw paperbox::capi::InvalidInput("export options pointer is null");
        const auto cppFormats = paperbox::capi::fromC(*formats);
        const auto cppOptions = paperbox::capi::fromC(*options);
        std::string message;
        const auto* profile =
            paperbox::model::findExportProfile(cppFormats, cppOptions, asynchronous, page_count, &message);
        if (!profile)
            throw paperbox::capi::CppOperationError(paperbox::model::ErrorCode::NotFound,
                                                    message.empty() ? "export profile not found" : message);
        *out_profile = paperbox::capi::toC(*profile);
    });
}

bool paperbox_load_cached_ocr(const char* root,
                              const char* document_hash,
                              int32_t page,
                              const char* language,
                              int32_t dpi,
                              paperbox_text_box_list* out)
{
    if (!out)
        return false;
    paperbox::capi::clear(out);
    if (!document_hash || !language)
        return false;
    try {
        const auto result = paperbox::loadCachedOcr(
            std::filesystem::path(paperbox::capi::optionalCString(root)), document_hash, page, language, dpi);
        if (!result)
            return false;
        paperbox::capi::toC(*result, *out);
        return true;
    } catch (...) {
        paperbox::capi::clear(out);
        return false;
    }
}

bool paperbox_store_cached_ocr(const char* root,
                               const char* document_hash,
                               int32_t page,
                               const char* language,
                               int32_t dpi,
                               const paperbox_text_box* boxes,
                               size_t box_count)
{
    if (!document_hash || !language)
        return false;
    try {
        const auto input = paperbox::capi::fromCTextBoxes(boxes, box_count);
        return paperbox::storeCachedOcr(
            std::filesystem::path(paperbox::capi::optionalCString(root)), document_hash, page, language, dpi, input);
    } catch (...) {
        return false;
    }
}

paperbox_cache_usage paperbox_measure_cache_usage(const char* root)
{
    try {
        return paperbox::capi::toC(
            paperbox::measureCacheUsage(std::filesystem::path(paperbox::capi::optionalCString(root))));
    } catch (...) {
        paperbox_cache_usage result { };
        result.errors = 1;
        return result;
    }
}

uint64_t paperbox_cache_usage_total_bytes(const paperbox_cache_usage* usage)
{
    if (!usage)
        return 0;
    return usage->ocr_bytes + usage->epub_accelerator_bytes + usage->pdf_toc_bytes;
}

paperbox_cache_cleanup paperbox_clear_caches(const char* root, paperbox_cache_kind kind)
{
    try {
        return paperbox::capi::toC(paperbox::clearCaches(std::filesystem::path(paperbox::capi::optionalCString(root)),
                                                         paperbox::capi::cacheKindFromC(kind)));
    } catch (...) {
        paperbox_cache_cleanup result { };
        result.errors = 1;
        return result;
    }
}

paperbox_cache_cleanup paperbox_prune_caches(const char* root, int64_t cutoff_unix_milliseconds)
{
    try {
        const auto cutoff =
            std::chrono::system_clock::time_point(std::chrono::duration_cast<std::chrono::system_clock::duration>(
                std::chrono::milliseconds(cutoff_unix_milliseconds)));
        return paperbox::capi::toC(
            paperbox::pruneCaches(std::filesystem::path(paperbox::capi::optionalCString(root)), cutoff));
    } catch (...) {
        paperbox_cache_cleanup result { };
        result.errors = 1;
        return result;
    }
}

void paperbox_log_write(paperbox_log_level level, const char* component, const char* message)
{
    try {
        paperbox::log::Level nativeLevel;
        switch (level) {
        case PAPERBOX_LOG_LEVEL_CRITICAL:
            nativeLevel = paperbox::log::Level::Critical;
            break;
        case PAPERBOX_LOG_LEVEL_WARNING:
            nativeLevel = paperbox::log::Level::Warning;
            break;
        case PAPERBOX_LOG_LEVEL_DEBUG:
            nativeLevel = paperbox::log::Level::Debug;
            break;
        default:
            return;
        }
        paperbox::log::write(
            nativeLevel, paperbox::capi::optionalCString(component), paperbox::capi::optionalCString(message));
    } catch (...) {
    }
}

} // extern "C"
