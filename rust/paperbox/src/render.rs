// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

use crate::convert::{self, RawOut, check_status, new_error};
use crate::error::{Error, Result};
use crate::ffi;
use crate::model::RenderLinks;
use std::fmt;
use std::ptr;
use std::slice;
use std::time::Duration;

/// Shared RGBA8888 pixel storage retained by a render result.
///
/// A frame keeps its mapping alive independently of the client or frame store
/// that produced it. Pixels remain readable after the originating client is
/// destroyed.
pub struct Frame {
    raw: *mut ffi::paperbox_frame,
}

impl Frame {
    pub(crate) fn from_raw(raw: *mut ffi::paperbox_frame) -> Self {
        Self { raw }
    }

    /// True when the frame contains pixel storage.
    pub fn is_valid(&self) -> bool {
        unsafe { ffi::paperbox_frame_is_valid(self.raw) }
    }

    /// Frame width in pixels. An invalid frame reports zero.
    pub fn width(&self) -> i32 {
        unsafe { ffi::paperbox_frame_width(self.raw) }
    }

    /// Frame height in pixels. An invalid frame reports zero.
    pub fn height(&self) -> i32 {
        unsafe { ffi::paperbox_frame_height(self.raw) }
    }

    /// Number of bytes between row starts, including padding.
    pub fn stride(&self) -> i32 {
        unsafe { ffi::paperbox_frame_stride(self.raw) }
    }

    /// Borrows the frame's RGBA8888 pixels for as long as this frame lives.
    pub fn pixels(&self) -> &[u8] {
        let mut length = 0usize;
        let pointer = unsafe { ffi::paperbox_frame_pixels(self.raw, &mut length) };
        if pointer.is_null() || length == 0 {
            &[]
        } else {
            // SAFETY: the C API guarantees the mapping remains valid for the lifetime of the frame.
            unsafe { slice::from_raw_parts(pointer, length) }
        }
    }

    /// Copies the underlying mapping and lease so the clone can outlive this frame.
    pub fn try_clone(&self) -> Result<Self> {
        if self.raw.is_null() {
            return Ok(Self {
                raw: ptr::null_mut(),
            });
        }
        let clone = unsafe { ffi::paperbox_frame_clone(self.raw) };
        if clone.is_null() {
            Err(Error::internal("could not clone rendered frame"))
        } else {
            Ok(Self { raw: clone })
        }
    }
}

impl Drop for Frame {
    fn drop(&mut self) {
        // SAFETY: raw is either null or owned by this frame.
        unsafe { ffi::paperbox_frame_destroy(self.raw) }
    }
}

impl fmt::Debug for Frame {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_struct("Frame")
            .field("valid", &self.is_valid())
            .field("width", &self.width())
            .field("height", &self.height())
            .field("stride", &self.stride())
            .finish()
    }
}

// SAFETY: the C++ frame is read-only after publication and its copy operation
// synchronizes the shared mapping lease.
unsafe impl Send for Frame {}
unsafe impl Sync for Frame {}

/// Completed render output and the document epoch used by the worker.
#[derive(Debug)]
pub struct RenderedPage {
    pub frame: Frame,
    pub links: RenderLinks,
    pub document_epoch: u64,
}

/// Move-only handle to an asynchronous render submission.
///
/// Dropping the handle lets the submission continue while the host drains the
/// exchange. Call [`RenderJob::take_result`] once to consume the result.
pub struct RenderJob {
    raw: *mut ffi::paperbox_render_job,
}

impl RenderJob {
    pub(crate) fn from_raw(raw: *mut ffi::paperbox_render_job) -> Self {
        Self { raw }
    }

    /// Waits until the result is ready or cancellation has been requested.
    pub fn wait_for(&self, timeout: Duration) -> bool {
        let milliseconds = i64::try_from(timeout.as_millis()).unwrap_or(i64::MAX);
        unsafe { ffi::paperbox_render_job_wait_for(self.raw, milliseconds) }
    }

    /// Waits for and consumes the result, returning the frame and epoch or an error.
    pub fn take_result(&mut self) -> Result<RenderedPage> {
        let mut output = RawOut::new(ffi::paperbox_rendered_page_clear);
        let mut error = new_error();
        let status = unsafe {
            ffi::paperbox_render_job_take_result(self.raw, &mut output.value, &mut error.value)
        };
        check_status(status, &error.value)?;

        // The rendered page owns its frame until we transfer that ownership into Frame.
        let frame = Frame::from_raw(output.value.frame);
        output.value.frame = ptr::null_mut();
        let links = convert::from_raw_render_links(&output.value.links);
        let document_epoch = output.value.document_epoch;
        Ok(RenderedPage {
            frame,
            links,
            document_epoch,
        })
    }

    /// Requests cancellation and wakes callers waiting on the job.
    pub fn cancel(&self) {
        unsafe { ffi::paperbox_render_job_cancel(self.raw) }
    }
}

impl Drop for RenderJob {
    fn drop(&mut self) {
        // SAFETY: raw is an owned C render job handle.
        unsafe { ffi::paperbox_render_job_destroy(self.raw) }
    }
}

// SAFETY: the C++ RenderJob is a handle to shared cancellation and result state.
unsafe impl Send for RenderJob {}
