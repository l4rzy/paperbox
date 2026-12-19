// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

use crate::ffi;
use std::fmt;

/// Result of a Paperbox operation.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(i32)]
pub enum Status {
    Ok = 0,
    InvalidRequest = 1,
    NotOpen = 2,
    PermissionDenied = 3,
    NotFound = 4,
    ResourceLimit = 5,
    Cancelled = 6,
    Unavailable = 7,
    Internal = 8,
    PasswordRequired = 9,
    Io = 10,
    StaleDocument = 11,
}

impl Status {
    pub(crate) const fn from_raw(raw: ffi::paperbox_status) -> Self {
        match raw {
            ffi::PAPERBOX_STATUS_OK => Self::Ok,
            ffi::PAPERBOX_STATUS_INVALID_REQUEST => Self::InvalidRequest,
            ffi::PAPERBOX_STATUS_NOT_OPEN => Self::NotOpen,
            ffi::PAPERBOX_STATUS_PERMISSION_DENIED => Self::PermissionDenied,
            ffi::PAPERBOX_STATUS_NOT_FOUND => Self::NotFound,
            ffi::PAPERBOX_STATUS_RESOURCE_LIMIT => Self::ResourceLimit,
            ffi::PAPERBOX_STATUS_CANCELLED => Self::Cancelled,
            ffi::PAPERBOX_STATUS_UNAVAILABLE => Self::Unavailable,
            ffi::PAPERBOX_STATUS_PASSWORD_REQUIRED => Self::PasswordRequired,
            ffi::PAPERBOX_STATUS_IO => Self::Io,
            ffi::PAPERBOX_STATUS_STALE_DOCUMENT => Self::StaleDocument,
            _ => Self::Internal,
        }
    }

    pub(crate) const fn from_raw_error(raw: ffi::paperbox_status) -> Self {
        match Self::from_raw(raw) {
            Self::Ok => Self::Internal,
            code => code,
        }
    }

    pub const fn as_raw(self) -> ffi::paperbox_status {
        self as ffi::paperbox_status
    }
}

/// Structured operation failure with a stable category and diagnostic message.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Error {
    pub code: Status,
    pub message: String,
}

impl Error {
    pub(crate) fn new(code: Status, message: impl Into<String>) -> Self {
        Self {
            code,
            message: message.into(),
        }
    }

    pub(crate) fn invalid_request(message: impl Into<String>) -> Self {
        Self::new(Status::InvalidRequest, message)
    }

    pub(crate) fn internal(message: impl Into<String>) -> Self {
        Self::new(Status::Internal, message)
    }
}

impl fmt::Display for Error {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        if self.message.is_empty() {
            write!(formatter, "Paperbox operation failed: {:?}", self.code)
        } else {
            write!(formatter, "{:?}: {}", self.code, self.message)
        }
    }
}

impl std::error::Error for Error {}

/// Alias for results returned by the Paperbox Rust API.
pub type Result<T> = std::result::Result<T, Error>;
