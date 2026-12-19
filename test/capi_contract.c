// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L

#include <paperbox/paperbox.h>

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition);                                            \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (false)

static paperbox_string borrow(const char* value)
{
    paperbox_string result = { value, strlen(value) };
    return result;
}

static bool string_equals(paperbox_string value, const char* expected)
{
    const size_t length = strlen(expected);
    if (value.length != length)
        return false;
    return length == 0 || (value.data && memcmp(value.data, expected, length) == 0);
}

static bool near(double left, double right)
{
    return fabs(left - right) < 1e-12;
}

static int verify_defaults(void)
{
    const paperbox_launch_options launch = paperbox_launch_options_default();
    CHECK(launch.binary.data == NULL && launch.tess_data_directories.length == 0);

    const paperbox_open_options open = paperbox_open_options_default();
    CHECK(open.type == PAPERBOX_DOCUMENT_TYPE_PDF);

    const paperbox_page_render_request render = paperbox_page_render_request_default();
    CHECK(render.page == 0 && render.width == 0 && render.height == 0 && !render.has_tile && !render.include_links
          && !render.has_document_epoch);

    const paperbox_epub_layout_settings epub = paperbox_epub_layout_settings_default();
    CHECK(epub.font_size == 11 && epub.line_spacing == PAPERBOX_EPUB_LINE_SPACING_NORMAL
          && epub.page_size == PAPERBOX_EPUB_PAGE_SIZE_B5 && epub.font_family == PAPERBOX_EPUB_FONT_FAMILY_DEFAULT
          && !epub.ignore_builtin_css && epub.custom_css_base64.length == 0);

    const paperbox_document_settings settings = paperbox_document_settings_default();
    CHECK(settings.graphics_antialiasing == 8 && settings.text_antialiasing == 8 && settings.image_quality == 0
          && settings.interpolate_images && settings.memory_cache_bytes == 64LL * 1024LL * 1024LL
          && settings.idle_trim_aggressiveness == PAPERBOX_IDLE_TRIM_BALANCED
          && settings.paper_color_rgb == PAPERBOX_THEME_DEFAULT_BACKGROUND && settings.epub.font_size == 11
          && !settings.form_javascript_enabled && !settings.overprint_simulation
          && settings.document_theme == PAPERBOX_DOCUMENT_THEME_DEFAULT);

    const paperbox_annotation annotation = paperbox_annotation_default();
    CHECK(annotation.subtype == PAPERBOX_ANNOTATION_TYPE_TEXT && annotation.color == 0xFFFFFFFFU
          && annotation.flags == 0 && annotation.native_index == -1 && annotation.pdf_object_number == -1
          && !annotation.extras.has_stamp_image && annotation.extras.stamp_image.length == 0);

    const paperbox_export_profile profile = paperbox_export_profile_default();
    CHECK(profile.id == PAPERBOX_EXPORT_PROFILE_ID_INVALID && profile.synchronous && !profile.asynchronous);

    const paperbox_export_options export_options = paperbox_export_options_default();
    CHECK(export_options.profile_id == PAPERBOX_EXPORT_PROFILE_ID_INVALID && export_options.pages.length == 0);

    const paperbox_set_layer_request layer = paperbox_set_layer_request_default();
    CHECK(layer.generation == 0 && layer.id == -1 && !layer.selected);

    const paperbox_sign_options sign = paperbox_sign_options_default();
    CHECK(sign.page == -1 && sign.existing_field_object_number == -1
          && sign.appearance.elements == PAPERBOX_SIGNATURE_ELEMENT_DEFAULT);

    const paperbox_form_value form_value = paperbox_form_value_default();
    CHECK(form_value.kind == PAPERBOX_FORM_VALUE_KIND_TEXT && form_value.data.text.text.length == 0);
    return 0;
}

