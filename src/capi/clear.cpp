// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "internal.hpp"

#include <cstdlib>
#include <utility>

namespace paperbox::capi {
namespace {

template <class List> void clearPlainList(List* value)
{
    if (!value)
        return;
    std::free(value->items);
    *value = { };
}

template <class List> void clearList(List* value)
{
    if (!value)
        return;
    if (value->items) {
        for (std::size_t index = 0; index < value->length; ++index)
            clear(&value->items[index]);
        std::free(value->items);
    }
    *value = { };
}

} // namespace

paperbox_status toStatus(model::ErrorCode code) noexcept
{
    switch (code) {
    case model::ErrorCode::InvalidRequest:
        return PAPERBOX_STATUS_INVALID_REQUEST;
    case model::ErrorCode::NotOpen:
        return PAPERBOX_STATUS_NOT_OPEN;
    case model::ErrorCode::PermissionDenied:
        return PAPERBOX_STATUS_PERMISSION_DENIED;
    case model::ErrorCode::NotFound:
        return PAPERBOX_STATUS_NOT_FOUND;
    case model::ErrorCode::ResourceLimit:
        return PAPERBOX_STATUS_RESOURCE_LIMIT;
    case model::ErrorCode::Cancelled:
        return PAPERBOX_STATUS_CANCELLED;
    case model::ErrorCode::Unavailable:
        return PAPERBOX_STATUS_UNAVAILABLE;
    case model::ErrorCode::Internal:
        return PAPERBOX_STATUS_INTERNAL;
    case model::ErrorCode::PasswordRequired:
        return PAPERBOX_STATUS_PASSWORD_REQUIRED;
    case model::ErrorCode::Io:
        return PAPERBOX_STATUS_IO;
    case model::ErrorCode::StaleDocument:
        return PAPERBOX_STATUS_STALE_DOCUMENT;
    }
    return PAPERBOX_STATUS_INTERNAL;
}

void setError(paperbox_error* error, paperbox_status status, std::string_view message) noexcept
{
    if (!error)
        return;
    clear(error);
    error->code = status;
    try {
        error->message = toCString(message);
    } catch (...) {
        error->message = { nullptr, 0 };
    }
}

void clear(paperbox_string* value)
{
    if (!value)
        return;
    if (value->data)
        std::free(const_cast<char*>(value->data));
    *value = { };
}

void clear(paperbox_bytes* value)
{
    if (!value)
        return;
    if (value->data)
        std::free(const_cast<std::uint8_t*>(value->data));
    *value = { };
}

void clear(paperbox_string_list* value)
{
    clearList(value);
}

void clear(paperbox_i32_list* value)
{
    clearPlainList(value);
}

void clear(paperbox_i64_list* value)
{
    clearPlainList(value);
}

void clear(paperbox_error* value)
{
    if (!value)
        return;
    clear(&value->message);
    *value = { };
}

void clear(paperbox_text_box* value)
{
    if (!value)
        return;
    clear(&value->text);
    *value = { };
}

void clear(paperbox_text_box_list* value)
{
    clearList(value);
}

void clear(paperbox_ocr_result* value)
{
    if (!value)
        return;
    clear(&value->boxes);
    *value = { };
}

void clear(paperbox_point_list* value)
{
    clearPlainList(value);
}

void clear(paperbox_point_list_list* value)
{
    clearList(value);
}

void clear(paperbox_quad_list* value)
{
    clearPlainList(value);
}

void clear(paperbox_resolved_link* value)
{
    if (!value)
        return;
    clear(&value->uri);
    *value = { };
}

void clear(paperbox_link* value)
{
    if (!value)
        return;
    clear(&value->target);
    *value = { };
}

void clear(paperbox_link_list* value)
{
    clearList(value);
}

void clear(paperbox_render_links* value)
{
    if (!value)
        return;
    clear(&value->links);
    clear(&value->error);
    *value = { };
}

void clear(paperbox_rendered_page* value)
{
    if (!value)
        return;
    if (value->frame)
        paperbox_frame_destroy(value->frame);
    clear(&value->links);
    *value = { };
}

void clear(paperbox_font* value)
{
    if (!value)
        return;
    clear(&value->name);
    clear(&value->file);
    *value = { };
}

void clear(paperbox_font_list* value)
{
    clearList(value);
}

void clear(paperbox_embedded_file* value)
{
    if (!value)
        return;
    clear(&value->name);
    clear(&value->description);
    clear(&value->data);
    *value = { };
}

void clear(paperbox_embedded_file_list* value)
{
    clearList(value);
}

void clear(paperbox_page_geometry* value)
{
    if (!value)
        return;
    clear(&value->label);
    *value = { };
}

void clear(paperbox_page_info* value)
{
    if (!value)
        return;
    clear(&value->geometry);
    clear(&value->annotations);
    clear(&value->signature_fields);
    clear(&value->links);
    clear(&value->form_fields);
    *value = { };
}

void clear(paperbox_page_info_list* value)
{
    clearList(value);
}

void clear(paperbox_page_links* value)
{
    if (!value)
        return;
    clear(&value->links);
    *value = { };
}

void clear(paperbox_page_links_list* value)
{
    clearList(value);
}

void clear(paperbox_epub_layout_settings* value)
{
    if (!value)
        return;
    clear(&value->custom_css_base64);
    *value = { };
}

void clear(paperbox_document_settings* value)
{
    if (!value)
        return;
    clear(&value->epub);
    *value = { };
}

void clear(paperbox_metadata_entry* value)
{
    if (!value)
        return;
    clear(&value->key);
    clear(&value->value);
    *value = { };
}

void clear(paperbox_metadata_entry_list* value)
{
    clearList(value);
}

void clear(paperbox_document_metadata* value)
{
    if (!value)
        return;
    clear(&value->values);
    clear(&value->mime_type);
    *value = { };
}

void clear(paperbox_outline_node* value)
{
    if (!value)
        return;
    clear(&value->title);
    clear(&value->link);
    clear(&value->children);
    *value = { };
}

void clear(paperbox_outline_node_list* value)
{
    clearList(value);
}

void clear(paperbox_certificate* value)
{
    if (!value)
        return;
    clear(&value->serial_number);
    clear(&value->issuer_common_name);
    clear(&value->issuer_distinguished_name);
    clear(&value->issuer_email);
    clear(&value->issuer_organization);
    clear(&value->subject_common_name);
    clear(&value->subject_distinguished_name);
    clear(&value->subject_email);
    clear(&value->subject_organization);
    clear(&value->nickname);
    clear(&value->public_key);
    clear(&value->der);
    *value = { };
}

void clear(paperbox_signature_field* value)
{
    if (!value)
        return;
    clear(&value->partial_name);
    clear(&value->fully_qualified_name);
    clear(&value->signer_name);
    clear(&value->signer_subject_dn);
    clear(&value->reason);
    clear(&value->location);
    clear(&value->sub_filter);
    clear(&value->certificate);
    clear(&value->byte_range);
    clear(&value->cms_signature);
    *value = { };
}

void clear(paperbox_signature_field_list* value)
{
    clearList(value);
}

void clear(paperbox_form_field* value)
{
    if (!value)
        return;
    clear(&value->handle);
    clear(&value->partial_name);
    clear(&value->ui_name);
    clear(&value->fully_qualified_name);
    clear(&value->group_name);
    clear(&value->text);
    clear(&value->format_hint);
    clear(&value->on_state);
    clear(&value->button_caption);
    clear(&value->choices);
    clear(&value->export_values);
    clear(&value->current_choices);
    *value = { };
}

void clear(paperbox_form_field_list* value)
{
    clearList(value);
}

void clear(paperbox_form_text_value* value)
{
    if (!value)
        return;
    clear(&value->text);
    *value = { };
}

void clear(paperbox_form_choice_selection* value)
{
    if (!value)
        return;
    clear(&value->selected_indices);
    *value = { };
}

void clear(paperbox_form_choice_custom_text* value)
{
    if (!value)
        return;
    clear(&value->text);
    *value = { };
}

void clear(paperbox_form_value* value)
{
    if (!value)
        return;
    switch (value->kind) {
    case PAPERBOX_FORM_VALUE_KIND_TEXT:
        clear(&value->data.text);
        break;
    case PAPERBOX_FORM_VALUE_KIND_CHECK:
        break;
    case PAPERBOX_FORM_VALUE_KIND_CHOICE_SELECTION:
        clear(&value->data.choice_selection);
        break;
    case PAPERBOX_FORM_VALUE_KIND_CHOICE_CUSTOM_TEXT:
        clear(&value->data.choice_custom_text);
        break;
    }
    *value = { };
}

void clear(paperbox_form_update_request* value)
{
    if (!value)
        return;
    clear(&value->handle);
    clear(&value->value);
    *value = { };
}

void clear(paperbox_form_reset_request* value)
{
    if (!value)
        return;
    clear(&value->handle);
    *value = { };
}

void clear(paperbox_form_button_click_request* value)
{
    if (!value)
        return;
    clear(&value->handle);
    *value = { };
}

void clear(paperbox_form_field_state* value)
{
    if (!value)
        return;
    clear(&value->handle);
    clear(&value->value);
    *value = { };
}

void clear(paperbox_form_field_state_list* value)
{
    clearList(value);
}

void clear(paperbox_form_update_response* value)
{
    if (!value)
        return;
    clear(&value->affected_fields);
    clear(&value->affected_pages);
    *value = { };
}

void clear(paperbox_value* value)
{
    if (!value)
        return;
    switch (value->kind) {
    case PAPERBOX_VALUE_KIND_STRING:
        clear(&value->data.string);
        break;
    case PAPERBOX_VALUE_KIND_BYTES:
        clear(&value->data.bytes);
        break;
    case PAPERBOX_VALUE_KIND_ARRAY:
        clear(&value->data.array);
        break;
    case PAPERBOX_VALUE_KIND_OBJECT:
        clear(&value->data.object);
        break;
    case PAPERBOX_VALUE_KIND_NULL:
    case PAPERBOX_VALUE_KIND_BOOL:
    case PAPERBOX_VALUE_KIND_INTEGER:
    case PAPERBOX_VALUE_KIND_DOUBLE:
        break;
    }
    *value = { };
}

void clear(paperbox_value_list* value)
{
    clearList(value);
}

void clear(paperbox_value_object_entry* value)
{
    if (!value)
        return;
    clear(&value->key);
    clear(&value->value);
    *value = { };
}

void clear(paperbox_value_object_list* value)
{
    clearList(value);
}

void clear(paperbox_annotation_appearance* value)
{
    if (!value)
        return;
    clear(&value->icon);
    clear(&value->font_name);
    *value = { };
}

void clear(paperbox_annotation_style* value)
{
    if (!value)
        return;
    clear(&value->appearance);
    *value = { };
}

void clear(paperbox_annotation_extras* value)
{
    if (!value)
        return;
    clear(&value->points);
    clear(&value->quads);
    clear(&value->ink_paths);
    clear(&value->callout);
    clear(&value->style);
    clear(&value->extension);
    clear(&value->stamp_image);
    *value = { };
}

void clear(paperbox_annotation* value)
{
    if (!value)
        return;
    clear(&value->uuid);
    clear(&value->contents);
    clear(&value->author);
    clear(&value->extras);
    clear(&value->handle);
    *value = { };
}

void clear(paperbox_annotation_list* value)
{
    clearList(value);
}

void clear(paperbox_annotation_handle* value)
{
    if (!value)
        return;
    clear(&value->value);
    *value = { };
}

void clear(paperbox_layer_entry* value)
{
    if (!value)
        return;
    clear(&value->name);
    *value = { };
}

void clear(paperbox_layer_entry_list* value)
{
    clearList(value);
}

void clear(paperbox_layers_response* value)
{
    if (!value)
        return;
    clear(&value->entries);
    *value = { };
}

void clear(paperbox_export_profile_list* value)
{
    clearPlainList(value);
}

void clear(paperbox_output_format_info* value)
{
    if (!value)
        return;
    clear(&value->id);
    clear(&value->mime_type);
    clear(&value->extensions);
    clear(&value->profiles);
    *value = { };
}

void clear(paperbox_output_format_list* value)
{
    clearList(value);
}

void clear(paperbox_export_options* value)
{
    if (!value)
        return;
    clear(&value->format_id);
    clear(&value->pages);
    *value = { };
}

void clear(paperbox_signature_appearance* value)
{
    if (!value)
        return;
    clear(&value->reason);
    clear(&value->location);
    clear(&value->signing_display_date);
    clear(&value->background_image);
    clear(&value->emblem_image);
    *value = { };
}

void clear(paperbox_sign_options* value)
{
    if (!value)
        return;
    clear(&value->certificate_nickname);
    clear(&value->certificate_subject_common_name);
    clear(&value->appearance);
    *value = { };
}

void clear(paperbox_sign_response* value)
{
    if (!value)
        return;
    clear(&value->details);
    *value = { };
}

void clear(paperbox_protection_status* value)
{
    if (!value)
        return;
    clear(&value->id);
    clear(&value->version);
    clear(&value->diagnostic);
    *value = { };
}

void clear(paperbox_protection_status_list* value)
{
    clearList(value);
}

void clear(paperbox_sandbox_status* value)
{
    if (!value)
        return;
    clear(&value->platform);
    clear(&value->profile);
    clear(&value->protections);
    clear(&value->diagnostics);
    *value = { };
}

void clear(paperbox_launch_options* value)
{
    if (!value)
        return;
    clear(&value->binary);
    clear(&value->tess_data_directories);
    clear(&value->cache_root);
    clear(&value->bubblewrap);
    *value = { };
}

void clear(paperbox_open_options* value)
{
    if (!value)
        return;
    clear(&value->password);
    *value = { };
}

void clear(paperbox_opened_document* value)
{
    if (!value)
        return;
    clear(&value->pages);
    *value = { };
}

void clear(paperbox_event* value)
{
    if (!value)
        return;
    switch (value->kind) {
    case PAPERBOX_EVENT_KIND_OPERATION_FAILED:
        clear(&value->data.operation_failed.message);
        break;
    case PAPERBOX_EVENT_KIND_WORKER_DIED:
    case PAPERBOX_EVENT_KIND_WORKER_RESTARTED:
    case PAPERBOX_EVENT_KIND_WORKER_UNAVAILABLE:
    case PAPERBOX_EVENT_KIND_OCR_DONE:
        break;
    case PAPERBOX_EVENT_KIND_PAGE_LINKS_READY:
        clear(&value->data.page_links_ready.pages);
        clear(&value->data.page_links_ready.error);
        break;
    case PAPERBOX_EVENT_KIND_EXPORT_PROGRESS:
        clear(&value->data.export_progress.error);
        break;
    }
    *value = { };
}

void clear(paperbox_event_list* value)
{
    clearList(value);
}

} // namespace paperbox::capi

