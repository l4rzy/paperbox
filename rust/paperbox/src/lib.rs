// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

//! Safe Rust bindings layered on the Paperbox C API.

mod client;
mod convert;
mod error;
pub mod ffi;
mod helpers;
mod model;
mod render;

pub use client::Client;
pub use error::{Error, Result, Status};
pub use helpers::*;
pub use model::*;
pub use render::{Frame, RenderJob, RenderedPage};