static int verify_model_helpers(void)
{
    CHECK(paperbox_is_editable_annotation_type(PAPERBOX_ANNOTATION_TYPE_TEXT));
    CHECK(!paperbox_is_editable_annotation_type(PAPERBOX_ANNOTATION_TYPE_LINK));
    CHECK(paperbox_annotation_flag_value(PAPERBOX_ANNOTATION_FLAG_LOCKED_CONTENTS) == (1 << 9));

    CHECK(paperbox_document_type_is_reflowable(PAPERBOX_DOCUMENT_TYPE_EPUB));
    CHECK(paperbox_document_type_is_reflowable(PAPERBOX_DOCUMENT_TYPE_MOBI));
    CHECK(paperbox_document_type_is_reflowable(PAPERBOX_DOCUMENT_TYPE_KINDLE));
    CHECK(!paperbox_document_type_is_reflowable(PAPERBOX_DOCUMENT_TYPE_PDF));

    paperbox_error error = { 0 };
    paperbox_string mime = { 0 };
    CHECK(paperbox_document_type_to_mime(PAPERBOX_DOCUMENT_TYPE_PDF, &mime, &error) == PAPERBOX_STATUS_OK);
    CHECK(string_equals(mime, "application/pdf"));
    paperbox_string_clear(&mime);
    CHECK(mime.data == NULL && mime.length == 0);

    CHECK(paperbox_document_type_to_mime(PAPERBOX_DOCUMENT_TYPE_UNKNOWN, &mime, &error) == PAPERBOX_STATUS_OK);
    CHECK(string_equals(mime, "application/octet-stream"));
    paperbox_string_clear(&mime);

    CHECK(paperbox_document_type_to_mime(PAPERBOX_DOCUMENT_TYPE_PDF, NULL, &error) == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(error.code == PAPERBOX_STATUS_INVALID_REQUEST && error.message.length != 0);
    paperbox_error_clear(&error);
    CHECK(error.code == PAPERBOX_STATUS_OK && error.message.data == NULL);

    CHECK(paperbox_document_type_from_mime("application/x-pdf") == PAPERBOX_DOCUMENT_TYPE_PDF);
    CHECK(paperbox_document_type_from_mime("application/epub+zip") == PAPERBOX_DOCUMENT_TYPE_EPUB);
    CHECK(paperbox_document_type_from_mime("application/xps") == PAPERBOX_DOCUMENT_TYPE_XPS);
    CHECK(paperbox_document_type_from_mime("") == PAPERBOX_DOCUMENT_TYPE_UNKNOWN);
    CHECK(paperbox_document_type_from_mime(NULL) == PAPERBOX_DOCUMENT_TYPE_UNKNOWN);

    const paperbox_point user = paperbox_normalized_to_user_space((paperbox_point) { 0.25, 0.25 }, 400, 800);
    CHECK(near(user.x, 100) && near(user.y, 600));
    const paperbox_point normalized = paperbox_user_space_to_normalized((paperbox_point) { 500, 900 }, 400, 800);
    CHECK(near(normalized.x, 1) && near(normalized.y, 0));
    const paperbox_point zero = paperbox_user_space_to_normalized((paperbox_point) { 100, 100 }, 0, 0);
    CHECK(near(zero.x, 0) && near(zero.y, 0));

    CHECK(paperbox_theme_background(PAPERBOX_DOCUMENT_THEME_DEFAULT) == PAPERBOX_THEME_DEFAULT_BACKGROUND);
    CHECK(paperbox_theme_background(PAPERBOX_DOCUMENT_THEME_TWILIGHT) == PAPERBOX_THEME_TWILIGHT_BACKGROUND);
    CHECK(paperbox_theme_background(PAPERBOX_DOCUMENT_THEME_DUSK) == PAPERBOX_THEME_DUSK_BACKGROUND);
    CHECK(paperbox_theme_background(PAPERBOX_DOCUMENT_THEME_DARK) == PAPERBOX_THEME_DARK_BACKGROUND);
    int32_t red = -1;
    int32_t green = -1;
    int32_t blue = -1;
    paperbox_theme_split_rgb(0x123456U, &red, &green, &blue);
    CHECK(red == 0x12 && green == 0x34 && blue == 0x56);
    paperbox_theme_split_rgb(0x123456U, NULL, NULL, NULL);

    CHECK(paperbox_is_valid_epub_custom_css_base64("", 0));
    CHECK(paperbox_is_valid_epub_custom_css_base64("YQ==", 4));
    CHECK(!paperbox_is_valid_epub_custom_css_base64("!!!", 3));
    CHECK(paperbox_is_valid_epub_custom_css_base64(NULL, 0));
    CHECK(!paperbox_is_valid_epub_custom_css_base64(NULL, 1));

    paperbox_layer_entry entries[] = {
        { .id = 0,
          .depth = 0,
          .name = { .data = "Layer", .length = 5 },
          .type = PAPERBOX_LAYER_TYPE_CHECK_BOX,
          .selected = true,
          .locked = false },
    };
    paperbox_layers_response layers = {
        .generation = 1,
        .entries = { .items = entries, .length = 1 },
    };
    CHECK(paperbox_is_valid_layers_response(&layers));
    layers.generation = 0;
    CHECK(!paperbox_is_valid_layers_response(&layers));
    layers.generation = 1;
    entries[0].id = 1;
    CHECK(!paperbox_is_valid_layers_response(&layers));
    entries[0].id = 0;
    entries[0].depth = 1;
    CHECK(!paperbox_is_valid_layers_response(&layers));
    CHECK(!paperbox_is_valid_layers_response(NULL));

    paperbox_protection_status protections[] = {
        { .id = { .data = "linux.seccomp", .length = 14 },
          .category = PAPERBOX_PROTECTION_CATEGORY_SYSCALL,
          .state = PAPERBOX_PROTECTION_STATE_ENFORCED,
          .required = true,
          .version = { .data = "1", .length = 1 } },
        { .id = { .data = "linux.network", .length = 13 },
          .category = PAPERBOX_PROTECTION_CATEGORY_NETWORK,
          .state = PAPERBOX_PROTECTION_STATE_FAILED,
          .required = true },
    };
    paperbox_sandbox_status sandbox = {
        .platform = { .data = "linux", .length = 5 },
        .profile = { .data = "test", .length = 4 },
        .protections = { .items = protections, .length = 2 },
    };
    CHECK(!paperbox_sandbox_status_is_fully_hardened(&sandbox));
    CHECK(paperbox_sandbox_status_is_partially_active(&sandbox));
    protections[1].state = PAPERBOX_PROTECTION_STATE_ENFORCED;
    CHECK(paperbox_sandbox_status_is_fully_hardened(&sandbox));
    CHECK(!paperbox_sandbox_status_is_partially_active(&sandbox));
    sandbox.platform.data = NULL;
    sandbox.platform.length = 0;
    CHECK(!paperbox_sandbox_status_is_fully_hardened(&sandbox));
    CHECK(paperbox_sandbox_status_is_partially_active(&sandbox));
    CHECK(!paperbox_sandbox_status_is_fully_hardened(NULL));
    CHECK(!paperbox_sandbox_status_is_partially_active(NULL));

    paperbox_export_profile profiles[] = {
        { .id = PAPERBOX_EXPORT_PROFILE_ID_NATIVE,
          .representation = PAPERBOX_EXPORT_REPRESENTATION_NATIVE,
          .content = PAPERBOX_EXPORT_CONTENT_LIVE_DOCUMENT,
          .supported_flags = PAPERBOX_EXPORT_FLAG_PAGE_SELECTION | PAPERBOX_EXPORT_FLAG_INCLUDE_ANNOTATIONS,
          .includes_unsaved_changes = true,
          .synchronous = true,
          .asynchronous = false,
          .cancellation = PAPERBOX_EXPORT_CANCELLATION_QUEUED_ONLY },
    };
    paperbox_output_format_info formats[] = {
        { .id = { .data = "pdf", .length = 3 },
          .mime_type = { .data = "application/pdf", .length = 15 },
          .profiles = { .items = profiles, .length = 1 } },
    };
    paperbox_output_format_list format_list = { .items = formats, .length = 1 };
    paperbox_export_options options = paperbox_export_options_default();
    options.format_id = borrow("pdf");
    options.profile_id = PAPERBOX_EXPORT_PROFILE_ID_NATIVE;
    options.flags = PAPERBOX_EXPORT_FLAG_PAGE_SELECTION | PAPERBOX_EXPORT_FLAG_INCLUDE_ANNOTATIONS;
    int32_t pages[] = { 0 };
    options.pages = (paperbox_i32_list) { .items = pages, .length = 1 };
    paperbox_export_profile found = { 0 };
    CHECK(paperbox_find_export_profile(&format_list, &options, false, 1, &found, &error) == PAPERBOX_STATUS_OK);
    CHECK(found.id == PAPERBOX_EXPORT_PROFILE_ID_NATIVE && found.synchronous && !found.asynchronous);
    CHECK(paperbox_find_export_profile(&format_list, &options, true, 1, &found, &error) == PAPERBOX_STATUS_NOT_FOUND);
    CHECK(error.code == PAPERBOX_STATUS_NOT_FOUND && error.message.length != 0);
    paperbox_error_clear(&error);
    CHECK(paperbox_find_export_profile(NULL, &options, false, 1, &found, &error) == PAPERBOX_STATUS_INVALID_REQUEST);
    paperbox_error_clear(&error);

    const paperbox_cache_usage usage = {
        .ocr_bytes = 10,
        .epub_accelerator_bytes = 20,
        .pdf_toc_bytes = 30,
    };
    CHECK(paperbox_cache_usage_total_bytes(&usage) == 60);
    CHECK(paperbox_cache_usage_total_bytes(NULL) == 0);
    return 0;
}

static void testWakeup(void* user_data)
{
    int* invocations = user_data;
    ++(*invocations);
}

static int verify_client_contract(void)
{
    paperbox_error error = { 0 };
    paperbox_client* client = paperbox_client_create(&error);
    CHECK(client != NULL && error.code == PAPERBOX_STATUS_OK && error.message.data == NULL);
    CHECK(paperbox_client_state(client) == PAPERBOX_STATE_STOPPED);
    CHECK(!paperbox_client_is_connected(client));
    CHECK(paperbox_client_restart_count(client) == 0);
    CHECK(paperbox_client_document_epoch(client) == 0);
    CHECK(!paperbox_client_uses_system_mupdf(client));

    uint64_t memory = 1;
    CHECK(!paperbox_client_worker_memory_bytes(client, &memory) && memory == 0);

    paperbox_sandbox_status sandbox = { 0 };
    CHECK(paperbox_client_sandbox_status(client, &sandbox, &error) == PAPERBOX_STATUS_OK);
    CHECK(!paperbox_sandbox_status_is_fully_hardened(&sandbox));
    paperbox_sandbox_status_clear(&sandbox);
    CHECK(sandbox.platform.data == NULL && sandbox.protections.items == NULL);

    paperbox_string version = { 0 };
    CHECK(paperbox_client_engine_version(client, &version, &error) == PAPERBOX_STATUS_OK);
    paperbox_string_clear(&version);

    int wakeup_invocations = 0;
    CHECK(paperbox_client_set_event_wakeup(client, testWakeup, &wakeup_invocations, &error) == PAPERBOX_STATUS_OK);
    CHECK(paperbox_client_set_event_wakeup(client, NULL, NULL, &error) == PAPERBOX_STATUS_OK);
    CHECK(wakeup_invocations == 0);

    paperbox_event_list events = { 0 };
    CHECK(paperbox_client_take_events(client, &events, &error) == PAPERBOX_STATUS_OK);
    CHECK(events.length == 0 && events.items == NULL);
    paperbox_event_list_clear(&events);

    paperbox_opened_document document = { 0 };
    CHECK(paperbox_client_open(client, "missing.pdf", NULL, &document, &error) == PAPERBOX_STATUS_UNAVAILABLE);
    CHECK(error.code == PAPERBOX_STATUS_UNAVAILABLE && error.message.length != 0);
    CHECK(document.pages.items == NULL && document.pages.length == 0 && document.document_epoch == 0);
    paperbox_error_clear(&error);

    CHECK(paperbox_client_open(client, "missing.pdf", NULL, NULL, &error) == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(error.code == PAPERBOX_STATUS_INVALID_REQUEST && error.message.length != 0);
    paperbox_error_clear(&error);
    CHECK(paperbox_client_open(client, NULL, NULL, &document, &error) == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(error.code == PAPERBOX_STATUS_INVALID_REQUEST);
    paperbox_error_clear(&error);

    CHECK(paperbox_client_render_async(client, NULL, &error) == NULL);
    CHECK(error.code == PAPERBOX_STATUS_INVALID_REQUEST);
    paperbox_error_clear(&error);

    const paperbox_page_render_request request = paperbox_page_render_request_default();
    paperbox_render_job* job = paperbox_client_render_async(client, &request, &error);
    CHECK(job != NULL && error.code == PAPERBOX_STATUS_OK);
    CHECK(paperbox_render_job_wait_for(job, 1000));
    paperbox_rendered_page page = { 0 };
    CHECK(paperbox_render_job_take_result(job, &page, &error) == PAPERBOX_STATUS_UNAVAILABLE);
    CHECK(error.code == PAPERBOX_STATUS_UNAVAILABLE && page.frame == NULL && page.links.links.items == NULL);
    paperbox_error_clear(&error);
    CHECK(paperbox_render_job_take_result(job, &page, &error) == PAPERBOX_STATUS_INVALID_REQUEST);
    CHECK(error.code == PAPERBOX_STATUS_INVALID_REQUEST);
    paperbox_error_clear(&error);
    paperbox_render_job_destroy(job);

    paperbox_render_job* cancelled_job = paperbox_client_render_async(client, &request, &error);
    CHECK(cancelled_job != NULL);
    paperbox_render_job_cancel(cancelled_job);
    CHECK(paperbox_render_job_take_result(cancelled_job, &page, &error) == PAPERBOX_STATUS_CANCELLED);
    paperbox_error_clear(&error);
    paperbox_render_job_destroy(cancelled_job);

    CHECK(paperbox_frame_clone(NULL) == NULL);
    CHECK(!paperbox_frame_is_valid(NULL));
    CHECK(paperbox_frame_width(NULL) == 0 && paperbox_frame_height(NULL) == 0 && paperbox_frame_stride(NULL) == 0);
    size_t pixel_length = 1;
    CHECK(paperbox_frame_pixels(NULL, &pixel_length) == NULL && pixel_length == 0);
    paperbox_frame_destroy(NULL);
    paperbox_render_job_destroy(NULL);

    paperbox_client_stop(client);
    CHECK(paperbox_client_state(client) == PAPERBOX_STATE_STOPPED && !paperbox_client_is_connected(client));
    paperbox_client_destroy(client);
    paperbox_client_destroy(NULL);
    return 0;
}

static int verify_cache(void)
{
    char directory[] = "/tmp/paperbox-capi-cache-XXXXXX";
    CHECK(mkdtemp(directory) != NULL);

    const paperbox_text_box boxes[] = {
        { .text = { .data = "hello", .length = 5 },
          .left = 0.1,
          .top = 0.2,
          .right = 0.3,
          .bottom = 0.4,
          .end_of_line = true },
    };
    CHECK(paperbox_store_cached_ocr(directory, "abc", 0, "eng", PAPERBOX_OCR_BALANCED_DPI, boxes, 1));

    paperbox_text_box_list loaded = { 0 };
    CHECK(paperbox_load_cached_ocr(directory, "abc", 0, "eng", PAPERBOX_OCR_BALANCED_DPI, &loaded));
    CHECK(loaded.length == 1 && loaded.items != NULL);
    CHECK(string_equals(loaded.items[0].text, "hello"));
    CHECK(near(loaded.items[0].left, 0.1) && near(loaded.items[0].bottom, 0.4));
    CHECK(!loaded.items[0].end_of_line);
    paperbox_text_box_list_clear(&loaded);
    CHECK(loaded.items == NULL && loaded.length == 0);

    const paperbox_cache_usage usage = paperbox_measure_cache_usage(directory);
    CHECK(usage.errors == 0 && usage.ocr_bytes > 0 && paperbox_cache_usage_total_bytes(&usage) >= usage.ocr_bytes);
    const paperbox_cache_cleanup cleanup = paperbox_clear_caches(directory, PAPERBOX_CACHE_KIND_OCR);
    CHECK(cleanup.errors == 0 && cleanup.files_removed > 0);

    CHECK(!paperbox_load_cached_ocr(directory, "abc", 0, "eng", PAPERBOX_OCR_BALANCED_DPI, &loaded));
    CHECK(loaded.length == 0 && loaded.items == NULL);
    char ocr_directory[sizeof(directory) + sizeof("/ocr")];
    const int written = snprintf(ocr_directory, sizeof(ocr_directory), "%s/ocr", directory);
    CHECK(written > 0 && (size_t)written < sizeof(ocr_directory));
    CHECK(rmdir(ocr_directory) == 0);
    CHECK(rmdir(directory) == 0);
    return 0;
}

#ifdef TEST_WORKER_BIN
static int verify_worker(void)
{
    paperbox_error error = { 0 };
    paperbox_client* client = paperbox_client_create(&error);
    CHECK(client != NULL);

    paperbox_launch_options launch = paperbox_launch_options_default();
    launch.binary.data = TEST_WORKER_BIN;
    launch.binary.length = sizeof(TEST_WORKER_BIN) - 1U;
    CHECK(paperbox_client_start_session(client, &launch, &error) == PAPERBOX_STATUS_OK);
    CHECK(paperbox_client_state(client) == PAPERBOX_STATE_READY);
    CHECK(paperbox_client_is_connected(client));

    paperbox_opened_document document = { 0 };
    CHECK(paperbox_client_open(client, TEST_PDF_PATH, NULL, &document, &error) == PAPERBOX_STATUS_OK);
    CHECK(document.pages.length > 0 && document.document_epoch != 0);
    CHECK(document.pages.items[0].geometry.width_points > 0 && document.pages.items[0].geometry.height_points > 0);
    CHECK(paperbox_client_document_epoch(client) == document.document_epoch);

    paperbox_page_render_request request = paperbox_page_render_request_default();
    request.page = 0;
    request.width = 128;
    request.height = 128;
    request.include_links = true;
    request.has_document_epoch = true;
    request.document_epoch = document.document_epoch;
    paperbox_render_job* job = paperbox_client_render_async(client, &request, &error);
    CHECK(job != NULL);
    CHECK(paperbox_render_job_wait_for(job, 10000));

    paperbox_rendered_page page = { 0 };
    CHECK(paperbox_render_job_take_result(job, &page, &error) == PAPERBOX_STATUS_OK);
    CHECK(page.frame != NULL && paperbox_frame_is_valid(page.frame));
    CHECK(paperbox_frame_width(page.frame) == 128 && paperbox_frame_height(page.frame) == 128);
    const int32_t stride = paperbox_frame_stride(page.frame);
    CHECK(stride >= 128 * 4);
    size_t pixel_length = 0;
    const uint8_t* pixels = paperbox_frame_pixels(page.frame, &pixel_length);
    CHECK(pixels != NULL && pixel_length >= (size_t)128 * (size_t)stride);

    paperbox_frame* clone = paperbox_frame_clone(page.frame);
    CHECK(clone != NULL && paperbox_frame_is_valid(clone));
    CHECK(paperbox_frame_width(clone) == 128 && paperbox_frame_height(clone) == 128);
    paperbox_rendered_page_clear(&page);
    CHECK(page.frame == NULL && page.links.links.items == NULL && page.document_epoch == 0);
    CHECK(paperbox_frame_is_valid(clone));
    paperbox_frame_destroy(clone);
    paperbox_render_job_destroy(job);

    paperbox_opened_document_clear(&document);
    CHECK(document.pages.items == NULL && document.document_epoch == 0);
    CHECK(paperbox_client_close(client));
    paperbox_client_stop(client);
    CHECK(paperbox_client_state(client) == PAPERBOX_STATE_STOPPED && !paperbox_client_is_connected(client));
    paperbox_client_destroy(client);
    return 0;
}
#endif

int main(void)
{
    CHECK(verify_defaults() == 0);
    CHECK(verify_model_helpers() == 0);
    CHECK(verify_client_contract() == 0);
    CHECK(verify_cache() == 0);
#ifdef TEST_WORKER_BIN
    CHECK(verify_worker() == 0);
#endif
    return 0;
}