extern "C" {

void paperbox_string_clear(paperbox_string* value)
{
    paperbox::capi::clear(value);
}

void paperbox_bytes_clear(paperbox_bytes* value)
{
    paperbox::capi::clear(value);
}

void paperbox_error_clear(paperbox_error* error)
{
    paperbox::capi::clear(error);
}

void paperbox_event_list_clear(paperbox_event_list* events)
{
    paperbox::capi::clear(events);
}

void paperbox_opened_document_clear(paperbox_opened_document* document)
{
    paperbox::capi::clear(document);
}

void paperbox_resolved_link_clear(paperbox_resolved_link* link)
{
    paperbox::capi::clear(link);
}

void paperbox_text_box_list_clear(paperbox_text_box_list* boxes)
{
    paperbox::capi::clear(boxes);
}

void paperbox_ocr_result_clear(paperbox_ocr_result* result)
{
    paperbox::capi::clear(result);
}

void paperbox_font_list_clear(paperbox_font_list* fonts)
{
    paperbox::capi::clear(fonts);
}

void paperbox_embedded_file_list_clear(paperbox_embedded_file_list* files)
{
    paperbox::capi::clear(files);
}

void paperbox_outline_node_list_clear(paperbox_outline_node_list* nodes)
{
    paperbox::capi::clear(nodes);
}

void paperbox_layers_response_clear(paperbox_layers_response* response)
{
    paperbox::capi::clear(response);
}

void paperbox_sandbox_status_clear(paperbox_sandbox_status* status)
{
    paperbox::capi::clear(status);
}

void paperbox_document_metadata_clear(paperbox_document_metadata* metadata)
{
    paperbox::capi::clear(metadata);
}

void paperbox_annotation_handle_clear(paperbox_annotation_handle* handle)
{
    paperbox::capi::clear(handle);
}

void paperbox_output_format_list_clear(paperbox_output_format_list* formats)
{
    paperbox::capi::clear(formats);
}

void paperbox_sign_response_clear(paperbox_sign_response* response)
{
    paperbox::capi::clear(response);
}

void paperbox_form_update_response_clear(paperbox_form_update_response* response)
{
    paperbox::capi::clear(response);
}

void paperbox_rendered_page_clear(paperbox_rendered_page* page)
{
    paperbox::capi::clear(page);
}

} // extern "C"
