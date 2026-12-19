// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef PAPERBOX_CAPI_INTERNAL_HPP
#define PAPERBOX_CAPI_INTERNAL_HPP

#include <paperbox/cache.hpp>
#include <paperbox/client.hpp>
#include <paperbox/logging.hpp>
#include <paperbox/paperbox.h>
#include <paperbox/render_job.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct paperbox_client {
    paperbox::WorkerClient value;
};

struct paperbox_render_job {
    std::optional<paperbox::RenderJob> value;
};

struct paperbox_frame {
    paperbox::RenderedFrame value;
};

namespace paperbox::capi {

class InvalidInput final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

class CppOperationError final : public std::exception {
public:
    CppOperationError(model::ErrorCode code, std::string message)
        : m_code(code)
        , m_message(std::move(message))
    {
    }

    [[nodiscard]] model::ErrorCode code() const noexcept { return m_code; }

    [[nodiscard]] const char* what() const noexcept override { return m_message.c_str(); }

private:
    model::ErrorCode m_code;
    std::string m_message;
};

template <class T> T unwrap(Result<T> result)
{
    if (!result)
        throw CppOperationError(result.error().code, result.error().message);
    return std::move(*result);
}

inline void unwrap(Result<void> result)
{
    if (!result)
        throw CppOperationError(result.error().code, result.error().message);
}

template <class T> T* allocArray(std::size_t count)
{
    if (count == 0)
        return nullptr;
    if (count > static_cast<std::size_t>(-1) / sizeof(T))
        throw std::bad_alloc();
    auto* memory = static_cast<T*>(std::calloc(count, sizeof(T)));
    if (!memory)
        throw std::bad_alloc();
    return memory;
}

inline paperbox_string toCString(std::string_view value)
{
    if (value.empty())
        return { nullptr, 0 };
    if (value.size() == static_cast<std::size_t>(-1))
        throw std::bad_alloc();
    auto* data = static_cast<char*>(std::malloc(value.size() + 1));
    if (!data)
        throw std::bad_alloc();
    std::memcpy(data, value.data(), value.size());
    data[value.size()] = '\0';
    return { data, value.size() };
}

inline paperbox_bytes toCBytes(std::span<const std::uint8_t> value)
{
    if (value.empty())
        return { nullptr, 0 };
    auto* data = static_cast<std::uint8_t*>(std::malloc(value.size()));
    if (!data)
        throw std::bad_alloc();
    std::memcpy(data, value.data(), value.size());
    return { data, value.size() };
}

inline std::string fromCString(paperbox_string value)
{
    if (value.length != 0 && !value.data)
        throw InvalidInput("string data is null");
    return value.length == 0 ? std::string { } : std::string(value.data, value.length);
}

inline std::vector<std::uint8_t> fromCBytes(paperbox_bytes value)
{
    if (value.length != 0 && !value.data)
        throw InvalidInput("byte buffer data is null");
    return value.length == 0 ? std::vector<std::uint8_t> { }
                             : std::vector<std::uint8_t>(value.data, value.data + value.length);
}

inline const char* requireCString(const char* value, const char* name)
{
    if (!value)
        throw InvalidInput(std::string(name) + " is null");
    return value;
}

paperbox_status toStatus(model::ErrorCode code) noexcept;
void setError(paperbox_error* error, paperbox_status status, std::string_view message) noexcept;

// Clears any owned storage and resets the object to an empty state.
void clear(paperbox_string* value);
void clear(paperbox_bytes* value);
void clear(paperbox_string_list* value);
void clear(paperbox_i32_list* value);
void clear(paperbox_i64_list* value);
void clear(paperbox_error* value);
void clear(paperbox_text_box* value);
void clear(paperbox_text_box_list* value);
void clear(paperbox_ocr_result* value);
void clear(paperbox_point_list* value);
void clear(paperbox_point_list_list* value);
void clear(paperbox_quad_list* value);
void clear(paperbox_resolved_link* value);
void clear(paperbox_link* value);
void clear(paperbox_link_list* value);
void clear(paperbox_render_links* value);
void clear(paperbox_rendered_page* value);
void clear(paperbox_font* value);
void clear(paperbox_font_list* value);
void clear(paperbox_embedded_file* value);
void clear(paperbox_embedded_file_list* value);
void clear(paperbox_page_geometry* value);
void clear(paperbox_page_info* value);
void clear(paperbox_page_info_list* value);
void clear(paperbox_page_links* value);
void clear(paperbox_page_links_list* value);
void clear(paperbox_epub_layout_settings* value);
void clear(paperbox_document_settings* value);
void clear(paperbox_metadata_entry* value);
void clear(paperbox_metadata_entry_list* value);
void clear(paperbox_document_metadata* value);
void clear(paperbox_outline_node* value);
void clear(paperbox_outline_node_list* value);
void clear(paperbox_certificate* value);
void clear(paperbox_signature_field* value);
void clear(paperbox_signature_field_list* value);
void clear(paperbox_form_field* value);
void clear(paperbox_form_field_list* value);
void clear(paperbox_form_text_value* value);
void clear(paperbox_form_choice_selection* value);
void clear(paperbox_form_choice_custom_text* value);
void clear(paperbox_form_value* value);
void clear(paperbox_form_update_request* value);
void clear(paperbox_form_reset_request* value);
void clear(paperbox_form_button_click_request* value);
void clear(paperbox_form_field_state* value);
void clear(paperbox_form_field_state_list* value);
void clear(paperbox_form_update_response* value);
void clear(paperbox_value* value);
void clear(paperbox_value_list* value);
void clear(paperbox_value_object_entry* value);
void clear(paperbox_value_object_list* value);
void clear(paperbox_annotation_appearance* value);
void clear(paperbox_annotation_style* value);
void clear(paperbox_annotation_extras* value);
void clear(paperbox_annotation* value);
void clear(paperbox_annotation_list* value);
void clear(paperbox_annotation_handle* value);
void clear(paperbox_layer_entry* value);
void clear(paperbox_layer_entry_list* value);
void clear(paperbox_layers_response* value);
void clear(paperbox_export_profile_list* value);
void clear(paperbox_output_format_info* value);
void clear(paperbox_output_format_list* value);
void clear(paperbox_export_options* value);
void clear(paperbox_signature_appearance* value);
void clear(paperbox_sign_options* value);
void clear(paperbox_sign_response* value);
void clear(paperbox_protection_status* value);
void clear(paperbox_protection_status_list* value);
void clear(paperbox_sandbox_status* value);
void clear(paperbox_launch_options* value);
void clear(paperbox_open_options* value);
void clear(paperbox_opened_document* value);
void clear(paperbox_event* value);
void clear(paperbox_event_list* value);

template <class Cleanup, class Fn>
paperbox_status runCatching(paperbox_error* error, Cleanup&& cleanup, Fn&& fn) noexcept
{
    try {
        fn();
        return PAPERBOX_STATUS_OK;
    } catch (const CppOperationError& failure) {
        cleanup();
        const auto status = toStatus(failure.code());
        setError(error, status, failure.what());
        return status;
    } catch (const InvalidInput& failure) {
        cleanup();
        setError(error, PAPERBOX_STATUS_INVALID_REQUEST, failure.what());
        return PAPERBOX_STATUS_INVALID_REQUEST;
    } catch (const std::exception& failure) {
        cleanup();
        setError(error, PAPERBOX_STATUS_INTERNAL, failure.what());
        return PAPERBOX_STATUS_INTERNAL;
    } catch (...) {
        cleanup();
        setError(error, PAPERBOX_STATUS_INTERNAL, "unknown native exception");
        return PAPERBOX_STATUS_INTERNAL;
    }
}

template <class T, class Fn> paperbox_status callWithOut(paperbox_error* error, T* out, Fn&& fn) noexcept
{
    if (error)
        clear(error);
    if (!out) {
        setError(error, PAPERBOX_STATUS_INVALID_REQUEST, "output pointer is null");
        return PAPERBOX_STATUS_INVALID_REQUEST;
    }
    *out = T { };
    return runCatching(error, [&] { clear(out); }, [&] { fn(*out); });
}

template <class Fn> paperbox_status callStatus(paperbox_error* error, Fn&& fn) noexcept
{
    if (error)
        clear(error);
    return runCatching(error, [] { }, [&] { fn(); });
}

template <class T, class Fn>
paperbox_status callWithOptionalOut(paperbox_error* error, bool* out_present, T* out, Fn&& fn) noexcept
{
    if (error)
        clear(error);
    if (!out_present || !out) {
        setError(error, PAPERBOX_STATUS_INVALID_REQUEST, "optional output pointer is null");
        return PAPERBOX_STATUS_INVALID_REQUEST;
    }
    *out_present = false;
    *out = T { };
    return runCatching(error, [&] { clear(out); }, [&] { fn(*out_present, *out); });
}

template <class CList, class CItem, class CppItem, class Convert>
void convertList(CList& out, const std::vector<CppItem>& source, Convert&& convert)
{
    if (source.empty()) {
        out.items = nullptr;
        out.length = 0;
        return;
    }
    out.items = allocArray<CItem>(source.size());
    out.length = source.size();
    for (std::size_t index = 0; index < source.size(); ++index)
        convert(source[index], out.items[index]);
}

template <class CItem, class CppItem, class Convert>
std::vector<CppItem> convertInputList(const CItem* items, std::size_t length, Convert&& convert)
{
    if (length != 0 && !items)
        throw InvalidInput("list pointer is null");
    std::vector<CppItem> result;
    result.reserve(length);
    for (std::size_t index = 0; index < length; ++index)
        result.push_back(convert(items[index]));
    return result;
}

void toC(const OpenedDocument& document, paperbox_opened_document& out);
void toC(const model::ResolvedLink& link, paperbox_resolved_link& out);
void toC(const std::vector<model::TextBox>& boxes, paperbox_text_box_list& out);
void toC(const model::OcrResult& result, paperbox_ocr_result& out);
void toC(const std::vector<model::Font>& fonts, paperbox_font_list& out);
void toC(const std::vector<model::EmbeddedFile>& files, paperbox_embedded_file_list& out);
void toC(const std::vector<model::OutlineNode>& nodes, paperbox_outline_node_list& out);
void toC(const model::LayersResponse& response, paperbox_layers_response& out);
void toC(const model::DocumentMetadata& metadata, paperbox_document_metadata& out);
void toC(const model::AnnotationHandle& handle, paperbox_annotation_handle& out);
void toC(const std::vector<model::OutputFormatInfo>& formats, paperbox_output_format_list& out);
void toC(const model::SignResponse& response, paperbox_sign_response& out);
void toC(const model::FormUpdateResponse& response, paperbox_form_update_response& out);
void toC(const model::SandboxStatus& status, paperbox_sandbox_status& out);
void toC(RenderedPage&& page, paperbox_rendered_page& out);
void toC(const std::deque<Event>& events, paperbox_event_list& out);
paperbox_export_profile toC(const model::ExportProfile& profile);

LaunchOptions fromC(const paperbox_launch_options& options);
OpenOptions fromC(const paperbox_open_options& options);
PageRenderRequest fromC(const paperbox_page_render_request& request);
model::DocumentSettings fromC(const paperbox_document_settings& settings);
model::ExportOptions fromC(const paperbox_export_options& options);
model::Annotation fromC(const paperbox_annotation& annotation);
model::SetLayerRequest fromC(const paperbox_set_layer_request& request);
model::SignOptions fromC(const paperbox_sign_options& options);
model::FormUpdateRequest fromC(const paperbox_form_update_request& request);
model::FormResetRequest fromC(const paperbox_form_reset_request& request);
model::FormButtonClickRequest fromC(const paperbox_form_button_click_request& request);
std::vector<model::OutputFormatInfo> fromC(const paperbox_output_format_list& formats);
model::LayersResponse fromC(const paperbox_layers_response& response);
model::SandboxStatus fromC(const paperbox_sandbox_status& status);
std::vector<model::TextBox> fromCTextBoxes(const paperbox_text_box* boxes, std::size_t count);
std::vector<std::string> fromCStrings(const paperbox_string* values, std::size_t count);

} // namespace paperbox::capi

#endif
