// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "internal.hpp"

#include <chrono>
#include <filesystem>
#include <span>
#include <string>
#include <utility>

namespace paperbox::capi {
namespace {

paperbox::WorkerClient& nativeClient(paperbox_client* client)
{
    if (!client)
        throw InvalidInput("client is null");
    return client->value;
}

const paperbox::WorkerClient& nativeClient(const paperbox_client* client)
{
    if (!client)
        throw InvalidInput("client is null");
    return client->value;
}

paperbox::CmsResult
runSigningProvider(paperbox_signing_provider_fn provider, void* user_data, const paperbox::model::SigningInput& input)
{
    paperbox_signing_input cInput { };
    cInput.certificate_nickname = { input.certificateNickname.data(), input.certificateNickname.size() };
    std::memcpy(cInput.digest, input.digest.data(), input.digest.size());

    paperbox_cms_result cResult { };
    cResult.result = PAPERBOX_SIGNING_RESULT_GENERIC_ERROR;
    provider(user_data, &cInput, &cResult);

    paperbox::CmsResult result;
    switch (cResult.result) {
    case PAPERBOX_SIGNING_RESULT_SUCCESS:
    case PAPERBOX_SIGNING_RESULT_GENERIC_ERROR:
    case PAPERBOX_SIGNING_RESULT_FIELD_ALREADY_SIGNED:
    case PAPERBOX_SIGNING_RESULT_KEY_MISSING:
    case PAPERBOX_SIGNING_RESULT_WRITE_FAILED:
    case PAPERBOX_SIGNING_RESULT_USER_CANCELLED:
    case PAPERBOX_SIGNING_RESULT_BAD_PASSPHRASE:
        result.result = static_cast<paperbox::model::SigningResult>(cResult.result);
        break;
    default:
        result.result = paperbox::model::SigningResult::GenericError;
        result.details = "signing provider returned an invalid result";
        return result;
    }
    try {
        result.details = fromCString(cResult.details);
        result.cms = fromCBytes(cResult.cms);
    } catch (...) {
        result.result = paperbox::model::SigningResult::GenericError;
        result.details = "signing provider returned invalid data";
        result.cms.clear();
    }
    return result;
}

} // namespace
} // namespace paperbox::capi

extern "C" {

paperbox_client* paperbox_client_create(paperbox_error* error)
{
    if (error)
        paperbox::capi::clear(error);
    try {
        return new paperbox_client { };
    } catch (const std::exception& failure) {
        paperbox::capi::setError(error, PAPERBOX_STATUS_INTERNAL, failure.what());
        return nullptr;
    } catch (...) {
        paperbox::capi::setError(error, PAPERBOX_STATUS_INTERNAL, "unknown native exception");
        return nullptr;
    }
}

void paperbox_client_destroy(paperbox_client* client)
{
    try {
        delete client;
    } catch (...) {
    }
}

paperbox_status
paperbox_client_start_session(paperbox_client* client, const paperbox_launch_options* options, paperbox_error* error)
{
    return paperbox::capi::callStatus(error, [&] {
        auto& native = paperbox::capi::nativeClient(client);
        auto launchOptions = options ? paperbox::capi::fromC(*options) : paperbox::LaunchOptions { };
        paperbox::capi::unwrap(native.startSession(std::move(launchOptions)));
    });
}

void paperbox_client_stop(paperbox_client* client)
{
    if (!client)
        return;
    try {
        client->value.stop();
    } catch (...) {
    }
}

bool paperbox_client_is_connected(const paperbox_client* client)
{
    if (!client)
        return false;
    try {
        return client->value.isConnected();
    } catch (...) {
        return false;
    }
}

bool paperbox_client_worker_memory_bytes(const paperbox_client* client, uint64_t* out_bytes)
{
    if (!client || !out_bytes)
        return false;
    *out_bytes = 0;
    try {
        const auto bytes = client->value.workerMemoryBytes();
        if (!bytes)
            return false;
        *out_bytes = *bytes;
        return true;
    } catch (...) {
        return false;
    }
}

paperbox_state paperbox_client_state(const paperbox_client* client)
{
    if (!client)
        return PAPERBOX_STATE_STOPPED;
    try {
        return static_cast<paperbox_state>(client->value.state());
    } catch (...) {
        return PAPERBOX_STATE_FAILED;
    }
}

uint64_t paperbox_client_restart_count(const paperbox_client* client)
{
    if (!client)
        return 0;
    try {
        return client->value.restartCount();
    } catch (...) {
        return 0;
    }
}

uint64_t paperbox_client_document_epoch(const paperbox_client* client)
{
    if (!client)
        return 0;
    try {
        return client->value.documentEpoch();
    } catch (...) {
        return 0;
    }
}

paperbox_status
paperbox_client_sandbox_status(const paperbox_client* client, paperbox_sandbox_status* out, paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_sandbox_status& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        paperbox::capi::toC(native.sandboxStatus(), result);
    });
}

