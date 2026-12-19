// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "internal.hpp"

#include <array>
#include <map>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

namespace paperbox::capi {

void toC(const model::Timestamp& value, paperbox_timestamp& out);
void toC(const std::vector<model::Point>& source, paperbox_point_list& out);
void toC(const std::vector<std::vector<model::Point>>& source, paperbox_point_list_list& out);
void toC(const std::vector<model::Quad>& source, paperbox_quad_list& out);
void toC(const model::Value& value, paperbox_value& out);
void toC(const model::AnnotationAppearance& value, paperbox_annotation_appearance& out);
void toC(const model::AnnotationStyle& value, paperbox_annotation_style& out);
void toC(const model::AnnotationExtras& value, paperbox_annotation_extras& out);
void toC(const model::Annotation& value, paperbox_annotation& out);
void toC(const std::vector<model::Annotation>& source, paperbox_annotation_list& out);
void toC(const model::Link& value, paperbox_link& out);
void toC(const std::vector<model::Link>& source, paperbox_link_list& out);
void toC(const model::Font& value, paperbox_font& out);
void toC(const model::EmbeddedFile& value, paperbox_embedded_file& out);
void toC(const model::PageGeometry& value, paperbox_page_geometry& out);
void toC(const model::TextBox& value, paperbox_text_box& out);
void toC(const model::EpubLayoutSettings& value, paperbox_epub_layout_settings& out);
void toC(const model::DocumentSettings& value, paperbox_document_settings& out);
void toC(const model::DocumentCapabilities& value, paperbox_document_capabilities& out);
void toC(const model::OutlineNode& value, paperbox_outline_node& out);
void toC(const model::Certificate& value, paperbox_certificate& out);
void toC(const model::SignatureField& value, paperbox_signature_field& out);
void toC(const model::FormField& value, paperbox_form_field& out);
void toC(const model::FormValue& value, paperbox_form_value& out);
void toC(const model::FormFieldState& value, paperbox_form_field_state& out);
void toC(const model::PageInfo& value, paperbox_page_info& out);
void toC(const model::PageLinks& value, paperbox_page_links& out);
void toC(const model::LayerEntry& value, paperbox_layer_entry& out);
void toC(const model::ExportProfile& value, paperbox_export_profile& out);
void toC(const model::OutputFormatInfo& value, paperbox_output_format_info& out);
void toC(const model::ExportOptions& value, paperbox_export_options& out);
void toC(const model::SignatureAppearance& value, paperbox_signature_appearance& out);
void toC(const model::ProtectionStatus& value, paperbox_protection_status& out);

model::Timestamp fromC(const paperbox_timestamp& value);
model::AnnotationAppearance fromC(const paperbox_annotation_appearance& value);
model::AnnotationStyle fromC(const paperbox_annotation_style& value);
model::AnnotationExtras fromC(const paperbox_annotation_extras& value);
model::Value fromC(const paperbox_value& value);
model::Value::Object fromC(const paperbox_value_object_list& value);
model::Value::Array fromC(const paperbox_value_list& value);
model::FormValue fromC(const paperbox_form_value& value);
model::EpubLayoutSettings fromC(const paperbox_epub_layout_settings& value);
model::SignatureAppearance fromC(const paperbox_signature_appearance& value);
model::OutputFormatInfo fromC(const paperbox_output_format_info& value);
model::ExportProfile fromC(const paperbox_export_profile& value);
model::LayerEntry fromC(const paperbox_layer_entry& value);
model::TextBox fromC(const paperbox_text_box& value);

namespace {

std::filesystem::path pathFromC(paperbox_string value)
{
    return std::filesystem::path(fromCString(value));
}

std::vector<int> fromCIntList(const paperbox_i32_list& value)
{
    if (value.length != 0 && !value.items)
        throw InvalidInput("integer list pointer is null");
    std::vector<int> result;
    result.reserve(value.length);
    for (std::size_t index = 0; index < value.length; ++index)
        result.push_back(static_cast<int>(value.items[index]));
    return result;
}

std::vector<std::int32_t> fromCI32Values(const paperbox_i32_list& value)
{
    if (value.length != 0 && !value.items)
        throw InvalidInput("integer list pointer is null");
    return { value.items, value.items + value.length };
}

model::Viewport fromC(const paperbox_viewport& value)
{
    return { .page = static_cast<std::int32_t>(value.page),
             .normalizedX = value.normalized_x,
             .normalizedY = value.normalized_y,
             .coordinateMask = value.coordinate_mask };
}

model::ResolvedLink fromC(const paperbox_resolved_link& value)
{
    return { .external = value.external,
             .uri = fromCString(value.uri),
             .viewport = fromC(value.viewport),
             .valid = value.valid };
}

model::Link fromC(const paperbox_link& value)
{
    return { .left = value.left,
             .top = value.top,
             .right = value.right,
             .bottom = value.bottom,
             .target = fromC(value.target) };
}

} // namespace

void toC(const model::Timestamp& value, paperbox_timestamp& out)
{
    out.valid = value.valid;
    out.unix_milliseconds = value.unixMilliseconds;
}

void toC(const std::vector<std::string>& source, paperbox_string_list& out)
{
    convertList<paperbox_string_list, paperbox_string>(
        out, source, [](const std::string& value, paperbox_string& item) { item = toCString(value); });
}

void toC(const std::vector<int>& source, paperbox_i32_list& out)
{
    if (source.empty())
        return;
    out.items = allocArray<std::int32_t>(source.size());
    out.length = source.size();
    for (std::size_t index = 0; index < source.size(); ++index)
        out.items[index] = static_cast<std::int32_t>(source[index]);
}

void toC(const std::vector<std::int64_t>& source, paperbox_i64_list& out)
{
    if (source.empty())
        return;
    out.items = allocArray<std::int64_t>(source.size());
    out.length = source.size();
    for (std::size_t index = 0; index < source.size(); ++index)
        out.items[index] = source[index];
}

void toC(const model::Point& value, paperbox_point& out)
{
    out.x = value.x;
    out.y = value.y;
}

void toC(const std::vector<model::Point>& source, paperbox_point_list& out)
{
    convertList<paperbox_point_list, paperbox_point>(
        out, source, [](const model::Point& value, paperbox_point& item) { toC(value, item); });
}

void toC(const std::vector<std::vector<model::Point>>& source, paperbox_point_list_list& out)
{
    convertList<paperbox_point_list_list, paperbox_point_list>(
        out, source, [](const std::vector<model::Point>& value, paperbox_point_list& item) { toC(value, item); });
}

void toC(const model::Quad& value, paperbox_quad& out)
{
    toC(value.upperLeft, out.upper_left);
    toC(value.upperRight, out.upper_right);
    toC(value.lowerRight, out.lower_right);
    toC(value.lowerLeft, out.lower_left);
}

void toC(const std::vector<model::Quad>& source, paperbox_quad_list& out)
{
    convertList<paperbox_quad_list, paperbox_quad>(
        out, source, [](const model::Quad& value, paperbox_quad& item) { toC(value, item); });
}

namespace {

void convertValueObject(const model::Value::Object& source, paperbox_value_object_list& out)
{
    if (source.empty())
        return;
    out.items = allocArray<paperbox_value_object_entry>(source.size());
    out.length = source.size();
    std::size_t index = 0;
    for (const auto& [key, value] : source) {
        out.items[index].key = toCString(key);
        toC(value, out.items[index].value);
        ++index;
    }
}

} // namespace

void toC(const model::Value& value, paperbox_value& out)
{
    if (std::holds_alternative<std::monostate>(value.data)) {
        out.kind = PAPERBOX_VALUE_KIND_NULL;
    } else if (const auto* boolean = std::get_if<bool>(&value.data)) {
        out.kind = PAPERBOX_VALUE_KIND_BOOL;
        out.data.boolean = *boolean;
    } else if (const auto* integer = std::get_if<std::int64_t>(&value.data)) {
        out.kind = PAPERBOX_VALUE_KIND_INTEGER;
        out.data.integer = *integer;
    } else if (const auto* number = std::get_if<double>(&value.data)) {
        out.kind = PAPERBOX_VALUE_KIND_DOUBLE;
        out.data.number = *number;
    } else if (const auto* text = std::get_if<std::string>(&value.data)) {
        out.kind = PAPERBOX_VALUE_KIND_STRING;
        out.data.string = toCString(*text);
    } else if (const auto* bytes = std::get_if<model::Value::Bytes>(&value.data)) {
        out.kind = PAPERBOX_VALUE_KIND_BYTES;
        out.data.bytes = toCBytes(*bytes);
    } else if (const auto* array = std::get_if<model::Value::Array>(&value.data)) {
        out.kind = PAPERBOX_VALUE_KIND_ARRAY;
        convertList<paperbox_value_list, paperbox_value>(
            out.data.array, *array, [](const model::Value& item, paperbox_value& result) { toC(item, result); });
    } else if (const auto* object = std::get_if<model::Value::Object>(&value.data)) {
        out.kind = PAPERBOX_VALUE_KIND_OBJECT;
        convertValueObject(*object, out.data.object);
    }
}

model::Value fromC(const paperbox_value& value)
{
    switch (value.kind) {
    case PAPERBOX_VALUE_KIND_NULL:
        return model::Value { std::monostate { } };
    case PAPERBOX_VALUE_KIND_BOOL:
        return model::Value { value.data.boolean };
    case PAPERBOX_VALUE_KIND_INTEGER:
        return model::Value { value.data.integer };
    case PAPERBOX_VALUE_KIND_DOUBLE:
        return model::Value { value.data.number };
    case PAPERBOX_VALUE_KIND_STRING:
        return model::Value { fromCString(value.data.string) };
    case PAPERBOX_VALUE_KIND_BYTES:
        return model::Value { fromCBytes(value.data.bytes) };
    case PAPERBOX_VALUE_KIND_ARRAY:
        return model::Value { fromC(value.data.array) };
    case PAPERBOX_VALUE_KIND_OBJECT:
        return model::Value { fromC(value.data.object) };
    }
    throw InvalidInput("invalid value kind");
}

model::Value::Array fromC(const paperbox_value_list& value)
{
    return convertInputList<paperbox_value, model::Value>(
        value.items, value.length, [](const paperbox_value& item) { return fromC(item); });
}

model::Value::Object fromC(const paperbox_value_object_list& value)
{
    if (value.length != 0 && !value.items)
        throw InvalidInput("value object pointer is null");
    model::Value::Object result;
    for (std::size_t index = 0; index < value.length; ++index) {
        auto key = fromCString(value.items[index].key);
        result.insert_or_assign(std::move(key), fromC(value.items[index].value));
    }
    return result;
}

void toC(const model::AnnotationAppearance& value, paperbox_annotation_appearance& out)
{
    out.icon = toCString(value.icon);
    out.font_name = toCString(value.fontName);
    out.font_size = value.fontSize;
    out.text_color = value.textColor;
    out.border_width = value.borderWidth;
    out.alignment = value.alignment;
}

model::AnnotationAppearance fromC(const paperbox_annotation_appearance& value)
{
    return { .icon = fromCString(value.icon),
             .fontName = fromCString(value.font_name),
             .fontSize = value.font_size,
             .textColor = value.text_color,
             .borderWidth = value.border_width,
             .alignment = value.alignment };
}

void toC(const model::AnnotationStyle& value, paperbox_annotation_style& out)
{
    out.has_appearance = value.appearance.has_value();
    if (value.appearance)
        toC(*value.appearance, out.appearance);
    out.has_border_width = value.borderWidth.has_value();
    if (value.borderWidth)
        out.border_width = *value.borderWidth;
    out.has_interior_color = value.interiorColor.has_value();
    if (value.interiorColor)
        out.interior_color = *value.interiorColor;
    out.has_intent = value.intent.has_value();
    if (value.intent)
        out.intent = static_cast<paperbox_annotation_intent>(*value.intent);
    out.has_first_line_ending = value.firstLineEnding.has_value();
    if (value.firstLineEnding)
        out.first_line_ending = static_cast<paperbox_annotation_line_ending>(*value.firstLineEnding);
    out.has_last_line_ending = value.lastLineEnding.has_value();
    if (value.lastLineEnding)
        out.last_line_ending = static_cast<paperbox_annotation_line_ending>(*value.lastLineEnding);
    out.has_closed = value.closed.has_value();
    if (value.closed)
        out.closed = *value.closed;
}

model::AnnotationStyle fromC(const paperbox_annotation_style& value)
{
    model::AnnotationStyle result;
    if (value.has_appearance)
        result.appearance = fromC(value.appearance);
    if (value.has_border_width)
        result.borderWidth = value.border_width;
    if (value.has_interior_color)
        result.interiorColor = value.interior_color;
    if (value.has_intent)
        result.intent = static_cast<model::AnnotationIntent>(value.intent);
    if (value.has_first_line_ending)
        result.firstLineEnding = static_cast<model::AnnotationLineEnding>(value.first_line_ending);
    if (value.has_last_line_ending)
        result.lastLineEnding = static_cast<model::AnnotationLineEnding>(value.last_line_ending);
    if (value.has_closed)
        result.closed = value.closed;
    return result;
}

void toC(const model::AnnotationExtras& value, paperbox_annotation_extras& out)
{
    toC(value.points, out.points);
    toC(value.quads, out.quads);
    toC(value.inkPaths, out.ink_paths);
    toC(value.callout, out.callout);
    toC(value.style, out.style);
    out.caret_symbol_p = value.caretSymbolP;
    convertValueObject(value.extension, out.extension);
    out.has_stamp_image = value.stampImage.has_value();
    if (value.stampImage)
        out.stamp_image = toCBytes(*value.stampImage);
}

model::AnnotationExtras fromC(const paperbox_annotation_extras& value)
{
    model::AnnotationExtras result;
    result.points = convertInputList<paperbox_point, model::Point>(
        value.points.items, value.points.length, [](const paperbox_point& point) {
            return model::Point { point.x, point.y };
        });
    result.quads = convertInputList<paperbox_quad, model::Quad>(
        value.quads.items, value.quads.length, [](const paperbox_quad& quad) {
            return model::Quad { { quad.upper_left.x, quad.upper_left.y },
                                 { quad.upper_right.x, quad.upper_right.y },
                                 { quad.lower_right.x, quad.lower_right.y },
                                 { quad.lower_left.x, quad.lower_left.y } };
        });
    result.inkPaths = convertInputList<paperbox_point_list, std::vector<model::Point>>(
        value.ink_paths.items, value.ink_paths.length, [](const paperbox_point_list& path) {
            return convertInputList<paperbox_point, model::Point>(
                path.items, path.length, [](const paperbox_point& point) { return model::Point { point.x, point.y }; });
        });
    result.callout = convertInputList<paperbox_point, model::Point>(
        value.callout.items, value.callout.length, [](const paperbox_point& point) {
            return model::Point { point.x, point.y };
        });
    result.style = fromC(value.style);
    result.caretSymbolP = value.caret_symbol_p;
    result.extension = fromC(value.extension);
    if (value.has_stamp_image)
        result.stampImage = fromCBytes(value.stamp_image);
    return result;
}

void toC(const model::Annotation& value, paperbox_annotation& out)
{
    out.subtype = static_cast<paperbox_annotation_type>(value.subtype);
    out.uuid = toCString(value.uuid);
    out.x0 = value.x0;
    out.y0 = value.y0;
    out.x1 = value.x1;
    out.y1 = value.y1;
    out.contents = toCString(value.contents);
    out.author = toCString(value.author);
    toC(value.creationDate, out.creation_date);
    toC(value.modificationDate, out.modification_date);
    out.color = value.color;
    out.flags = value.flags;
    toC(value.extras, out.extras);
    out.native_index = value.nativeIndex;
    out.pdf_object_number = value.pdfObjectNumber;
    out.handle = toCString(value.handle);
}

void toC(const std::vector<model::Annotation>& source, paperbox_annotation_list& out)
{
    convertList<paperbox_annotation_list, paperbox_annotation>(
        out, source, [](const model::Annotation& value, paperbox_annotation& item) { toC(value, item); });
}

void toC(const model::AnnotationHandle& value, paperbox_annotation_handle& out)
{
    out.value = toCString(value.value);
}

model::Annotation fromC(const paperbox_annotation& value)
{
    model::Annotation result;
    result.subtype = static_cast<model::AnnotationType>(value.subtype);
    result.uuid = fromCString(value.uuid);
    result.x0 = value.x0;
    result.y0 = value.y0;
    result.x1 = value.x1;
    result.y1 = value.y1;
    result.contents = fromCString(value.contents);
    result.author = fromCString(value.author);
    result.creationDate = fromC(value.creation_date);
    result.modificationDate = fromC(value.modification_date);
    result.color = value.color;
    result.flags = value.flags;
    result.extras = fromC(value.extras);
    result.nativeIndex = value.native_index;
    result.pdfObjectNumber = value.pdf_object_number;
    result.handle = fromCString(value.handle);
    return result;
}

model::Timestamp fromC(const paperbox_timestamp& value)
{
    return { .valid = value.valid, .unixMilliseconds = value.unix_milliseconds };
}

void toC(const model::ResolvedLink& value, paperbox_resolved_link& out)
{
    out.external = value.external;
    out.uri = toCString(value.uri);
    out.viewport.page = value.viewport.page;
    out.viewport.normalized_x = value.viewport.normalizedX;
    out.viewport.normalized_y = value.viewport.normalizedY;
    out.viewport.coordinate_mask = value.viewport.coordinateMask;
    out.valid = value.valid;
}

void toC(const model::Link& value, paperbox_link& out)
{
    out.left = value.left;
    out.top = value.top;
    out.right = value.right;
    out.bottom = value.bottom;
    toC(value.target, out.target);
}

void toC(const std::vector<model::Link>& source, paperbox_link_list& out)
{
    convertList<paperbox_link_list, paperbox_link>(
        out, source, [](const model::Link& value, paperbox_link& item) { toC(value, item); });
}

void toC(const model::Font& value, paperbox_font& out)
{
    out.name = toCString(value.name);
    out.file = toCString(value.file);
    out.type = static_cast<paperbox_font_type>(value.type);
    out.embed_type = static_cast<paperbox_font_embed_type>(value.embedType);
}

void toC(const std::vector<model::Font>& source, paperbox_font_list& out)
{
    convertList<paperbox_font_list, paperbox_font>(
        out, source, [](const model::Font& value, paperbox_font& item) { toC(value, item); });
}

void toC(const model::EmbeddedFile& value, paperbox_embedded_file& out)
{
    out.name = toCString(value.name);
    out.description = toCString(value.description);
    out.size = value.size;
    toC(value.creationDate, out.creation_date);
    toC(value.modificationDate, out.modification_date);
    out.data = toCBytes(value.data);
    out.content_too_large = value.contentTooLarge;
}

void toC(const std::vector<model::EmbeddedFile>& source, paperbox_embedded_file_list& out)
{
    convertList<paperbox_embedded_file_list, paperbox_embedded_file>(
        out, source, [](const model::EmbeddedFile& value, paperbox_embedded_file& item) { toC(value, item); });
}

void toC(const model::PageGeometry& value, paperbox_page_geometry& out)
{
    out.width_points = value.widthPoints;
    out.height_points = value.heightPoints;
    out.duration = value.duration;
    out.label = toCString(value.label);
}

void toC(const model::TextBox& value, paperbox_text_box& out)
{
    out.text = toCString(value.text);
    out.left = value.left;
    out.top = value.top;
    out.right = value.right;
    out.bottom = value.bottom;
    out.end_of_line = value.endOfLine;
}

void toC(const std::vector<model::TextBox>& source, paperbox_text_box_list& out)
{
    convertList<paperbox_text_box_list, paperbox_text_box>(
        out, source, [](const model::TextBox& value, paperbox_text_box& item) { toC(value, item); });
}

model::TextBox fromC(const paperbox_text_box& value)
{
    model::TextBox result;
    result.text = fromCString(value.text);
    result.left = value.left;
    result.top = value.top;
    result.right = value.right;
    result.bottom = value.bottom;
    result.endOfLine = value.end_of_line;
    return result;
}

void toC(const model::OcrResult& value, paperbox_ocr_result& out)
{
    out.status = static_cast<paperbox_ocr_status>(value.status);
    toC(value.boxes, out.boxes);
}

void toC(const model::EpubLayoutSettings& value, paperbox_epub_layout_settings& out)
{
    out.font_size = value.fontSize;
    out.line_spacing = static_cast<paperbox_epub_line_spacing>(value.lineSpacing);
    out.page_size = static_cast<paperbox_epub_page_size>(value.pageSize);
    out.font_family = static_cast<paperbox_epub_font_family>(value.fontFamily);
    out.ignore_builtin_css = value.ignoreBuiltinCss;
    out.custom_css_base64 = toCString(value.customCssBase64);
}

model::EpubLayoutSettings fromC(const paperbox_epub_layout_settings& value)
{
    return { .fontSize = value.font_size,
             .lineSpacing = static_cast<model::EpubLineSpacing>(value.line_spacing),
             .pageSize = static_cast<model::EpubPageSize>(value.page_size),
             .fontFamily = static_cast<model::EpubFontFamily>(value.font_family),
             .ignoreBuiltinCss = value.ignore_builtin_css,
             .customCssBase64 = fromCString(value.custom_css_base64) };
}

void toC(const model::DocumentSettings& value, paperbox_document_settings& out)
{
    out.graphics_antialiasing = value.graphicsAntialiasing;
    out.text_antialiasing = value.textAntialiasing;
    out.image_quality = value.imageQuality;
    out.interpolate_images = value.interpolateImages;
    out.memory_cache_bytes = value.memoryCacheBytes;
    out.idle_trim_aggressiveness = value.idleTrimAggressiveness;
    out.paper_color_rgb = value.paperColorRgb;
    toC(value.epub, out.epub);
    out.form_javascript_enabled = value.formJavaScriptEnabled;
    out.overprint_simulation = value.overprintSimulation;
    out.document_theme = static_cast<paperbox_document_theme>(value.documentTheme);
}

model::DocumentSettings fromC(const paperbox_document_settings& value)
{
    model::DocumentSettings result;
    result.graphicsAntialiasing = value.graphics_antialiasing;
    result.textAntialiasing = value.text_antialiasing;
    result.imageQuality = value.image_quality;
    result.interpolateImages = value.interpolate_images;
    result.memoryCacheBytes = value.memory_cache_bytes;
    result.idleTrimAggressiveness = value.idle_trim_aggressiveness;
    result.paperColorRgb = value.paper_color_rgb;
    result.epub = fromC(value.epub);
    result.formJavaScriptEnabled = value.form_javascript_enabled;
    result.overprintSimulation = value.overprint_simulation;
    result.documentTheme = static_cast<model::DocumentTheme>(value.document_theme);
    return result;
}

void toC(const model::DocumentCapabilities& value, paperbox_document_capabilities& out)
{
    out.save_changes = value.saveChanges;
    out.edit_annotations = value.editAnnotations;
    out.sign = value.sign;
    out.layers = value.layers;
}

void toC(const model::DocumentMetadata& value, paperbox_document_metadata& out)
{
    if (!value.values.empty()) {
        out.values.items = allocArray<paperbox_metadata_entry>(value.values.size());
        out.values.length = value.values.size();
        std::size_t index = 0;
        for (const auto& [key, item] : value.values) {
            out.values.items[index].key = toCString(key);
            out.values.items[index].value = toCString(item);
            ++index;
        }
    }
    out.page_count = value.pageCount;
    out.mime_type = toCString(value.mimeType);
    toC(value.capabilities, out.capabilities);
}

void toC(const model::OutlineNode& value, paperbox_outline_node& out)
{
    out.title = toCString(value.title);
    out.open = value.open;
    toC(value.link, out.link);
    convertList<paperbox_outline_node_list, paperbox_outline_node>(
        out.children, value.children, [](const model::OutlineNode& child, paperbox_outline_node& item) {
            toC(child, item);
        });
}

void toC(const std::vector<model::OutlineNode>& source, paperbox_outline_node_list& out)
{
    convertList<paperbox_outline_node_list, paperbox_outline_node>(
        out, source, [](const model::OutlineNode& value, paperbox_outline_node& item) { toC(value, item); });
}

void toC(const model::Certificate& value, paperbox_certificate& out)
{
    out.null = value.null;
    out.version = value.version;
    out.serial_number = toCBytes(value.serialNumber);
    out.issuer_common_name = toCString(value.issuerCommonName);
    out.issuer_distinguished_name = toCString(value.issuerDistinguishedName);
    out.issuer_email = toCString(value.issuerEmail);
    out.issuer_organization = toCString(value.issuerOrganization);
    out.subject_common_name = toCString(value.subjectCommonName);
    out.subject_distinguished_name = toCString(value.subjectDistinguishedName);
    out.subject_email = toCString(value.subjectEmail);
    out.subject_organization = toCString(value.subjectOrganization);
    out.nickname = toCString(value.nickname);
    toC(value.validityStart, out.validity_start);
    toC(value.validityEnd, out.validity_end);
    out.key_usage = value.keyUsage;
    out.public_key = toCBytes(value.publicKey);
    out.public_key_type = value.publicKeyType;
    out.public_key_strength = value.publicKeyStrength;
    out.self_signed = value.selfSigned;
    out.der = toCBytes(value.der);
}

void toC(const model::SignatureField& value, paperbox_signature_field& out)
{
    out.page = value.page;
    out.object_number = value.objectNumber;
    out.partial_name = toCString(value.partialName);
    out.fully_qualified_name = toCString(value.fullyQualifiedName);
    out.read_only = value.readOnly;
    out.visible = value.visible;
    out.signer_name = toCString(value.signerName);
    out.signer_subject_dn = toCString(value.signerSubjectDn);
    out.reason = toCString(value.reason);
    out.location = toCString(value.location);
    toC(value.signingTime, out.signing_time);
    out.sub_filter = toCString(value.subFilter);
    out.left = value.left;
    out.top = value.top;
    out.right = value.right;
    out.bottom = value.bottom;
    out.signature_status = static_cast<paperbox_signature_status>(value.signatureStatus);
    out.certificate_status = static_cast<paperbox_certificate_status>(value.certificateStatus);
    out.certificate_status_at_signing_time =
        static_cast<paperbox_certificate_status>(value.certificateStatusAtSigningTime);
    out.certificate_status_current = static_cast<paperbox_certificate_status>(value.certificateStatusCurrent);
    toC(value.certificateValidationTime, out.certificate_validation_time);
    out.has_trusted_timestamp = value.hasTrustedTimestamp;
    out.hash_algorithm = static_cast<paperbox_hash_algorithm>(value.hashAlgorithm);
    toC(value.certificate, out.certificate);
    toC(value.byteRange, out.byte_range);
    out.cms_signature = toCBytes(value.cmsSignature);
    out.signs_total_document = value.signsTotalDocument;
    out.signed_field = value.signedField;
}

void toC(const model::FormField& value, paperbox_form_field& out)
{
    out.handle = toCString(value.handle);
    out.page = value.page;
    out.pdf_object_number = value.pdfObjectNumber;
    out.field_object_number = value.fieldObjectNumber;
    out.type = static_cast<paperbox_form_field_type>(value.type);
    out.partial_name = toCString(value.partialName);
    out.ui_name = toCString(value.uiName);
    out.fully_qualified_name = toCString(value.fullyQualifiedName);
    out.group_name = toCString(value.groupName);
    out.rectangle.left = value.rectangle.left;
    out.rectangle.top = value.rectangle.top;
    out.rectangle.right = value.rectangle.right;
    out.rectangle.bottom = value.rectangle.bottom;
    out.read_only = value.readOnly;
    out.visible = value.visible;
    out.printable = value.printable;
    out.text = toCString(value.text);
    out.maximum_length = value.maximumLength;
    out.multiline = value.multiline;
    out.password = value.password;
    out.format_hint = toCString(value.formatHint);
    out.checked = value.checked;
    out.on_state = toCString(value.onState);
    out.no_toggle_to_off = value.noToggleToOff;
    out.radios_in_unison = value.radiosInUnison;
    out.button_caption = toCString(value.buttonCaption);
    out.push_button_action = static_cast<paperbox_form_push_button_action>(value.pushButtonAction);
    toC(value.choices, out.choices);
    toC(value.exportValues, out.export_values);
    toC(value.currentChoices, out.current_choices);
    out.editable_combo = value.editableCombo;
    out.multi_select = value.multiSelect;
}

void toC(const model::FormValue& value, paperbox_form_value& out)
{
    if (const auto* text = std::get_if<model::FormTextValue>(&value)) {
        out.kind = PAPERBOX_FORM_VALUE_KIND_TEXT;
        out.data.text.text = toCString(text->text);
    } else if (const auto* check = std::get_if<model::FormCheckValue>(&value)) {
        out.kind = PAPERBOX_FORM_VALUE_KIND_CHECK;
        out.data.check.checked = check->checked;
    } else if (const auto* selection = std::get_if<model::FormChoiceSelection>(&value)) {
        out.kind = PAPERBOX_FORM_VALUE_KIND_CHOICE_SELECTION;
        toC(selection->selectedIndices, out.data.choice_selection.selected_indices);
    } else if (const auto* custom = std::get_if<model::FormChoiceCustomText>(&value)) {
        out.kind = PAPERBOX_FORM_VALUE_KIND_CHOICE_CUSTOM_TEXT;
        out.data.choice_custom_text.text = toCString(custom->text);
    }
}

model::FormValue fromC(const paperbox_form_value& value)
{
    switch (value.kind) {
    case PAPERBOX_FORM_VALUE_KIND_TEXT:
        return model::FormTextValue { fromCString(value.data.text.text) };
    case PAPERBOX_FORM_VALUE_KIND_CHECK:
        return model::FormCheckValue { value.data.check.checked };
    case PAPERBOX_FORM_VALUE_KIND_CHOICE_SELECTION:
        return model::FormChoiceSelection { fromCIntList(value.data.choice_selection.selected_indices) };
    case PAPERBOX_FORM_VALUE_KIND_CHOICE_CUSTOM_TEXT:
        return model::FormChoiceCustomText { fromCString(value.data.choice_custom_text.text) };
    }
    throw InvalidInput("invalid form value kind");
}

void toC(const model::FormFieldState& value, paperbox_form_field_state& out)
{
    out.handle = toCString(value.handle);
    toC(value.value, out.value);
}

void toC(const model::FormUpdateResponse& value, paperbox_form_update_response& out)
{
    convertList<paperbox_form_field_state_list, paperbox_form_field_state>(
        out.affected_fields,
        value.affectedFields,
        [](const model::FormFieldState& field, paperbox_form_field_state& item) { toC(field, item); });
    toC(value.affectedPages, out.affected_pages);
}

void toC(const model::PageInfo& value, paperbox_page_info& out)
{
    out.number = value.number;
    toC(value.geometry, out.geometry);
    toC(value.annotations, out.annotations);
    convertList<paperbox_signature_field_list, paperbox_signature_field>(
        out.signature_fields,
        value.signatureFields,
        [](const model::SignatureField& field, paperbox_signature_field& item) { toC(field, item); });
    toC(value.links, out.links);
    convertList<paperbox_form_field_list, paperbox_form_field>(
        out.form_fields, value.formFields, [](const model::FormField& field, paperbox_form_field& item) {
            toC(field, item);
        });
}

void toC(const OpenedDocument& document, paperbox_opened_document& out)
{
    convertList<paperbox_page_info_list, paperbox_page_info>(
        out.pages, document.pages, [](const model::PageInfo& page, paperbox_page_info& item) { toC(page, item); });
    out.document_epoch = document.documentEpoch;
}

void toC(const model::PageLinks& value, paperbox_page_links& out)
{
    out.page = value.page;
    toC(value.links, out.links);
}

void toC(const std::vector<model::PageLinks>& source, paperbox_page_links_list& out)
{
    convertList<paperbox_page_links_list, paperbox_page_links>(
        out, source, [](const model::PageLinks& value, paperbox_page_links& item) { toC(value, item); });
}

void toC(const model::LayerEntry& value, paperbox_layer_entry& out)
{
    out.id = value.id;
    out.depth = value.depth;
    out.name = toCString(value.name);
    out.type = static_cast<paperbox_layer_type>(value.type);
    out.selected = value.selected;
    out.locked = value.locked;
}

model::LayerEntry fromC(const paperbox_layer_entry& value)
{
    return { .id = value.id,
             .depth = value.depth,
             .name = fromCString(value.name),
             .type = static_cast<model::LayerType>(value.type),
             .selected = value.selected,
             .locked = value.locked };
}

void toC(const model::LayersResponse& value, paperbox_layers_response& out)
{
    out.generation = value.generation;
    convertList<paperbox_layer_entry_list, paperbox_layer_entry>(
        out.entries, value.entries, [](const model::LayerEntry& entry, paperbox_layer_entry& item) {
            toC(entry, item);
        });
}

model::LayersResponse fromC(const paperbox_layers_response& value)
{
    return { .generation = value.generation,
             .entries = convertInputList<paperbox_layer_entry, model::LayerEntry>(
                 value.entries.items, value.entries.length, [](const paperbox_layer_entry& entry) {
                     return fromC(entry);
                 }) };
}

void toC(const model::ExportProfile& value, paperbox_export_profile& out)
{
    out.id = static_cast<paperbox_export_profile_id>(value.id);
    out.representation = static_cast<paperbox_export_representation>(value.representation);
    out.content = static_cast<paperbox_export_content>(value.content);
    out.supported_flags = value.supportedFlags;
    out.includes_unsaved_changes = value.includesUnsavedChanges;
    out.synchronous = value.synchronous;
    out.asynchronous = value.asynchronous;
    out.cancellation = static_cast<paperbox_export_cancellation>(value.cancellation);
}

paperbox_export_profile toC(const model::ExportProfile& value)
{
    paperbox_export_profile result { };
    toC(value, result);
    return result;
}

model::ExportProfile fromC(const paperbox_export_profile& value)
{
    return { .id = static_cast<model::ExportProfileId>(value.id),
             .representation = static_cast<model::ExportRepresentation>(value.representation),
             .content = static_cast<model::ExportContent>(value.content),
             .supportedFlags = value.supported_flags,
             .includesUnsavedChanges = value.includes_unsaved_changes,
             .synchronous = value.synchronous,
             .asynchronous = value.asynchronous,
             .cancellation = static_cast<model::ExportCancellation>(value.cancellation) };
}

void toC(const model::OutputFormatInfo& value, paperbox_output_format_info& out)
{
    out.id = toCString(value.id);
    out.mime_type = toCString(value.mimeType);
    toC(value.extensions, out.extensions);
    convertList<paperbox_export_profile_list, paperbox_export_profile>(
        out.profiles, value.profiles, [](const model::ExportProfile& profile, paperbox_export_profile& item) {
            toC(profile, item);
        });
}

model::OutputFormatInfo fromC(const paperbox_output_format_info& value)
{
    model::OutputFormatInfo result;
    result.id = fromCString(value.id);
    result.mimeType = fromCString(value.mime_type);
    if (value.extensions.length != 0 && !value.extensions.items)
        throw InvalidInput("extension list pointer is null");
    result.extensions.reserve(value.extensions.length);
    for (std::size_t index = 0; index < value.extensions.length; ++index)
        result.extensions.push_back(fromCString(value.extensions.items[index]));
    result.profiles = convertInputList<paperbox_export_profile, model::ExportProfile>(
        value.profiles.items, value.profiles.length, [](const paperbox_export_profile& profile) {
            return fromC(profile);
        });
    return result;
}

void toC(const std::vector<model::OutputFormatInfo>& source, paperbox_output_format_list& out)
{
    convertList<paperbox_output_format_list, paperbox_output_format_info>(
        out, source, [](const model::OutputFormatInfo& value, paperbox_output_format_info& item) { toC(value, item); });
}

std::vector<model::OutputFormatInfo> fromC(const paperbox_output_format_list& value)
{
    return convertInputList<paperbox_output_format_info, model::OutputFormatInfo>(
        value.items, value.length, [](const paperbox_output_format_info& item) { return fromC(item); });
}

void toC(const model::ExportOptions& value, paperbox_export_options& out)
{
    out.format_id = toCString(value.formatId);
    out.profile_id = static_cast<paperbox_export_profile_id>(value.profileId);
    toC(value.pages, out.pages);
    out.flags = value.flags;
}

model::ExportOptions fromC(const paperbox_export_options& value)
{
    return { .formatId = fromCString(value.format_id),
             .profileId = static_cast<model::ExportProfileId>(value.profile_id),
             .pages = fromCI32Values(value.pages),
             .flags = value.flags };
}

void toC(const model::SignatureAppearance& value, paperbox_signature_appearance& out)
{
    out.elements = value.elements;
    out.reason = toCString(value.reason);
    out.location = toCString(value.location);
    out.signing_epoch_seconds = value.signingEpochSeconds;
    out.signing_display_date = toCString(value.signingDisplayDate);
    out.background_image = toCBytes(value.backgroundImage);
    out.draw_border = value.drawBorder;
    out.emblem_image = toCBytes(value.emblemImage);
}

model::SignatureAppearance fromC(const paperbox_signature_appearance& value)
{
    return { .elements = value.elements,
             .reason = fromCString(value.reason),
             .location = fromCString(value.location),
             .signingEpochSeconds = value.signing_epoch_seconds,
             .signingDisplayDate = fromCString(value.signing_display_date),
             .backgroundImage = fromCBytes(value.background_image),
             .drawBorder = value.draw_border,
             .emblemImage = fromCBytes(value.emblem_image) };
}

void toC(const model::SignResponse& value, paperbox_sign_response& out)
{
    out.result = static_cast<paperbox_signing_result>(value.result);
    out.details = toCString(value.details);
}

void toC(const model::ProtectionStatus& value, paperbox_protection_status& out)
{
    out.id = toCString(value.id);
    out.category = static_cast<paperbox_protection_category>(value.category);
    out.state = static_cast<paperbox_protection_state>(value.state);
    out.required = value.required;
    out.version = toCString(value.version);
    out.diagnostic = toCString(value.diagnostic);
}

void toC(const model::SandboxStatus& value, paperbox_sandbox_status& out)
{
    out.platform = toCString(value.platform);
    out.profile = toCString(value.profile);
    convertList<paperbox_protection_status_list, paperbox_protection_status>(
        out.protections,
        value.protections,
        [](const model::ProtectionStatus& protection, paperbox_protection_status& item) { toC(protection, item); });
    toC(value.diagnostics, out.diagnostics);
}

model::SandboxStatus fromC(const paperbox_sandbox_status& value)
{
    model::SandboxStatus result;
    result.platform = fromCString(value.platform);
    result.profile = fromCString(value.profile);
    result.protections = convertInputList<paperbox_protection_status, model::ProtectionStatus>(
        value.protections.items, value.protections.length, [](const paperbox_protection_status& protection) {
            return model::ProtectionStatus { .id = fromCString(protection.id),
                                             .category = static_cast<model::ProtectionCategory>(protection.category),
                                             .state = static_cast<model::ProtectionState>(protection.state),
                                             .required = protection.required,
                                             .version = fromCString(protection.version),
                                             .diagnostic = fromCString(protection.diagnostic) };
        });
    result.diagnostics = convertInputList<paperbox_string, std::string>(
        value.diagnostics.items, value.diagnostics.length, [](const paperbox_string& diagnostic) {
            return fromCString(diagnostic);
        });
    return result;
}

void toC(RenderedPage&& page, paperbox_rendered_page& out)
{
    auto* frame = new paperbox_frame { std::move(page.frame) };
    out.frame = frame;
    out.links.generation = page.links.generation;
    toC(page.links.links, out.links.links);
    out.links.error = toCString(page.links.error);
    out.document_epoch = page.documentEpoch;
}

void toC(const std::deque<Event>& events, paperbox_event_list& out)
{
    if (events.empty())
        return;
    out.items = allocArray<paperbox_event>(events.size());
    out.length = events.size();
    for (std::size_t index = 0; index < events.size(); ++index) {
        auto& target = out.items[index];
        std::visit(
            [&target](const auto& event) {
                using EventType = std::decay_t<decltype(event)>;
                if constexpr (std::is_same_v<EventType, signal::OperationFailedEvent>) {
                    target.kind = PAPERBOX_EVENT_KIND_OPERATION_FAILED;
                    target.data.operation_failed.message = toCString(event.message);
                    target.data.operation_failed.code = toStatus(event.code);
                } else if constexpr (std::is_same_v<EventType, signal::WorkerDiedEvent>) {
                    target.kind = PAPERBOX_EVENT_KIND_WORKER_DIED;
                    target.data.worker_died.exit_code = event.exitCode;
                } else if constexpr (std::is_same_v<EventType, signal::WorkerRestartedEvent>) {
                    target.kind = PAPERBOX_EVENT_KIND_WORKER_RESTARTED;
                } else if constexpr (std::is_same_v<EventType, signal::WorkerUnavailableEvent>) {
                    target.kind = PAPERBOX_EVENT_KIND_WORKER_UNAVAILABLE;
                } else if constexpr (std::is_same_v<EventType, signal::OcrDoneEvent>) {
                    target.kind = PAPERBOX_EVENT_KIND_OCR_DONE;
                    target.data.ocr_done.job_id = event.jobId;
                    target.data.ocr_done.page = event.page;
                } else if constexpr (std::is_same_v<EventType, signal::PageLinksReadyEvent>) {
                    target.kind = PAPERBOX_EVENT_KIND_PAGE_LINKS_READY;
                    target.data.page_links_ready.epoch = event.epoch;
                    toC(event.pages, target.data.page_links_ready.pages);
                    target.data.page_links_ready.resource_limited = event.resourceLimited;
                    target.data.page_links_ready.error = toCString(event.error);
                } else if constexpr (std::is_same_v<EventType, signal::ExportProgressEvent>) {
                    target.kind = PAPERBOX_EVENT_KIND_EXPORT_PROGRESS;
                    target.data.export_progress.job_id = event.jobId;
                    target.data.export_progress.completed = event.completed;
                    target.data.export_progress.total = event.total;
                    target.data.export_progress.phase = static_cast<paperbox_export_phase>(event.phase);
                    target.data.export_progress.error = toCString(event.error);
                }
            },
            events[index]);
    }
}

LaunchOptions fromC(const paperbox_launch_options& value)
{
    LaunchOptions result;
    result.binary = pathFromC(value.binary);
    if (value.tess_data_directories.length != 0 && !value.tess_data_directories.items)
        throw InvalidInput("tessdata directory list pointer is null");
    result.tessDataDirectories.reserve(value.tess_data_directories.length);
    for (std::size_t index = 0; index < value.tess_data_directories.length; ++index)
        result.tessDataDirectories.push_back(pathFromC(value.tess_data_directories.items[index]));
    result.cacheRoot = pathFromC(value.cache_root);
    result.bubblewrap = pathFromC(value.bubblewrap);
    return result;
}

OpenOptions fromC(const paperbox_open_options& value)
{
    return { .type = static_cast<model::DocumentType>(value.type), .password = fromCString(value.password) };
}

PageRenderRequest fromC(const paperbox_page_render_request& value)
{
    PageRenderRequest result;
    result.page = value.page;
    result.width = value.width;
    result.height = value.height;
    if (value.has_tile)
        result.tile = model::RenderTile { value.tile.x, value.tile.y, value.tile.width, value.tile.height };
    result.includeLinks = value.include_links;
    if (value.has_document_epoch)
        result.documentEpoch = value.document_epoch;
    return result;
}

model::SetLayerRequest fromC(const paperbox_set_layer_request& value)
{
    return { .generation = value.generation, .id = value.id, .selected = value.selected };
}

model::SignOptions fromC(const paperbox_sign_options& value)
{
    model::SignOptions result;
    result.page = value.page;
    result.rectangle.left = value.rectangle.left;
    result.rectangle.top = value.rectangle.top;
    result.rectangle.right = value.rectangle.right;
    result.rectangle.bottom = value.rectangle.bottom;
    result.certificateNickname = fromCString(value.certificate_nickname);
    result.certificateSubjectCommonName = fromCString(value.certificate_subject_common_name);
    result.existingFieldObjectNumber = value.existing_field_object_number;
    result.appearance = fromC(value.appearance);
    return result;
}

model::FormUpdateRequest fromC(const paperbox_form_update_request& value)
{
    return { .handle = fromCString(value.handle), .value = fromC(value.value) };
}

model::FormResetRequest fromC(const paperbox_form_reset_request& value)
{
    return { .handle = fromCString(value.handle) };
}

model::FormButtonClickRequest fromC(const paperbox_form_button_click_request& value)
{
    return { .handle = fromCString(value.handle) };
}

std::vector<model::TextBox> fromCTextBoxes(const paperbox_text_box* boxes, std::size_t count)
{
    return convertInputList<paperbox_text_box, model::TextBox>(
        boxes, count, [](const paperbox_text_box& box) { return fromC(box); });
}

std::vector<std::string> fromCStrings(const paperbox_string* values, std::size_t count)
{
    return convertInputList<paperbox_string, std::string>(
        values, count, [](const paperbox_string& value) { return fromCString(value); });
}

} // namespace paperbox::capi
