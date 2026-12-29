// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later
#include "capi/internal.hpp"

#include <cstdint>
#include <iostream>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::cerr << __LINE__ << ": " #condition "\n";                                                             \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

namespace {

#define EXPECT_STATUS(call, expected)                                                                                  \
    do {                                                                                                               \
        paperbox_error errorStorage { };                                                                               \
        paperbox_error* error = &errorStorage;                                                                         \
        const auto status = (call);                                                                                    \
        if (status != (expected) || error->code != (expected)                                                          \
            || ((expected) != PAPERBOX_STATUS_OK && error->message.length == 0)) {                                     \
            std::cerr << __LINE__ << ": " #call " status=" << static_cast<int>(status)                                 \
                      << " error=" << static_cast<int>(error->code) << '\n';                                           \
            paperbox_error_clear(error);                                                                               \
            return 1;                                                                                                  \
        }                                                                                                              \
        paperbox_error_clear(error);                                                                                   \
    } while (false)

void noteWakeup(void* user_data)
{
    ++(*static_cast<int*>(user_data));
}

void unusedSigningProvider(void*, const paperbox_signing_input*, paperbox_cms_result* out)
{
    out->result = PAPERBOX_SIGNING_RESULT_SUCCESS;
}

int verifyLifecycle(paperbox_client* client)
{
    paperbox_error createError { };
    CHECK(paperbox_client_set_event_wakeup(nullptr, nullptr, nullptr, &createError) == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(createError.code == PAPERBOX_STATUS_INVALID_REQUEST && createError.message.length != 0);
    paperbox_client* temporary = paperbox_client_create(&createError);
    CHECK(temporary != nullptr && createError.code == PAPERBOX_STATUS_OK && createError.message.data == nullptr);
    paperbox_client_destroy(temporary);

    CHECK(!paperbox_client_is_connected(nullptr));
    CHECK(!paperbox_client_is_connected(client));

    uint64_t memory = 99;
    CHECK(!paperbox_client_worker_memory_bytes(nullptr, &memory) && memory == 99);
    CHECK(!paperbox_client_worker_memory_bytes(client, nullptr));
    CHECK(!paperbox_client_worker_memory_bytes(client, &memory) && memory == 0);

    CHECK(paperbox_client_state(nullptr) == PAPERBOX_STATE_STOPPED);
    CHECK(paperbox_client_state(client) == PAPERBOX_STATE_STOPPED);
    CHECK(paperbox_client_restart_count(nullptr) == 0 && paperbox_client_restart_count(client) == 0);
    CHECK(paperbox_client_document_epoch(nullptr) == 0 && paperbox_client_document_epoch(client) == 0);
    CHECK(!paperbox_client_uses_system_mupdf(nullptr) && !paperbox_client_uses_system_mupdf(client));

    paperbox_sandbox_status sandbox { };
    EXPECT_STATUS(paperbox_client_sandbox_status(nullptr, &sandbox, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_sandbox_status(client, &sandbox, error), PAPERBOX_STATUS_OK);
    paperbox_sandbox_status_clear(&sandbox);

    paperbox_string version { };
    EXPECT_STATUS(paperbox_client_engine_version(nullptr, &version, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_engine_version(client, &version, error), PAPERBOX_STATUS_OK);
    paperbox_string_clear(&version);

    int wakeups = 0;
    EXPECT_STATUS(paperbox_client_set_event_wakeup(nullptr, noteWakeup, &wakeups, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_set_event_wakeup(client, noteWakeup, &wakeups, error), PAPERBOX_STATUS_OK);
    EXPECT_STATUS(paperbox_client_set_event_wakeup(client, nullptr, nullptr, error), PAPERBOX_STATUS_OK);
    CHECK(wakeups == 0);

    paperbox_event_list events { };
    EXPECT_STATUS(paperbox_client_take_events(nullptr, &events, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_take_events(client, &events, error), PAPERBOX_STATUS_OK);
    CHECK(events.items == nullptr && events.length == 0);
    paperbox_event_list_clear(&events);

    EXPECT_STATUS(paperbox_client_start_session(nullptr, nullptr, error), PAPERBOX_STATUS_INVALID_REQUEST);

    paperbox_client_commit_session_ready(nullptr);
    paperbox_client_commit_session_ready(client);
    CHECK(paperbox_client_state(client) == PAPERBOX_STATE_READY);
    paperbox_client_commit_session_failed(nullptr);
    paperbox_client_commit_session_failed(client);
    CHECK(paperbox_client_state(client) == PAPERBOX_STATE_FAILED);
    paperbox_client_stop(nullptr);
    paperbox_client_stop(client);
    CHECK(paperbox_client_state(client) == PAPERBOX_STATE_STOPPED);
    return 0;
}

int verifyDocumentOperations(paperbox_client* client)
{
    paperbox_opened_document opened { };
    const paperbox_open_options openOptions = paperbox_open_options_default();
    EXPECT_STATUS(paperbox_client_open(nullptr, "missing.pdf", &openOptions, &opened, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_open(client, nullptr, &openOptions, &opened, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_open(client, "missing.pdf", &openOptions, &opened, error),
                  PAPERBOX_STATUS_UNAVAILABLE);
    CHECK(paperbox_client_open(client, "missing.pdf", nullptr, &opened, nullptr) == PAPERBOX_STATUS_UNAVAILABLE);
    paperbox_opened_document_clear(&opened);
    CHECK(!paperbox_client_close(nullptr));
    CHECK(!paperbox_client_close(client));

    const std::uint8_t bytes[] { 1, 2 };
    EXPECT_STATUS(paperbox_client_open_data(nullptr, bytes, sizeof(bytes), &openOptions, &opened, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_open_data(client, nullptr, 1, &openOptions, &opened, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_open_data(client, bytes, sizeof(bytes), &openOptions, &opened, error),
                  PAPERBOX_STATUS_UNAVAILABLE);
    EXPECT_STATUS(paperbox_client_open_data(client, nullptr, 0, nullptr, &opened, error), PAPERBOX_STATUS_UNAVAILABLE);
    paperbox_opened_document_clear(&opened);

    paperbox_resolved_link link { };
    EXPECT_STATUS(paperbox_client_resolve_link(nullptr, "https://example.com", &link, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_resolve_link(client, nullptr, &link, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_resolve_link(client, "https://example.com", &link, error), PAPERBOX_STATUS_OK);
    paperbox_resolved_link_clear(&link);

    paperbox_text_box_list boxes { };
    EXPECT_STATUS(paperbox_client_extract_page_text(nullptr, 0, 72, 72, false, &boxes, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_extract_page_text(client, 0, 72, 72, true, &boxes, error),
                  PAPERBOX_STATUS_UNAVAILABLE);
    paperbox_text_box_list_clear(&boxes);

    uint64_t jobId = 42;
    EXPECT_STATUS(paperbox_client_submit_ocr_page(nullptr, 0, "eng", 150, &jobId, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(jobId == 0);
    jobId = 42;
    EXPECT_STATUS(paperbox_client_submit_ocr_page(client, 0, "eng", 150, nullptr, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(jobId == 42);
    EXPECT_STATUS(paperbox_client_submit_ocr_page(client, 0, nullptr, 150, &jobId, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(jobId == 0);
    EXPECT_STATUS(paperbox_client_submit_ocr_page(client, 0, "eng", 150, &jobId, error), PAPERBOX_STATUS_UNAVAILABLE);
    CHECK(jobId == 0);

    paperbox_ocr_result ocr { };
    EXPECT_STATUS(paperbox_client_take_ocr_result(nullptr, 7, &ocr, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_take_ocr_result(client, 7, &ocr, error), PAPERBOX_STATUS_UNAVAILABLE);
    paperbox_ocr_result_clear(&ocr);
    CHECK(!paperbox_client_cancel_ocr_jobs(nullptr));
    CHECK(!paperbox_client_cancel_ocr_jobs(client));
    return 0;
}

int verifyQueriesAndAnnotations(paperbox_client* client)
{
    paperbox_font_list fonts { };
    EXPECT_STATUS(paperbox_client_fonts(nullptr, 0, &fonts, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_fonts(client, 0, &fonts, error), PAPERBOX_STATUS_OK);
    paperbox_font_list_clear(&fonts);

    bool present = true;
    paperbox_embedded_file_list files { };
    EXPECT_STATUS(paperbox_client_embedded_files(nullptr, &present, &files, error), PAPERBOX_STATUS_INVALID_REQUEST);
    present = true;
    EXPECT_STATUS(paperbox_client_embedded_files(client, &present, &files, error), PAPERBOX_STATUS_OK);
    CHECK(!present);
    EXPECT_STATUS(paperbox_client_embedded_files(client, nullptr, &files, error), PAPERBOX_STATUS_INVALID_REQUEST);
    paperbox_embedded_file_list_clear(&files);

    bool generated = true;
    paperbox_outline_node_list outline { };
    EXPECT_STATUS(paperbox_client_synopsis(nullptr, false, &present, &generated, &outline, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    present = true;
    generated = true;
    EXPECT_STATUS(paperbox_client_synopsis(client, true, &present, &generated, &outline, error), PAPERBOX_STATUS_OK);
    CHECK(!present && !generated);
    paperbox_outline_node_list_clear(&outline);

    paperbox_layers_response layers { };
    present = true;
    EXPECT_STATUS(paperbox_client_layers(nullptr, &present, &layers, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_layers(client, &present, &layers, error), PAPERBOX_STATUS_OK);
    CHECK(!present);
    paperbox_layers_response_clear(&layers);

    const paperbox_set_layer_request setLayer = paperbox_set_layer_request_default();
    EXPECT_STATUS(paperbox_client_set_layer(nullptr, &setLayer, &present, &layers, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_set_layer(client, nullptr, &present, &layers, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_set_layer(client, &setLayer, &present, &layers, error), PAPERBOX_STATUS_OK);
    CHECK(!present);
    paperbox_layers_response_clear(&layers);

    paperbox_document_metadata metadata { };
    EXPECT_STATUS(paperbox_client_get_document_info(nullptr, nullptr, 0, &metadata, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_get_document_info(client, nullptr, 1, &metadata, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    const paperbox_string keys[] { { "title", 5 } };
    EXPECT_STATUS(paperbox_client_get_document_info(client, keys, 1, &metadata, error), PAPERBOX_STATUS_OK);
    paperbox_document_metadata_clear(&metadata);

    const paperbox_annotation annotation = paperbox_annotation_default();
    paperbox_annotation_handle handle { };
    present = true;
    EXPECT_STATUS(paperbox_client_add_annotation(nullptr, 0, &annotation, &present, &handle, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_add_annotation(client, 0, nullptr, &present, &handle, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    present = true;
    EXPECT_STATUS(paperbox_client_add_annotation(client, 0, &annotation, &present, &handle, error), PAPERBOX_STATUS_OK);
    CHECK(!present);
    paperbox_annotation_handle_clear(&handle);
    CHECK(!paperbox_client_modify_annotation(nullptr, 0, "handle", &annotation, false));
    CHECK(!paperbox_client_modify_annotation(client, 0, nullptr, &annotation, false));
    CHECK(!paperbox_client_modify_annotation(client, 0, "handle", nullptr, false));
    CHECK(!paperbox_client_modify_annotation(client, 0, "handle", &annotation, true));
    CHECK(!paperbox_client_remove_annotation(nullptr, 0, "handle"));
    CHECK(!paperbox_client_remove_annotation(client, 0, nullptr));
    CHECK(!paperbox_client_remove_annotation(client, 0, "handle"));
    return 0;
}

int verifyExportSigningAndForms(paperbox_client* client)
{
    paperbox_output_format_list formats { };
    EXPECT_STATUS(paperbox_client_query_output_formats(nullptr, &formats, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_query_output_formats(client, &formats, error), PAPERBOX_STATUS_UNAVAILABLE);
    paperbox_output_format_list_clear(&formats);

    const paperbox_export_options exportOptions = paperbox_export_options_default();
    EXPECT_STATUS(paperbox_client_export_to_file(nullptr, "out.pdf", &exportOptions, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_export_to_file(client, "out.pdf", nullptr, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_export_to_file(client, nullptr, &exportOptions, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_export_to_file(client, "out.pdf", &exportOptions, error),
                  PAPERBOX_STATUS_UNAVAILABLE);

    uint64_t exportJob = 99;
    EXPECT_STATUS(paperbox_client_submit_export(nullptr, "out.pdf", &exportOptions, &exportJob, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(exportJob == 0);
    exportJob = 99;
    EXPECT_STATUS(paperbox_client_submit_export(client, "out.pdf", &exportOptions, nullptr, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_submit_export(client, "out.pdf", nullptr, &exportJob, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(exportJob == 0);
    EXPECT_STATUS(paperbox_client_submit_export(client, nullptr, &exportOptions, &exportJob, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_submit_export(client, "out.pdf", &exportOptions, &exportJob, error),
                  PAPERBOX_STATUS_UNAVAILABLE);
    CHECK(exportJob == 0);

    const paperbox_sign_options signOptions = paperbox_sign_options_default();
    paperbox_sign_response signResponse { };
    EXPECT_STATUS(
        paperbox_client_sign_to_file(nullptr, &signOptions, nullptr, nullptr, "signed.pdf", &signResponse, error),
        PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_sign_to_file(client, nullptr, nullptr, nullptr, "signed.pdf", &signResponse, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_sign_to_file(client, &signOptions, nullptr, nullptr, nullptr, &signResponse, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(
        paperbox_client_sign_to_file(client, &signOptions, nullptr, nullptr, "signed.pdf", &signResponse, error),
        PAPERBOX_STATUS_OK);
    CHECK(signResponse.result == PAPERBOX_SIGNING_RESULT_GENERIC_ERROR);
    paperbox_sign_response_clear(&signResponse);
    EXPECT_STATUS(paperbox_client_sign_to_file(
                      client, &signOptions, unusedSigningProvider, nullptr, "signed.pdf", &signResponse, error),
                  PAPERBOX_STATUS_OK);
    CHECK(signResponse.result == PAPERBOX_SIGNING_RESULT_GENERIC_ERROR);
    paperbox_sign_response_clear(&signResponse);

    bool present = true;
    paperbox_form_update_response formResponse { };
    const paperbox_form_update_request updateRequest { };
    const paperbox_form_reset_request resetRequest { };
    const paperbox_form_button_click_request clickRequest { };
    EXPECT_STATUS(paperbox_client_update_form(nullptr, &updateRequest, &present, &formResponse, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_update_form(client, nullptr, &present, &formResponse, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    present = true;
    EXPECT_STATUS(paperbox_client_update_form(client, &updateRequest, &present, &formResponse, error),
                  PAPERBOX_STATUS_OK);
    CHECK(!present);
    paperbox_form_update_response_clear(&formResponse);

    EXPECT_STATUS(paperbox_client_reset_form(nullptr, &resetRequest, &present, &formResponse, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_reset_form(client, nullptr, &present, &formResponse, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    present = true;
    EXPECT_STATUS(paperbox_client_reset_form(client, &resetRequest, &present, &formResponse, error),
                  PAPERBOX_STATUS_OK);
    CHECK(!present);
    paperbox_form_update_response_clear(&formResponse);

    EXPECT_STATUS(paperbox_client_click_form_button(nullptr, &clickRequest, &present, &formResponse, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_click_form_button(client, nullptr, &present, &formResponse, error),
                  PAPERBOX_STATUS_INVALID_REQUEST);
    present = true;
    EXPECT_STATUS(paperbox_client_click_form_button(client, &clickRequest, &present, &formResponse, error),
                  PAPERBOX_STATUS_OK);
    CHECK(!present);
    paperbox_form_update_response_clear(&formResponse);

    const paperbox_document_settings settings = paperbox_document_settings_default();
    EXPECT_STATUS(paperbox_client_apply_settings(nullptr, &settings, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_apply_settings(client, nullptr, error), PAPERBOX_STATUS_INVALID_REQUEST);
    EXPECT_STATUS(paperbox_client_apply_settings(client, &settings, error), PAPERBOX_STATUS_UNAVAILABLE);
    return 0;
}

int verifyRenderJobPaths()
{
    paperbox_error error { };
    const paperbox_page_render_request request = paperbox_page_render_request_default();
    CHECK(paperbox_client_render_async(nullptr, &request, &error) == nullptr);
    CHECK(error.code == PAPERBOX_STATUS_INVALID_REQUEST);
    paperbox_error_clear(&error);

    CHECK(!paperbox_render_job_wait_for(nullptr, 0));
    paperbox_render_job_cancel(nullptr);
    paperbox_rendered_page page { };
    EXPECT_STATUS(paperbox_render_job_take_result(nullptr, &page, error), PAPERBOX_STATUS_INVALID_REQUEST);

    paperbox_render_job emptyJob { };
    CHECK(!paperbox_render_job_wait_for(&emptyJob, 0));
    paperbox_render_job_cancel(&emptyJob);
    EXPECT_STATUS(paperbox_render_job_take_result(&emptyJob, &page, error), PAPERBOX_STATUS_INVALID_REQUEST);
    paperbox_rendered_page_clear(&page);
    return 0;
}

} // namespace

int main()
{
    paperbox_client* client = paperbox_client_create(nullptr);
    CHECK(client != nullptr);
    if (verifyLifecycle(client) != 0 || verifyDocumentOperations(client) != 0
        || verifyQueriesAndAnnotations(client) != 0 || verifyExportSigningAndForms(client) != 0
        || verifyRenderJobPaths() != 0) {
        paperbox_client_destroy(client);
        return 1;
    }
    paperbox_client_destroy(client);
    paperbox_client_destroy(nullptr);
    return 0;
}