paperbox_status
paperbox_client_engine_version(const paperbox_client* client, paperbox_string* out, paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_string& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        result = paperbox::capi::toCString(native.engineVersion());
    });
}

bool paperbox_client_uses_system_mupdf(const paperbox_client* client)
{
    if (!client)
        return false;
    try {
        return client->value.usesSystemMuPdf();
    } catch (...) {
        return false;
    }
}

void paperbox_client_commit_session_ready(paperbox_client* client)
{
    if (!client)
        return;
    try {
        client->value.commitSessionReady();
    } catch (...) {
    }
}

void paperbox_client_commit_session_failed(paperbox_client* client)
{
    if (!client)
        return;
    try {
        client->value.commitSessionFailed();
    } catch (...) {
    }
}

paperbox_status paperbox_client_set_event_wakeup(paperbox_client* client,
                                                 paperbox_wakeup_fn wakeup,
                                                 void* user_data,
                                                 paperbox_error* error)
{
    return paperbox::capi::callStatus(error, [&] {
        auto& native = paperbox::capi::nativeClient(client);
        if (wakeup)
            native.setEventWakeup([wakeup, user_data] { wakeup(user_data); });
        else
            native.setEventWakeup({ });
    });
}

paperbox_status paperbox_client_take_events(paperbox_client* client, paperbox_event_list* out, paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_event_list& result) {
        auto& native = paperbox::capi::nativeClient(client);
        paperbox::capi::toC(native.takeEvents(), result);
    });
}

paperbox_status paperbox_client_open(paperbox_client* client,
                                     const char* path,
                                     const paperbox_open_options* options,
                                     paperbox_opened_document* out,
                                     paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_opened_document& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        const auto cppPath = std::filesystem::path(paperbox::capi::requireCString(path, "path"));
        const auto openOptions = options ? paperbox::capi::fromC(*options) : paperbox::OpenOptions { };
        const auto opened = paperbox::capi::unwrap(native.open(cppPath, openOptions));
        paperbox::capi::toC(opened, result);
    });
}

paperbox_status paperbox_client_open_data(paperbox_client* client,
                                          const uint8_t* data,
                                          size_t length,
                                          const paperbox_open_options* options,
                                          paperbox_opened_document* out,
                                          paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_opened_document& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        if (length != 0 && !data)
            throw paperbox::capi::InvalidInput("document data is null");
        const auto bytes = length == 0 ? std::span<const std::byte> { }
                                       : std::span<const std::byte>(reinterpret_cast<const std::byte*>(data), length);
        const auto openOptions = options ? paperbox::capi::fromC(*options) : paperbox::OpenOptions { };
        const auto opened = paperbox::capi::unwrap(native.openData(bytes, openOptions));
        paperbox::capi::toC(opened, result);
    });
}

