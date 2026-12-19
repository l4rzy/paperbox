// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

use crate::convert::{
    RawArena, RawOut, check_status, copy_raw_string, cstring, error_from_raw,
    from_raw_document_metadata, from_raw_embedded_file_list, from_raw_event_list,
    from_raw_font_list, from_raw_form_update_response, from_raw_layers_response,
    from_raw_ocr_result, from_raw_opened_document, from_raw_outline_nodes,
    from_raw_output_format_list, from_raw_resolved_link, from_raw_sandbox_status,
    from_raw_sign_response, from_raw_text_box_list, new_error, path_cstring, raw_byte_str,
    raw_bytes, raw_page_render_request, raw_set_layer_request, take_optional_output, take_output,
    take_plain,
};
use crate::error::{Result, Status};
use crate::ffi;
use crate::model::*;
use crate::render::RenderJob;
use std::ffi::c_void;
use std::panic::{AssertUnwindSafe, catch_unwind};
use std::path::Path;
use std::ptr;
use std::sync::{Mutex, MutexGuard, PoisonError};

struct WakeupBridge {
    callback: Box<dyn Fn() + Send + Sync>,
}

unsafe extern "C" fn wakeup_trampoline(user_data: *mut c_void) {
    if user_data.is_null() {
        return;
    }
    // SAFETY: the client keeps this bridge alive until the C API has finished
    // clearing or replacing the registered callback.
    let bridge = unsafe { &*user_data.cast::<WakeupBridge>() };
    let _ = catch_unwind(AssertUnwindSafe(|| (bridge.callback)()));
}

struct SigningBuffers {
    details: Vec<u8>,
    cms: Vec<u8>,
}

struct SigningState<F> {
    provider: F,
    retained: Mutex<Vec<SigningBuffers>>,
}

unsafe extern "C" fn signing_trampoline<F>(
    user_data: *mut c_void,
    input: *const ffi::paperbox_signing_input,
    out: *mut ffi::paperbox_cms_result,
) where
    F: Fn(SigningInput) -> CmsResult + Send + Sync,
{
    if user_data.is_null() || out.is_null() {
        return;
    }
    // SAFETY: sign_to_file keeps this state alive until the synchronous C call returns.
    let state = unsafe { &*user_data.cast::<SigningState<F>>() };
    let signing_input = if input.is_null() {
        SigningInput::default()
    } else {
        // SAFETY: the C API supplies a valid input for the duration of the callback.
        let raw = unsafe { &*input };
        let mut digest = [0u8; 32];
        digest.copy_from_slice(&raw.digest);
        SigningInput {
            certificate_nickname: copy_raw_string(raw.certificate_nickname),
            digest,
        }
    };

    let Ok(CmsResult {
        result,
        details,
        cms,
    }) = catch_unwind(AssertUnwindSafe(|| (state.provider)(signing_input)))
    else {
        let message = b"signing provider panicked";
        let output = ffi::paperbox_cms_result {
            result: ffi::PAPERBOX_SIGNING_RESULT_GENERIC_ERROR,
            details: ffi::paperbox_string {
                data: message.as_ptr().cast(),
                length: message.len(),
            },
            cms: ffi::paperbox_bytes {
                data: ptr::null(),
                length: 0,
            },
        };
        // SAFETY: out was checked for null and C owns the output slot.
        unsafe { *out = output };
        return;
    };

    let buffers = SigningBuffers {
        details: details.into_bytes(),
        cms,
    };
    let output = ffi::paperbox_cms_result {
        result: result.as_raw(),
        details: raw_byte_str(&buffers.details),
        cms: raw_bytes(&buffers.cms),
    };
    state
        .retained
        .lock()
        .unwrap_or_else(PoisonError::into_inner)
        .push(buffers);
    // SAFETY: out was checked for null and the callback owns the output slot.
    unsafe { *out = output };
}

/// Thread-safe client for one worker session and one open document at a time.
///
/// Callback and provider closures must not reenter this client. Dropping a
/// client synchronously clears its wakeup before destroying the native client.
pub struct Client {
    raw: *mut ffi::paperbox_client,
    wakeup: Mutex<Option<Box<WakeupBridge>>>,
}

// SAFETY: the native WorkerClient methods are thread-safe, and unique ownership
// of the raw client is held by this value. The wakeup bridge is mutex-protected.
unsafe impl Send for Client {}
unsafe impl Sync for Client {}

impl Client {
    /// Creates a stopped client without starting a worker session.
    pub fn new() -> Result<Self> {
        let mut error = new_error();
        // SAFETY: error is a valid output slot and the returned pointer is owned on success.
        let raw = unsafe { ffi::paperbox_client_create(&mut error.value) };
        if raw.is_null() {
            return Err(error_from_raw(&error.value, Status::Internal));
        }
        Ok(Self {
            raw,
            wakeup: Mutex::new(None),
        })
    }

    fn lock_wakeup(&self) -> MutexGuard<'_, Option<Box<WakeupBridge>>> {
        self.wakeup.lock().unwrap_or_else(PoisonError::into_inner)
    }

    /// Starts a fresh session and waits for the worker handshake.
    pub fn start_session(&self, options: &LaunchOptions) -> Result<()> {
        let mut arena = RawArena::default();
        let raw_options = arena.launch_options(options);
        crate::convert::call_status(|error| unsafe {
            ffi::paperbox_client_start_session(self.raw, &raw_options, error)
        })
    }

    /// Stops the worker, disables automatic recovery, and clears queued events.
    pub fn stop(&self) {
        // SAFETY: raw is a valid client owned by this value.
        unsafe { ffi::paperbox_client_stop(self.raw) }
    }

    /// Tests whether the transport is connected, including during session recovery.
    pub fn is_connected(&self) -> bool {
        // SAFETY: raw is a valid client owned by this value.
        unsafe { ffi::paperbox_client_is_connected(self.raw) }
    }

    /// Resident worker memory in bytes, when the process status is readable.
    pub fn worker_memory_bytes(&self) -> Option<u64> {
        let mut bytes = 0;
        // SAFETY: bytes is a valid output slot and raw is a valid client.
        let available = unsafe { ffi::paperbox_client_worker_memory_bytes(self.raw, &mut bytes) };
        available.then_some(bytes)
    }

    /// Current worker-session lifecycle state.
    pub fn state(&self) -> State {
        // SAFETY: raw is a valid client owned by this value.
        State::from_raw(unsafe { ffi::paperbox_client_state(self.raw) })
    }

    /// Number of successful automatic restarts during this client's lifetime.
    pub fn restart_count(&self) -> u64 {
        // SAFETY: raw is a valid client owned by this value.
        unsafe { ffi::paperbox_client_restart_count(self.raw) }
    }

    /// Document epoch used to validate queued link and render results.
    pub fn document_epoch(&self) -> u64 {
        // SAFETY: raw is a valid client owned by this value.
        unsafe { ffi::paperbox_client_document_epoch(self.raw) }
    }

    /// Sandbox facts reported by the current worker's handshake.
    pub fn sandbox_status(&self) -> Result<SandboxStatus> {
        take_output(
            ffi::paperbox_sandbox_status_clear,
            |out, error| unsafe { ffi::paperbox_client_sandbox_status(self.raw, out, error) },
            from_raw_sandbox_status,
        )
    }

    /// Document-engine version reported by the connected worker.
    pub fn engine_version(&self) -> Result<String> {
        take_output(
            ffi::paperbox_string_clear,
            |out, error| unsafe { ffi::paperbox_client_engine_version(self.raw, out, error) },
            |raw| copy_raw_string(*raw),
        )
    }

    /// Whether the worker uses a system MuPDF build instead of the bundled build.
    pub fn uses_system_mupdf(&self) -> bool {
        // SAFETY: raw is a valid client owned by this value.
        unsafe { ffi::paperbox_client_uses_system_mupdf(self.raw) }
    }

    /// Marks recovery complete after the caller has restored the document state.
    pub fn commit_session_ready(&self) {
        // SAFETY: raw is a valid client owned by this value.
        unsafe { ffi::paperbox_client_commit_session_ready(self.raw) }
    }

    /// Marks recovery as failed when the caller cannot restore the document state.
    pub fn commit_session_failed(&self) {
        // SAFETY: raw is a valid client owned by this value.
        unsafe { ffi::paperbox_client_commit_session_failed(self.raw) }
    }

    /// Registers a short wakeup invoked on the I/O thread when events become available.
    ///
    /// Replacing an existing wakeup waits for any active invocation to finish.
    pub fn set_event_wakeup<F>(&self, wakeup: F) -> Result<()>
    where
        F: Fn() + Send + Sync + 'static,
    {
        let new_bridge = Box::new(WakeupBridge {
            callback: Box::new(wakeup),
        });
        self.replace_event_wakeup(Some(new_bridge))
    }

    /// Removes the registered event wakeup and waits for an active invocation.
    pub fn clear_event_wakeup(&self) -> Result<()> {
        self.replace_event_wakeup(None)
    }

    fn replace_event_wakeup(&self, new_bridge: Option<Box<WakeupBridge>>) -> Result<()> {
        let mut slot = self.lock_wakeup();
        let (callback, user_data) = match new_bridge.as_deref() {
            Some(bridge) => (
                Some(wakeup_trampoline as unsafe extern "C" fn(*mut c_void)),
                ptr::from_ref(bridge).cast_mut().cast::<c_void>(),
            ),
            None => (None, ptr::null_mut()),
        };
        let mut error = new_error();
        // SAFETY: new_bridge stays alive through the call, including invocations
        // that begin before the native client publishes the replacement, and the
        // slot keeps the previous bridge until the native client synchronizes.
        let status = unsafe {
            ffi::paperbox_client_set_event_wakeup(self.raw, callback, user_data, &mut error.value)
        };
        check_status(status, &error.value)?;
        let old = std::mem::replace(&mut *slot, new_bridge);
        drop(slot);
        drop(old);
        Ok(())
    }

    /// Removes and returns all queued events in delivery order.
    pub fn take_events(&self) -> Result<Vec<Event>> {
        take_output(
            ffi::paperbox_event_list_clear,
            |out, error| unsafe { ffi::paperbox_client_take_events(self.raw, out, error) },
            from_raw_event_list,
        )
    }

    /// Opens a document and returns the initial page snapshots and epoch.
    pub fn open(&self, path: &Path, options: &OpenOptions) -> Result<OpenedDocument> {
        let path = path_cstring(path, "path")?;
        let mut arena = RawArena::default();
        let raw_options = arena.open_options(options);
        take_output(
            ffi::paperbox_opened_document_clear,
            |out, error| unsafe {
                ffi::paperbox_client_open(self.raw, path.as_ptr(), &raw_options, out, error)
            },
            from_raw_opened_document,
        )
    }

    /// Opens a document from borrowed bytes.
    pub fn open_data(&self, data: &[u8], options: &OpenOptions) -> Result<OpenedDocument> {
        let mut arena = RawArena::default();
        let raw_options = arena.open_options(options);
        let pointer = if data.is_empty() {
            ptr::null()
        } else {
            data.as_ptr()
        };
        take_output(
            ffi::paperbox_opened_document_clear,
            |out, error| unsafe {
                ffi::paperbox_client_open_data(
                    self.raw,
                    pointer,
                    data.len(),
                    &raw_options,
                    out,
                    error,
                )
            },
            from_raw_opened_document,
        )
    }

    /// Closes the document and discards any pending background export output.
    pub fn close(&self) -> bool {
        // SAFETY: raw is a valid client owned by this value.
        unsafe { ffi::paperbox_client_close(self.raw) }
    }

    /// Resolves an external URI or an internal destination from the active document.
    pub fn resolve_link(&self, uri: &str) -> Result<ResolvedLink> {
        let uri = cstring(uri, "uri")?;
        take_output(
            ffi::paperbox_resolved_link_clear,
            |out, error| unsafe {
                ffi::paperbox_client_resolve_link(self.raw, uri.as_ptr(), out, error)
            },
            from_raw_resolved_link,
        )
    }

    /// Returns UTF-8 text boxes in device pixels at the requested DPI.
    pub fn extract_page_text(
        &self,
        page: i32,
        dpi_x: f64,
        dpi_y: f64,
        skip_annots: bool,
    ) -> Result<Vec<TextBox>> {
        take_output(
            ffi::paperbox_text_box_list_clear,
            |out, error| unsafe {
                ffi::paperbox_client_extract_page_text(
                    self.raw,
                    page,
                    dpi_x,
                    dpi_y,
                    skip_annots,
                    out,
                    error,
                )
            },
            from_raw_text_box_list,
        )
    }

    /// Queues OCR on the retained source and returns the job ID if accepted.
    pub fn submit_ocr_page(&self, page: i32, language: &str, dpi: i32) -> Result<u64> {
        let language = cstring(language, "language")?;
        take_plain(
            |out, error| unsafe {
                ffi::paperbox_client_submit_ocr_page(
                    self.raw,
                    page,
                    language.as_ptr(),
                    dpi,
                    out,
                    error,
                )
            },
            |job_id| job_id,
        )
    }

    /// Consumes a completed OCR job reported by [`Event::OcrDone`].
    pub fn take_ocr_result(&self, job_id: u64) -> Result<OcrResult> {
        take_output(
            ffi::paperbox_ocr_result_clear,
            |out, error| unsafe {
                ffi::paperbox_client_take_ocr_result(self.raw, job_id, out, error)
            },
            from_raw_ocr_result,
        )
    }

    /// Cancels queued and active OCR jobs; returns true when the request was accepted.
    pub fn cancel_ocr_jobs(&self) -> bool {
        // SAFETY: raw is a valid client owned by this value.
        unsafe { ffi::paperbox_client_cancel_ocr_jobs(self.raw) }
    }

    /// Returns fonts for one page, or across the document when `page` is negative.
    pub fn fonts(&self, page: i32) -> Result<Vec<Font>> {
        take_output(
            ffi::paperbox_font_list_clear,
            |out, error| unsafe { ffi::paperbox_client_fonts(self.raw, page, out, error) },
            from_raw_font_list,
        )
    }

    /// Returns embedded attachments, or `None` when the query fails.
    pub fn embedded_files(&self) -> Result<Option<Vec<EmbeddedFile>>> {
        take_optional_output(
            ffi::paperbox_embedded_file_list_clear,
            |present, out, error| unsafe {
                ffi::paperbox_client_embedded_files(self.raw, present, out, error)
            },
            from_raw_embedded_file_list,
        )
    }

    /// Extracts the document outline, optionally using a generated fallback.
    pub fn synopsis(&self, allow_heuristic: bool) -> Result<Option<Synopsis>> {
        let mut output = RawOut::new(ffi::paperbox_outline_node_list_clear);
        let mut present = false;
        let mut generated = false;
        let mut error = new_error();
        // SAFETY: all output slots are valid for the duration of the call.
        let status = unsafe {
            ffi::paperbox_client_synopsis(
                self.raw,
                allow_heuristic,
                &mut present,
                &mut generated,
                &mut output.value,
                &mut error.value,
            )
        };
        check_status(status, &error.value)?;
        if !present {
            return Ok(None);
        }
        Ok(Some(Synopsis {
            nodes: from_raw_outline_nodes(&output.value),
            generated,
        }))
    }

    /// Returns the PDF optional-content tree, or `None` when it is unavailable.
    pub fn layers(&self) -> Result<Option<LayersResponse>> {
        take_optional_output(
            ffi::paperbox_layers_response_clear,
            |present, out, error| unsafe {
                ffi::paperbox_client_layers(self.raw, present, out, error)
            },
            from_raw_layers_response,
        )
    }

    /// Applies a layer selection and returns the updated tree.
    pub fn set_layer(&self, request: &SetLayerRequest) -> Result<Option<LayersResponse>> {
        let raw_request = raw_set_layer_request(request);
        take_optional_output(
            ffi::paperbox_layers_response_clear,
            |present, out, error| unsafe {
                ffi::paperbox_client_set_layer(self.raw, &raw_request, present, out, error)
            },
            from_raw_layers_response,
        )
    }

    /// Queries document metadata; an empty key list requests all available metadata.
    pub fn get_document_info(&self, keys: &[String]) -> Result<DocumentMetadata> {
        let mut arena = RawArena::default();
        let raw_keys = arena.string_list(keys);
        take_output(
            ffi::paperbox_document_metadata_clear,
            |out, error| unsafe {
                ffi::paperbox_client_get_document_info(
                    self.raw,
                    raw_keys.items,
                    raw_keys.length,
                    out,
                    error,
                )
            },
            from_raw_document_metadata,
        )
    }

    /// Adds an editable annotation and returns its session-local handle.
    pub fn add_annotation(
        &self,
        page: i32,
        annotation: &Annotation,
    ) -> Result<Option<AnnotationHandle>> {
        let mut arena = RawArena::default();
        let raw_annotation = arena.annotation(annotation);
        take_optional_output(
            ffi::paperbox_annotation_handle_clear,
            |present, out, error| unsafe {
                ffi::paperbox_client_add_annotation(
                    self.raw,
                    page,
                    &raw_annotation,
                    present,
                    out,
                    error,
                )
            },
            |raw| AnnotationHandle {
                value: copy_raw_string(raw.value),
            },
        )
    }

    /// Replaces an annotation by handle; `appearance` requests an appearance update.
    pub fn modify_annotation(
        &self,
        page: i32,
        handle: &str,
        annotation: &Annotation,
        appearance: bool,
    ) -> bool {
        let Ok(handle) = cstring(handle, "handle") else {
            return false;
        };
        let mut arena = RawArena::default();
        let raw_annotation = arena.annotation(annotation);
        // SAFETY: all pointers remain valid for the duration of the call.
        unsafe {
            ffi::paperbox_client_modify_annotation(
                self.raw,
                page,
                handle.as_ptr(),
                &raw_annotation,
                appearance,
            )
        }
    }

    /// Removes an annotation by handle.
    pub fn remove_annotation(&self, page: i32, handle: &str) -> bool {
        let Ok(handle) = cstring(handle, "handle") else {
            return false;
        };
        // SAFETY: all pointers remain valid for the duration of the call.
        unsafe { ffi::paperbox_client_remove_annotation(self.raw, page, handle.as_ptr()) }
    }

    /// Queries export profiles advertised for the current document.
    pub fn query_output_formats(&self) -> Result<Vec<OutputFormatInfo>> {
        take_output(
            ffi::paperbox_output_format_list_clear,
            |out, error| unsafe { ffi::paperbox_client_query_output_formats(self.raw, out, error) },
            from_raw_output_format_list,
        )
    }

    /// Runs an export synchronously and publishes the destination only on success.
    pub fn export_to_file(&self, target: &Path, options: &ExportOptions) -> Result<()> {
        let target = path_cstring(target, "target")?;
        let mut arena = RawArena::default();
        let raw_options = arena.export_options(options);
        let mut error = new_error();
        // SAFETY: all pointers remain valid for the duration of the call.
        let status = unsafe {
            ffi::paperbox_client_export_to_file(
                self.raw,
                target.as_ptr(),
                &raw_options,
                &mut error.value,
            )
        };
        check_status(status, &error.value)
    }

    /// Starts an original-source export and returns its job ID.
    pub fn submit_export(&self, target: &Path, options: &ExportOptions) -> Result<u64> {
        let target = path_cstring(target, "target")?;
        let mut arena = RawArena::default();
        let raw_options = arena.export_options(options);
        take_plain(
            |out, error| unsafe {
                ffi::paperbox_client_submit_export(
                    self.raw,
                    target.as_ptr(),
                    &raw_options,
                    out,
                    error,
                )
            },
            |job_id| job_id,
        )
    }

    /// Runs the signing exchange and publishes the signed copy only on success.
    ///
    /// The provider runs synchronously without client locks and must not reenter
    /// the client. Panics are converted into a generic signing failure.
    pub fn sign_to_file<F>(
        &self,
        options: &SignOptions,
        provider: F,
        target: &Path,
    ) -> Result<SignResponse>
    where
        F: Fn(SigningInput) -> CmsResult + Send + Sync,
    {
        let target = path_cstring(target, "target")?;
        let mut arena = RawArena::default();
        let raw_options = arena.sign_options(options);
        let state = SigningState {
            provider,
            retained: Mutex::new(Vec::new()),
        };
        let user_data = ptr::from_ref(&state).cast_mut().cast::<c_void>();
        take_output(
            ffi::paperbox_sign_response_clear,
            |out, error| unsafe {
                ffi::paperbox_client_sign_to_file(
                    self.raw,
                    &raw_options,
                    Some(signing_trampoline::<F>),
                    user_data,
                    target.as_ptr(),
                    out,
                    error,
                )
            },
            from_raw_sign_response,
        )
    }

    /// Updates a form field and returns affected fields and pages.
    pub fn update_form(&self, request: &FormUpdateRequest) -> Result<Option<FormUpdateResponse>> {
        let mut arena = RawArena::default();
        let raw_request = arena.form_update_request(request);
        take_optional_output(
            ffi::paperbox_form_update_response_clear,
            |present, out, error| unsafe {
                ffi::paperbox_client_update_form(self.raw, &raw_request, present, out, error)
            },
            from_raw_form_update_response,
        )
    }

    /// Resets a form field and returns affected fields and pages.
    pub fn reset_form(&self, request: &FormResetRequest) -> Result<Option<FormUpdateResponse>> {
        let mut arena = RawArena::default();
        let raw_request = arena.form_reset_request(request);
        take_optional_output(
            ffi::paperbox_form_update_response_clear,
            |present, out, error| unsafe {
                ffi::paperbox_client_reset_form(self.raw, &raw_request, present, out, error)
            },
            from_raw_form_update_response,
        )
    }

    /// Activates a JavaScript push button and returns affected fields and pages.
    pub fn click_form_button(
        &self,
        request: &FormButtonClickRequest,
    ) -> Result<Option<FormUpdateResponse>> {
        let mut arena = RawArena::default();
        let raw_request = arena.form_button_click_request(request);
        take_optional_output(
            ffi::paperbox_form_update_response_clear,
            |present, out, error| unsafe {
                ffi::paperbox_client_click_form_button(self.raw, &raw_request, present, out, error)
            },
            from_raw_form_update_response,
        )
    }

    /// Applies rendering and layout settings to the connected worker.
    pub fn apply_settings(&self, settings: &DocumentSettings) -> Result<()> {
        let mut arena = RawArena::default();
        let raw_settings = arena.document_settings(settings);
        let mut error = new_error();
        // SAFETY: all pointers remain valid for the duration of the call.
        let status = unsafe {
            ffi::paperbox_client_apply_settings(self.raw, &raw_settings, &mut error.value)
        };
        check_status(status, &error.value)
    }

    /// Submits a render job whose result is consumed with [`RenderJob::take_result`].
    pub fn render_async(&self, request: &PageRenderRequest) -> Result<RenderJob> {
        let raw_request = raw_page_render_request(request);
        let mut error = new_error();
        // SAFETY: all pointers remain valid for the duration of the call.
        let job =
            unsafe { ffi::paperbox_client_render_async(self.raw, &raw_request, &mut error.value) };
        if job.is_null() {
            return Err(error_from_raw(&error.value, Status::Internal));
        }
        Ok(RenderJob::from_raw(job))
    }
}