bool paperbox_client_close(paperbox_client* client)
{
    if (!client)
        return false;
    try {
        return client->value.close();
    } catch (...) {
        return false;
    }
}

paperbox_status paperbox_client_resolve_link(const paperbox_client* client,
                                             const char* uri,
                                             paperbox_resolved_link* out,
                                             paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_resolved_link& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        const auto link = native.resolveLink(paperbox::capi::requireCString(uri, "uri"));
        paperbox::capi::toC(link, result);
    });
}

paperbox_status paperbox_client_extract_page_text(const paperbox_client* client,
                                                  int32_t page,
                                                  double dpi_x,
                                                  double dpi_y,
                                                  bool skip_annots,
                                                  paperbox_text_box_list* out,
                                                  paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_text_box_list& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        const auto boxes = paperbox::capi::unwrap(native.extractPageText(page, dpi_x, dpi_y, skip_annots));
        paperbox::capi::toC(boxes, result);
    });
}

paperbox_status paperbox_client_submit_ocr_page(const paperbox_client* client,
                                                int32_t page,
                                                const char* language,
                                                int32_t dpi,
                                                uint64_t* out_job_id,
                                                paperbox_error* error)
{
    if (out_job_id)
        *out_job_id = 0;
    return paperbox::capi::callStatus(error, [&] {
        if (!out_job_id)
            throw paperbox::capi::InvalidInput("job output pointer is null");
        const auto& native = paperbox::capi::nativeClient(client);
        *out_job_id = paperbox::capi::unwrap(
            native.submitOcrPage(page, paperbox::capi::requireCString(language, "language"), dpi));
    });
}

paperbox_status paperbox_client_take_ocr_result(const paperbox_client* client,
                                                uint64_t job_id,
                                                paperbox_ocr_result* out,
                                                paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_ocr_result& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        const auto ocr = paperbox::capi::unwrap(native.takeOcrResult(job_id));
        paperbox::capi::toC(ocr, result);
    });
}

bool paperbox_client_cancel_ocr_jobs(const paperbox_client* client)
{
    if (!client)
        return false;
    try {
        return client->value.cancelOcrJobs();
    } catch (...) {
        return false;
    }
}

paperbox_status
paperbox_client_fonts(const paperbox_client* client, int32_t page, paperbox_font_list* out, paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_font_list& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        paperbox::capi::toC(native.fonts(page), result);
    });
}

paperbox_status paperbox_client_embedded_files(const paperbox_client* client,
                                               bool* out_present,
                                               paperbox_embedded_file_list* out,
                                               paperbox_error* error)
{
    return paperbox::capi::callWithOptionalOut(
        error, out_present, out, [&](bool& present, paperbox_embedded_file_list& result) {
            const auto& native = paperbox::capi::nativeClient(client);
            const auto files = native.embeddedFiles();
            if (!files)
                return;
            paperbox::capi::toC(*files, result);
            present = true;
        });
}

paperbox_status paperbox_client_synopsis(const paperbox_client* client,
                                         bool allow_heuristic,
                                         bool* out_present,
                                         bool* out_generated_synopsis,
                                         paperbox_outline_node_list* out,
                                         paperbox_error* error)
{
    if (out_generated_synopsis)
        *out_generated_synopsis = false;
    return paperbox::capi::callWithOptionalOut(
        error, out_present, out, [&](bool& present, paperbox_outline_node_list& result) {
            const auto& native = paperbox::capi::nativeClient(client);
            bool generated = false;
            const auto nodes = native.synopsis(allow_heuristic, &generated);
            if (!nodes)
                return;
            paperbox::capi::toC(*nodes, result);
            if (out_generated_synopsis)
                *out_generated_synopsis = generated;
            present = true;
        });
}