impl Drop for Client {
    fn drop(&mut self) {
        let mut error = new_error();
        // SAFETY: raw is valid until destroyed below. Clearing first synchronizes
        // with active wakeup invocations before the bridge allocation is dropped.
        let _ = unsafe {
            ffi::paperbox_client_set_event_wakeup(self.raw, None, ptr::null_mut(), &mut error.value)
        };
        let old = self.lock_wakeup().take();
        drop(old);
        // SAFETY: raw is exclusively owned and all wakeup callbacks have completed.
        unsafe { ffi::paperbox_client_destroy(self.raw) };
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::convert::{copy_raw_bytes, copy_raw_string, raw_str, zeroed};

    fn invoke_signing<F>(
        state: &SigningState<F>,
        input: &ffi::paperbox_signing_input,
        output: &mut ffi::paperbox_cms_result,
    ) where
        F: Fn(SigningInput) -> CmsResult + Send + Sync,
    {
        let user_data = ptr::from_ref(state).cast_mut().cast::<c_void>();
        // SAFETY: state and output outlive the trampoline call.
        unsafe { signing_trampoline::<F>(user_data, input, output) };
    }

    #[test]
    fn signing_trampoline_preserves_callback_buffers() {
        let state = SigningState {
            provider: |input: SigningInput| CmsResult {
                result: SigningResult::Success,
                details: format!("certificate={}", input.certificate_nickname),
                cms: vec![0x30, 0x82, 0x01],
            },
            retained: Mutex::new(Vec::new()),
        };
        let nickname = raw_str("signer");
        let input = ffi::paperbox_signing_input {
            certificate_nickname: nickname,
            digest: [7; 32],
        };
        let mut output = zeroed::<ffi::paperbox_cms_result>();

        invoke_signing(&state, &input, &mut output);

        assert_eq!(output.result, ffi::PAPERBOX_SIGNING_RESULT_SUCCESS);
        assert_eq!(copy_raw_string(output.details), "certificate=signer");
        assert_eq!(copy_raw_bytes(output.cms), vec![0x30, 0x82, 0x01]);
        assert_eq!(state.retained.lock().unwrap().len(), 1);
    }

    #[test]
    fn signing_trampoline_converts_panics_to_generic_failure() {
        let state = SigningState {
            provider: |_| -> CmsResult { panic!("signer panicked") },
            retained: Mutex::new(Vec::new()),
        };
        let input = ffi::paperbox_signing_input {
            certificate_nickname: raw_str("signer"),
            digest: [0; 32],
        };
        let mut output = zeroed::<ffi::paperbox_cms_result>();

        invoke_signing(&state, &input, &mut output);

        assert_eq!(output.result, ffi::PAPERBOX_SIGNING_RESULT_GENERIC_ERROR);
        assert_eq!(copy_raw_string(output.details), "signing provider panicked");
        assert!(copy_raw_bytes(output.cms).is_empty());
    }

    #[test]
    fn callbacks_contain_panics() {
        let bridge = WakeupBridge {
            callback: Box::new(|| panic!("wakeup panicked")),
        };
        let user_data = ptr::from_ref(&bridge).cast_mut().cast::<c_void>();
        // SAFETY: bridge outlives the trampoline call.
        unsafe { wakeup_trampoline(user_data) };
    }
}