paperbox_status paperbox_client_layers(const paperbox_client* client,
                                       bool* out_present,
                                       paperbox_layers_response* out,
                                       paperbox_error* error)
{
    return paperbox::capi::callWithOptionalOut(
        error, out_present, out, [&](bool& present, paperbox_layers_response& result) {
            const auto& native = paperbox::capi::nativeClient(client);
            const auto layers = native.layers();
            if (!layers)
                return;
            paperbox::capi::toC(*layers, result);
            present = true;
        });
}

paperbox_status paperbox_client_set_layer(const paperbox_client* client,
                                          const paperbox_set_layer_request* request,
                                          bool* out_present,
                                          paperbox_layers_response* out,
                                          paperbox_error* error)
{
    return paperbox::capi::callWithOptionalOut(
        error, out_present, out, [&](bool& present, paperbox_layers_response& result) {
            const auto& native = paperbox::capi::nativeClient(client);
            if (!request)
                throw paperbox::capi::InvalidInput("layer request is null");
            const auto layers = native.setLayer(paperbox::capi::fromC(*request));
            if (!layers)
                return;
            paperbox::capi::toC(*layers, result);
            present = true;
        });
}

paperbox_status paperbox_client_get_document_info(const paperbox_client* client,
                                                  const paperbox_string* keys,
                                                  size_t key_count,
                                                  paperbox_document_metadata* out,
                                                  paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_document_metadata& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        const auto requestedKeys = paperbox::capi::fromCStrings(keys, key_count);
        paperbox::capi::toC(native.getDocumentInfo(requestedKeys), result);
    });
}

paperbox_status paperbox_client_add_annotation(const paperbox_client* client,
                                               int32_t page,
                                               const paperbox_annotation* annotation,
                                               bool* out_present,
                                               paperbox_annotation_handle* out,
                                               paperbox_error* error)
{
    return paperbox::capi::callWithOptionalOut(
        error, out_present, out, [&](bool& present, paperbox_annotation_handle& result) {
            const auto& native = paperbox::capi::nativeClient(client);
            if (!annotation)
                throw paperbox::capi::InvalidInput("annotation is null");
            const auto handle = native.addAnnotation(page, paperbox::capi::fromC(*annotation));
            if (!handle)
                return;
            paperbox::capi::toC(*handle, result);
            present = true;
        });
}

bool paperbox_client_modify_annotation(const paperbox_client* client,
                                       int32_t page,
                                       const char* handle,
                                       const paperbox_annotation* annotation,
                                       bool appearance)
{
    try {
        const auto& native = paperbox::capi::nativeClient(client);
        if (!annotation)
            throw paperbox::capi::InvalidInput("annotation is null");
        return native.modifyAnnotation(
            page, paperbox::capi::requireCString(handle, "handle"), paperbox::capi::fromC(*annotation), appearance);
    } catch (...) {
        return false;
    }
}

bool paperbox_client_remove_annotation(const paperbox_client* client, int32_t page, const char* handle)
{
    try {
        const auto& native = paperbox::capi::nativeClient(client);
        return native.removeAnnotation(page, paperbox::capi::requireCString(handle, "handle"));
    } catch (...) {
        return false;
    }
}

paperbox_status paperbox_client_query_output_formats(const paperbox_client* client,
                                                     paperbox_output_format_list* out,
                                                     paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_output_format_list& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        paperbox::capi::toC(paperbox::capi::unwrap(native.queryOutputFormats()), result);
    });
}

paperbox_status paperbox_client_export_to_file(const paperbox_client* client,
                                               const char* target,
                                               const paperbox_export_options* options,
                                               paperbox_error* error)
{
    return paperbox::capi::callStatus(error, [&] {
        const auto& native = paperbox::capi::nativeClient(client);
        if (!options)
            throw paperbox::capi::InvalidInput("export options are null");
        paperbox::capi::unwrap(native.exportToFile(
            std::filesystem::path(paperbox::capi::requireCString(target, "target")), paperbox::capi::fromC(*options)));
    });
}

paperbox_status paperbox_client_submit_export(const paperbox_client* client,
                                              const char* target,
                                              const paperbox_export_options* options,
                                              uint64_t* out_job_id,
                                              paperbox_error* error)
{
    if (out_job_id)
        *out_job_id = 0;
    return paperbox::capi::callStatus(error, [&] {
        if (!out_job_id)
            throw paperbox::capi::InvalidInput("job output pointer is null");
        const auto& native = paperbox::capi::nativeClient(client);
        if (!options)
            throw paperbox::capi::InvalidInput("export options are null");
        *out_job_id = paperbox::capi::unwrap(native.submitExport(
            std::filesystem::path(paperbox::capi::requireCString(target, "target")), paperbox::capi::fromC(*options)));
    });
}

paperbox_status paperbox_client_sign_to_file(const paperbox_client* client,
                                             const paperbox_sign_options* options,
                                             paperbox_signing_provider_fn provider,
                                             void* user_data,
                                             const char* target,
                                             paperbox_sign_response* out,
                                             paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_sign_response& result) {
        const auto& native = paperbox::capi::nativeClient(client);
        if (!options)
            throw paperbox::capi::InvalidInput("signing options are null");
        paperbox::SigningProvider signingProvider;
        if (provider) {
            signingProvider = [provider, user_data](const paperbox::model::SigningInput& input) {
                return paperbox::capi::runSigningProvider(provider, user_data, input);
            };
        }
        const auto response =
            native.signToFile(paperbox::capi::fromC(*options),
                              std::move(signingProvider),
                              std::filesystem::path(paperbox::capi::requireCString(target, "target")));
        paperbox::capi::toC(response, result);
    });
}

paperbox_status paperbox_client_update_form(const paperbox_client* client,
                                            const paperbox_form_update_request* request,
                                            bool* out_present,
                                            paperbox_form_update_response* out,
                                            paperbox_error* error)
{
    return paperbox::capi::callWithOptionalOut(
        error, out_present, out, [&](bool& present, paperbox_form_update_response& result) {
            const auto& native = paperbox::capi::nativeClient(client);
            if (!request)
                throw paperbox::capi::InvalidInput("form update request is null");
            const auto response = native.updateForm(paperbox::capi::fromC(*request));
            if (!response)
                return;
            paperbox::capi::toC(*response, result);
            present = true;
        });
}

paperbox_status paperbox_client_reset_form(const paperbox_client* client,
                                           const paperbox_form_reset_request* request,
                                           bool* out_present,
                                           paperbox_form_update_response* out,
                                           paperbox_error* error)
{
    return paperbox::capi::callWithOptionalOut(
        error, out_present, out, [&](bool& present, paperbox_form_update_response& result) {
            const auto& native = paperbox::capi::nativeClient(client);
            if (!request)
                throw paperbox::capi::InvalidInput("form reset request is null");
            const auto response = native.resetForm(paperbox::capi::fromC(*request));
            if (!response)
                return;
            paperbox::capi::toC(*response, result);
            present = true;
        });
}

paperbox_status paperbox_client_click_form_button(const paperbox_client* client,
                                                  const paperbox_form_button_click_request* request,
                                                  bool* out_present,
                                                  paperbox_form_update_response* out,
                                                  paperbox_error* error)
{
    return paperbox::capi::callWithOptionalOut(
        error, out_present, out, [&](bool& present, paperbox_form_update_response& result) {
            const auto& native = paperbox::capi::nativeClient(client);
            if (!request)
                throw paperbox::capi::InvalidInput("form button request is null");
            const auto response = native.clickFormButton(paperbox::capi::fromC(*request));
            if (!response)
                return;
            paperbox::capi::toC(*response, result);
            present = true;
        });
}

paperbox_status paperbox_client_apply_settings(const paperbox_client* client,
                                               const paperbox_document_settings* settings,
                                               paperbox_error* error)
{
    return paperbox::capi::callStatus(error, [&] {
        const auto& native = paperbox::capi::nativeClient(client);
        if (!settings)
            throw paperbox::capi::InvalidInput("settings are null");
        paperbox::capi::unwrap(native.applySettings(paperbox::capi::fromC(*settings)));
    });
}

paperbox_render_job* paperbox_client_render_async(paperbox_client* client,
                                                  const paperbox_page_render_request* request,
                                                  paperbox_error* error)
{
    if (error)
        paperbox::capi::clear(error);
    try {
        auto& native = paperbox::capi::nativeClient(client);
        if (!request)
            throw paperbox::capi::InvalidInput("render request is null");
        auto job = native.renderAsync(paperbox::capi::fromC(*request));
        auto* wrapper = new paperbox_render_job { };
        wrapper->value.emplace(std::move(job));
        return wrapper;
    } catch (const paperbox::capi::InvalidInput& failure) {
        paperbox::capi::setError(error, PAPERBOX_STATUS_INVALID_REQUEST, failure.what());
        return nullptr;
    } catch (const std::exception& failure) {
        paperbox::capi::setError(error, PAPERBOX_STATUS_INTERNAL, failure.what());
        return nullptr;
    } catch (...) {
        paperbox::capi::setError(error, PAPERBOX_STATUS_INTERNAL, "unknown native exception");
        return nullptr;
    }
}

void paperbox_render_job_destroy(paperbox_render_job* job)
{
    try {
        delete job;
    } catch (...) {
    }
}

bool paperbox_render_job_wait_for(const paperbox_render_job* job, int64_t timeout_milliseconds)
{
    if (!job || !job->value)
        return false;
    try {
        return job->value->waitFor(std::chrono::milliseconds(timeout_milliseconds));
    } catch (...) {
        return false;
    }
}

paperbox_status
paperbox_render_job_take_result(paperbox_render_job* job, paperbox_rendered_page* out, paperbox_error* error)
{
    return paperbox::capi::callWithOut(error, out, [&](paperbox_rendered_page& result) {
        if (!job)
            throw paperbox::capi::InvalidInput("render job is null");
        if (!job->value)
            throw paperbox::capi::InvalidInput("render job has already been consumed");
        paperbox::RenderJob native = std::move(*job->value);
        job->value.reset();
        auto page = paperbox::capi::unwrap(native.takeResult());
        paperbox::capi::toC(std::move(page), result);
    });
}

void paperbox_render_job_cancel(const paperbox_render_job* job)
{
    if (!job || !job->value)
        return;
    try {
        job->value->cancel();
    } catch (...) {
    }
}

paperbox_frame* paperbox_frame_clone(const paperbox_frame* frame)
{
    if (!frame)
        return nullptr;
    try {
        return new paperbox_frame { frame->value };
    } catch (...) {
        return nullptr;
    }
}

bool paperbox_frame_is_valid(const paperbox_frame* frame)
{
    return frame && static_cast<bool>(frame->value);
}

int32_t paperbox_frame_width(const paperbox_frame* frame)
{
    return frame ? static_cast<int32_t>(frame->value.width()) : 0;
}

int32_t paperbox_frame_height(const paperbox_frame* frame)
{
    return frame ? static_cast<int32_t>(frame->value.height()) : 0;
}

int32_t paperbox_frame_stride(const paperbox_frame* frame)
{
    return frame ? static_cast<int32_t>(frame->value.stride()) : 0;
}

const uint8_t* paperbox_frame_pixels(const paperbox_frame* frame, size_t* out_length)
{
    if (!frame) {
        if (out_length)
            *out_length = 0;
        return nullptr;
    }
    const auto pixels = frame->value.pixels();
    if (out_length)
        *out_length = pixels.size();
    return reinterpret_cast<const uint8_t*>(pixels.data());
}

void paperbox_frame_destroy(paperbox_frame* frame)
{
    try {
        delete frame;
    } catch (...) {
    }
}

} // extern "C"
