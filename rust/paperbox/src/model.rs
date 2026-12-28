// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

use crate::error::Status;
use crate::ffi;
use std::collections::BTreeMap;
use std::path::PathBuf;

pub const MAX_SHARED_FRAME_BYTES: usize = 128 * 1024 * 1024;
pub const MAX_TILED_RENDER_DIMENSION: i32 = 65534;
pub const MAX_DOCUMENT_ANTIALIASING: i32 = 8;
pub const MAX_DOCUMENT_IMAGE_QUALITY: i32 = 2;
pub const MIN_DOCUMENT_MEMORY_CACHE_BYTES: i64 = 32 * 1024 * 1024;
pub const MAX_DOCUMENT_MEMORY_CACHE_BYTES: i64 = 256 * 1024 * 1024;
pub const MAX_SIGNATURE_EMBLEM_DIMENSION: u32 = 1024;
pub const MIN_EPUB_FONT_SIZE: i32 = 10;
pub const MAX_EPUB_FONT_SIZE: i32 = 20;
pub const MAX_EPUB_CUSTOM_CSS_CHARACTERS: usize = 1000;
pub const MAX_ANNOTATIONS_PER_PAGE: usize = 2048;
pub const MAX_ANNOTATIONS_PER_DOCUMENT: usize = 32768;
pub const MAX_ANNOTATION_POINTS: usize = 4096;
pub const MAX_ANNOTATION_QUADS: usize = 4096;
pub const MAX_ANNOTATION_INK_PATHS: usize = 1024;
pub const MAX_ANNOTATION_CALLOUT_POINTS: usize = 3;
pub const MAX_ANNOTATION_INK_POINTS: usize = 32768;
pub const MAX_STAMP_IMAGE_BYTES: usize = 4 * 1024 * 1024;
pub const MAX_STAMP_IMAGE_DIMENSION: u32 = 1024;

pub const OCR_FAST_DPI: i32 = 150;
pub const OCR_BALANCED_DPI: i32 = 225;
pub const OCR_ACCURACY_DPI: i32 = 300;

pub const IDLE_TRIM_OFF: i32 = 0;
pub const IDLE_TRIM_CONSERVATIVE: i32 = 1;
pub const IDLE_TRIM_BALANCED: i32 = 2;
pub const IDLE_TRIM_AGGRESSIVE: i32 = 3;

pub const THEME_DEFAULT_BACKGROUND: u32 = 0xFF_FFFF;
pub const THEME_TWILIGHT_BACKGROUND: u32 = 0xD0_CAB8;
pub const THEME_TWILIGHT_FOREGROUND: u32 = 0x00_0000;
pub const THEME_DUSK_BACKGROUND: u32 = 0x30_3134;
pub const THEME_DARK_BACKGROUND: u32 = 0x20_2124;
pub const THEME_DARK_FOREGROUND: u32 = 0xDA_DCE0;

pub const VIEWPORT_COORDINATE_X: u8 = 1 << 0;
pub const VIEWPORT_COORDINATE_Y: u8 = 1 << 1;

/// Worker-session lifecycle state.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum State {
    Stopped = 0,
    Ready = 1,
    Recovering = 2,
    #[default]
    Failed = 3,
}

impl State {
    pub(crate) const fn from_raw(raw: ffi::paperbox_state) -> Self {
        match raw {
            ffi::PAPERBOX_STATE_STOPPED => Self::Stopped,
            ffi::PAPERBOX_STATE_READY => Self::Ready,
            ffi::PAPERBOX_STATE_RECOVERING => Self::Recovering,
            _ => Self::Failed,
        }
    }
}

/// Document formats supported by the worker.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum DocumentType {
    #[default]
    Pdf = 0,
    Epub = 1,
    Mobi = 2,
    Kindle = 3,
    Xps = 4,
    Unknown = 255,
}

impl DocumentType {
    pub(crate) const fn from_raw(raw: ffi::paperbox_document_type) -> Self {
        match raw {
            ffi::PAPERBOX_DOCUMENT_TYPE_PDF => Self::Pdf,
            ffi::PAPERBOX_DOCUMENT_TYPE_EPUB => Self::Epub,
            ffi::PAPERBOX_DOCUMENT_TYPE_MOBI => Self::Mobi,
            ffi::PAPERBOX_DOCUMENT_TYPE_KINDLE => Self::Kindle,
            ffi::PAPERBOX_DOCUMENT_TYPE_XPS => Self::Xps,
            _ => Self::Unknown,
        }
    }

    pub(crate) const fn as_raw(self) -> ffi::paperbox_document_type {
        self as ffi::paperbox_document_type
    }
}

/// Outcome of an OCR request.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum OcrStatus {
    Success = 0,
    Cancelled = 1,
    #[default]
    Failed = 2,
    Unavailable = 3,
}

impl OcrStatus {
    pub(crate) const fn from_raw(raw: ffi::paperbox_ocr_status) -> Self {
        match raw {
            ffi::PAPERBOX_OCR_STATUS_SUCCESS => Self::Success,
            ffi::PAPERBOX_OCR_STATUS_CANCELLED => Self::Cancelled,
            ffi::PAPERBOX_OCR_STATUS_UNAVAILABLE => Self::Unavailable,
            _ => Self::Failed,
        }
    }
}

/// PDF annotation subtypes.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum AnnotationType {
    #[default]
    Text = 0,
    Link = 1,
    FreeText = 2,
    Line = 3,
    Square = 4,
    Circle = 5,
    Polygon = 6,
    PolyLine = 7,
    Highlight = 8,
    Underline = 9,
    Squiggly = 10,
    StrikeOut = 11,
    Redact = 12,
    Stamp = 13,
    Caret = 14,
    Ink = 15,
    Popup = 16,
    FileAttachment = 17,
    Sound = 18,
    Movie = 19,
    RichMedia = 20,
    Widget = 21,
    Screen = 22,
    PrinterMark = 23,
    TrapNet = 24,
    Watermark = 25,
    ThreeD = 26,
    Projection = 27,
    Unknown = -1,
}

impl AnnotationType {
    pub(crate) const fn from_raw(raw: ffi::paperbox_annotation_type) -> Self {
        match raw {
            ffi::PAPERBOX_ANNOTATION_TYPE_TEXT => Self::Text,
            ffi::PAPERBOX_ANNOTATION_TYPE_LINK => Self::Link,
            ffi::PAPERBOX_ANNOTATION_TYPE_FREE_TEXT => Self::FreeText,
            ffi::PAPERBOX_ANNOTATION_TYPE_LINE => Self::Line,
            ffi::PAPERBOX_ANNOTATION_TYPE_SQUARE => Self::Square,
            ffi::PAPERBOX_ANNOTATION_TYPE_CIRCLE => Self::Circle,
            ffi::PAPERBOX_ANNOTATION_TYPE_POLYGON => Self::Polygon,
            ffi::PAPERBOX_ANNOTATION_TYPE_POLY_LINE => Self::PolyLine,
            ffi::PAPERBOX_ANNOTATION_TYPE_HIGHLIGHT => Self::Highlight,
            ffi::PAPERBOX_ANNOTATION_TYPE_UNDERLINE => Self::Underline,
            ffi::PAPERBOX_ANNOTATION_TYPE_SQUIGGLY => Self::Squiggly,
            ffi::PAPERBOX_ANNOTATION_TYPE_STRIKE_OUT => Self::StrikeOut,
            ffi::PAPERBOX_ANNOTATION_TYPE_REDACT => Self::Redact,
            ffi::PAPERBOX_ANNOTATION_TYPE_STAMP => Self::Stamp,
            ffi::PAPERBOX_ANNOTATION_TYPE_CARET => Self::Caret,
            ffi::PAPERBOX_ANNOTATION_TYPE_INK => Self::Ink,
            ffi::PAPERBOX_ANNOTATION_TYPE_POPUP => Self::Popup,
            ffi::PAPERBOX_ANNOTATION_TYPE_FILE_ATTACHMENT => Self::FileAttachment,
            ffi::PAPERBOX_ANNOTATION_TYPE_SOUND => Self::Sound,
            ffi::PAPERBOX_ANNOTATION_TYPE_MOVIE => Self::Movie,
            ffi::PAPERBOX_ANNOTATION_TYPE_RICH_MEDIA => Self::RichMedia,
            ffi::PAPERBOX_ANNOTATION_TYPE_WIDGET => Self::Widget,
            ffi::PAPERBOX_ANNOTATION_TYPE_SCREEN => Self::Screen,
            ffi::PAPERBOX_ANNOTATION_TYPE_PRINTER_MARK => Self::PrinterMark,
            ffi::PAPERBOX_ANNOTATION_TYPE_TRAP_NET => Self::TrapNet,
            ffi::PAPERBOX_ANNOTATION_TYPE_WATERMARK => Self::Watermark,
            ffi::PAPERBOX_ANNOTATION_TYPE_THREE_D => Self::ThreeD,
            ffi::PAPERBOX_ANNOTATION_TYPE_PROJECTION => Self::Projection,
            _ => Self::Unknown,
        }
    }

    pub(crate) const fn as_raw(self) -> ffi::paperbox_annotation_type {
        self as ffi::paperbox_annotation_type
    }
}

/// Bit flags describing annotation visibility and editing constraints.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct AnnotationFlags(pub i32);

impl AnnotationFlags {
    pub const NONE: Self = Self(0);
    pub const INVISIBLE: Self = Self(1 << 0);
    pub const HIDDEN: Self = Self(1 << 1);
    pub const PRINT: Self = Self(1 << 2);
    pub const NO_ZOOM: Self = Self(1 << 3);
    pub const NO_ROTATE: Self = Self(1 << 4);
    pub const NO_VIEW: Self = Self(1 << 5);
    pub const READ_ONLY: Self = Self(1 << 6);
    pub const LOCKED: Self = Self(1 << 7);
    pub const TOGGLE_NO_VIEW: Self = Self(1 << 8);
    pub const LOCKED_CONTENTS: Self = Self(1 << 9);

    pub const fn bits(self) -> i32 {
        self.0
    }

    pub const fn from_bits(bits: i32) -> Self {
        Self(bits)
    }

    pub const fn contains(self, other: Self) -> bool {
        self.0 & other.0 == other.0
    }
}

impl std::ops::BitOr for AnnotationFlags {
    type Output = Self;

    fn bitor(self, other: Self) -> Self {
        Self(self.0 | other.0)
    }
}

impl std::ops::BitOrAssign for AnnotationFlags {
    fn bitor_assign(&mut self, other: Self) {
        self.0 |= other.0;
    }
}

impl std::ops::BitAnd for AnnotationFlags {
    type Output = Self;

    fn bitand(self, other: Self) -> Self {
        Self(self.0 & other.0)
    }
}

impl std::ops::BitAndAssign for AnnotationFlags {
    fn bitand_assign(&mut self, other: Self) {
        self.0 &= other.0;
    }
}

/// PDF line-ending styles used by line and callout annotations.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum AnnotationLineEnding {
    #[default]
    None = 0,
    Square = 1,
    Circle = 2,
    Diamond = 3,
    OpenArrow = 4,
    ClosedArrow = 5,
    Butt = 6,
    ROpenArrow = 7,
    RClosedArrow = 8,
    Slash = 9,
}

impl AnnotationLineEnding {
    pub(crate) const fn from_raw(raw: ffi::paperbox_annotation_line_ending) -> Self {
        match raw {
            ffi::PAPERBOX_ANNOTATION_LINE_ENDING_SQUARE => Self::Square,
            ffi::PAPERBOX_ANNOTATION_LINE_ENDING_CIRCLE => Self::Circle,
            ffi::PAPERBOX_ANNOTATION_LINE_ENDING_DIAMOND => Self::Diamond,
            ffi::PAPERBOX_ANNOTATION_LINE_ENDING_OPEN_ARROW => Self::OpenArrow,
            ffi::PAPERBOX_ANNOTATION_LINE_ENDING_CLOSED_ARROW => Self::ClosedArrow,
            ffi::PAPERBOX_ANNOTATION_LINE_ENDING_BUTT => Self::Butt,
            ffi::PAPERBOX_ANNOTATION_LINE_ENDING_R_OPEN_ARROW => Self::ROpenArrow,
            ffi::PAPERBOX_ANNOTATION_LINE_ENDING_R_CLOSED_ARROW => Self::RClosedArrow,
            ffi::PAPERBOX_ANNOTATION_LINE_ENDING_SLASH => Self::Slash,
            _ => Self::None,
        }
    }

    pub(crate) const fn as_raw(self) -> ffi::paperbox_annotation_line_ending {
        self as ffi::paperbox_annotation_line_ending
    }
}

/// Semantic annotation intents.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum AnnotationIntent {
    #[default]
    Default = 0,
    FreeTextCallout = 1,
    FreeTextTypewriter = 2,
    LineArrow = 3,
    LineDimension = 4,
    PolyLineDimension = 5,
    PolygonCloud = 6,
    PolygonDimension = 7,
    StampImage = 8,
    StampSnapshot = 9,
    Unknown = 255,
}

impl AnnotationIntent {
    pub(crate) const fn from_raw(raw: ffi::paperbox_annotation_intent) -> Self {
        match raw {
            ffi::PAPERBOX_ANNOTATION_INTENT_DEFAULT => Self::Default,
            ffi::PAPERBOX_ANNOTATION_INTENT_FREE_TEXT_CALLOUT => Self::FreeTextCallout,
            ffi::PAPERBOX_ANNOTATION_INTENT_FREE_TEXT_TYPEWRITER => Self::FreeTextTypewriter,
            ffi::PAPERBOX_ANNOTATION_INTENT_LINE_ARROW => Self::LineArrow,
            ffi::PAPERBOX_ANNOTATION_INTENT_LINE_DIMENSION => Self::LineDimension,
            ffi::PAPERBOX_ANNOTATION_INTENT_POLY_LINE_DIMENSION => Self::PolyLineDimension,
            ffi::PAPERBOX_ANNOTATION_INTENT_POLYGON_CLOUD => Self::PolygonCloud,
            ffi::PAPERBOX_ANNOTATION_INTENT_POLYGON_DIMENSION => Self::PolygonDimension,
            ffi::PAPERBOX_ANNOTATION_INTENT_STAMP_IMAGE => Self::StampImage,
            ffi::PAPERBOX_ANNOTATION_INTENT_STAMP_SNAPSHOT => Self::StampSnapshot,
            _ => Self::Unknown,
        }
    }

    pub(crate) const fn as_raw(self) -> ffi::paperbox_annotation_intent {
        self as ffi::paperbox_annotation_intent
    }
}

/// Font technology reported by the document engine.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum FontType {
    #[default]
    Unknown = 0,
    Type1 = 1,
    Type1C = 2,
    Type1COT = 3,
    Type3 = 4,
    TrueType = 5,
    TrueTypeOT = 6,
    CIDType0 = 7,
    CIDType0C = 8,
    CIDType0COT = 9,
    CIDTrueType = 10,
    CIDTrueTypeOT = 11,
}

impl FontType {
    pub(crate) const fn from_raw(raw: ffi::paperbox_font_type) -> Self {
        match raw {
            ffi::PAPERBOX_FONT_TYPE_TYPE1 => Self::Type1,
            ffi::PAPERBOX_FONT_TYPE_TYPE1C => Self::Type1C,
            ffi::PAPERBOX_FONT_TYPE_TYPE1COT => Self::Type1COT,
            ffi::PAPERBOX_FONT_TYPE_TYPE3 => Self::Type3,
            ffi::PAPERBOX_FONT_TYPE_TRUE_TYPE => Self::TrueType,
            ffi::PAPERBOX_FONT_TYPE_TRUE_TYPE_OT => Self::TrueTypeOT,
            ffi::PAPERBOX_FONT_TYPE_CID_TYPE0 => Self::CIDType0,
            ffi::PAPERBOX_FONT_TYPE_CID_TYPE0C => Self::CIDType0C,
            ffi::PAPERBOX_FONT_TYPE_CID_TYPE0COT => Self::CIDType0COT,
            ffi::PAPERBOX_FONT_TYPE_CID_TRUE_TYPE => Self::CIDTrueType,
            ffi::PAPERBOX_FONT_TYPE_CID_TRUE_TYPE_OT => Self::CIDTrueTypeOT,
            _ => Self::Unknown,
        }
    }
}

/// Embedding state of a document font.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum FontEmbedType {
    #[default]
    NotEmbedded = 0,
    EmbeddedSubset = 1,
    FullyEmbedded = 2,
}

impl FontEmbedType {
    pub(crate) const fn from_raw(raw: ffi::paperbox_font_embed_type) -> Self {
        match raw {
            ffi::PAPERBOX_FONT_EMBED_TYPE_EMBEDDED_SUBSET => Self::EmbeddedSubset,
            ffi::PAPERBOX_FONT_EMBED_TYPE_FULLY_EMBEDDED => Self::FullyEmbedded,
            _ => Self::NotEmbedded,
        }
    }
}

/// Supported EPUB layout paper sizes.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum EpubPageSize {
    #[default]
    B5 = 0,
    A5 = 1,
    SixByNine = 2,
    Letter = 3,
    A3 = 4,
}

impl EpubPageSize {
    pub(crate) const fn as_raw(self) -> ffi::paperbox_epub_page_size {
        self as ffi::paperbox_epub_page_size
    }
}

/// Supported EPUB layout font families.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum EpubFontFamily {
    #[default]
    Default = 0,
    Serif = 1,
    SansSerif = 2,
    Monospace = 3,
}

impl EpubFontFamily {
    pub(crate) const fn as_raw(self) -> ffi::paperbox_epub_font_family {
        self as ffi::paperbox_epub_font_family
    }
}

/// EPUB body line-height presets.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum EpubLineSpacing {
    Dense = 0,
    #[default]
    Normal = 1,
    Sparse = 2,
}

impl EpubLineSpacing {
    pub(crate) const fn as_raw(self) -> ffi::paperbox_epub_line_spacing {
        self as ffi::paperbox_epub_line_spacing
    }
}

/// Viewing palettes shared by all document formats.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum DocumentTheme {
    #[default]
    Default = 0,
    Twilight = 1,
    Dusk = 2,
    Dark = 3,
}

impl DocumentTheme {
    pub(crate) const fn as_raw(self) -> ffi::paperbox_document_theme {
        self as ffi::paperbox_document_theme
    }
}

/// How an export profile represents page content.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum ExportRepresentation {
    #[default]
    Native = 0,
    Vector = 1,
    Raster = 2,
    Text = 3,
    OriginalSource = 4,
}

impl ExportRepresentation {
    pub(crate) const fn from_raw(raw: ffi::paperbox_export_representation) -> Self {
        match raw {
            ffi::PAPERBOX_EXPORT_REPRESENTATION_VECTOR => Self::Vector,
            ffi::PAPERBOX_EXPORT_REPRESENTATION_RASTER => Self::Raster,
            ffi::PAPERBOX_EXPORT_REPRESENTATION_TEXT => Self::Text,
            ffi::PAPERBOX_EXPORT_REPRESENTATION_ORIGINAL_SOURCE => Self::OriginalSource,
            _ => Self::Native,
        }
    }
}

/// Whether a writer uses the live document or the retained source.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum ExportContent {
    #[default]
    LiveDocument = 0,
    OriginalSource = 1,
}

impl ExportContent {
    pub(crate) const fn from_raw(raw: ffi::paperbox_export_content) -> Self {
        match raw {
            ffi::PAPERBOX_EXPORT_CONTENT_ORIGINAL_SOURCE => Self::OriginalSource,
            _ => Self::LiveDocument,
        }
    }
}

/// Cancellation behavior advertised by an export profile.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum ExportCancellation {
    #[default]
    QueuedOnly = 0,
    ActiveCooperative = 1,
    DrainAndDiscard = 2,
}

impl ExportCancellation {
    pub(crate) const fn from_raw(raw: ffi::paperbox_export_cancellation) -> Self {
        match raw {
            ffi::PAPERBOX_EXPORT_CANCELLATION_ACTIVE_COOPERATIVE => Self::ActiveCooperative,
            ffi::PAPERBOX_EXPORT_CANCELLATION_DRAIN_AND_DISCARD => Self::DrainAndDiscard,
            _ => Self::QueuedOnly,
        }
    }
}

/// Writer profile identifier from `OutputFormatInfo`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum ExportProfileId {
    #[default]
    Invalid = 0,
    Native = 1,
    Print = 2,
    Flattened = 3,
    WithReferences = 4,
    SourceWithReferences = 5,
    Converted = 6,
}

impl ExportProfileId {
    pub(crate) const fn from_raw(raw: ffi::paperbox_export_profile_id) -> Self {
        match raw {
            ffi::PAPERBOX_EXPORT_PROFILE_ID_NATIVE => Self::Native,
            ffi::PAPERBOX_EXPORT_PROFILE_ID_PRINT => Self::Print,
            ffi::PAPERBOX_EXPORT_PROFILE_ID_FLATTENED => Self::Flattened,
            ffi::PAPERBOX_EXPORT_PROFILE_ID_WITH_REFERENCES => Self::WithReferences,
            ffi::PAPERBOX_EXPORT_PROFILE_ID_SOURCE_WITH_REFERENCES => Self::SourceWithReferences,
            ffi::PAPERBOX_EXPORT_PROFILE_ID_CONVERTED => Self::Converted,
            _ => Self::Invalid,
        }
    }

    pub(crate) const fn as_raw(self) -> ffi::paperbox_export_profile_id {
        self as ffi::paperbox_export_profile_id
    }
}

/// Bit flags describing requested export features.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct ExportFlags(pub u32);

impl ExportFlags {
    pub const NONE: Self = Self(0);
    pub const PAGE_SELECTION: Self = Self(ffi::PAPERBOX_EXPORT_FLAG_PAGE_SELECTION);
    pub const INCLUDE_ANNOTATIONS: Self = Self(ffi::PAPERBOX_EXPORT_FLAG_INCLUDE_ANNOTATIONS);
    pub const FLATTEN_ANNOTATIONS: Self = Self(ffi::PAPERBOX_EXPORT_FLAG_FLATTEN_ANNOTATIONS);
    pub const INCLUDE_REFERENCES: Self = Self(ffi::PAPERBOX_EXPORT_FLAG_INCLUDE_REFERENCES);

    pub const fn bits(self) -> u32 {
        self.0
    }

    pub const fn from_bits(bits: u32) -> Self {
        Self(bits)
    }

    pub const fn contains(self, other: Self) -> bool {
        self.0 & other.0 == other.0
    }
}

impl std::ops::BitOr for ExportFlags {
    type Output = Self;

    fn bitor(self, other: Self) -> Self {
        Self(self.0 | other.0)
    }
}

impl std::ops::BitOrAssign for ExportFlags {
    fn bitor_assign(&mut self, other: Self) {
        self.0 |= other.0;
    }
}

/// Lifecycle phase reported for an export.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum ExportPhase {
    #[default]
    CreatingPages = 0,
    Finalizing = 1,
    Succeeded = 2,
    Failed = 3,
}

impl ExportPhase {
    pub(crate) const fn from_raw(raw: ffi::paperbox_export_phase) -> Self {
        match raw {
            ffi::PAPERBOX_EXPORT_PHASE_FINALIZING => Self::Finalizing,
            ffi::PAPERBOX_EXPORT_PHASE_SUCCEEDED => Self::Succeeded,
            ffi::PAPERBOX_EXPORT_PHASE_FAILED => Self::Failed,
            _ => Self::CreatingPages,
        }
    }

    pub const fn is_terminal(self) -> bool {
        matches!(self, Self::Succeeded | Self::Failed)
    }
}

/// Resource or operation constrained by a sandbox protection.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum ProtectionCategory {
    Filesystem = 0,
    Network = 1,
    Syscall = 2,
    Process = 3,
    Resources = 4,
    Memory = 5,
    Transport = 6,
    #[default]
    Other = 7,
}

impl ProtectionCategory {
    pub(crate) const fn from_raw(raw: ffi::paperbox_protection_category) -> Self {
        match raw {
            ffi::PAPERBOX_PROTECTION_CATEGORY_FILESYSTEM => Self::Filesystem,
            ffi::PAPERBOX_PROTECTION_CATEGORY_NETWORK => Self::Network,
            ffi::PAPERBOX_PROTECTION_CATEGORY_SYSCALL => Self::Syscall,
            ffi::PAPERBOX_PROTECTION_CATEGORY_PROCESS => Self::Process,
            ffi::PAPERBOX_PROTECTION_CATEGORY_RESOURCES => Self::Resources,
            ffi::PAPERBOX_PROTECTION_CATEGORY_MEMORY => Self::Memory,
            ffi::PAPERBOX_PROTECTION_CATEGORY_TRANSPORT => Self::Transport,
            _ => Self::Other,
        }
    }
}

/// Result of detecting or applying an individual protection.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum ProtectionState {
    #[default]
    Unknown = 0,
    Enforced = 1,
    Unavailable = 2,
    Disabled = 3,
    Failed = 4,
}

impl ProtectionState {
    pub(crate) const fn from_raw(raw: ffi::paperbox_protection_state) -> Self {
        match raw {
            ffi::PAPERBOX_PROTECTION_STATE_ENFORCED => Self::Enforced,
            ffi::PAPERBOX_PROTECTION_STATE_UNAVAILABLE => Self::Unavailable,
            ffi::PAPERBOX_PROTECTION_STATE_DISABLED => Self::Disabled,
            ffi::PAPERBOX_PROTECTION_STATE_FAILED => Self::Failed,
            _ => Self::Unknown,
        }
    }
}

/// Public-key algorithm of a certificate.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum PublicKeyAlgorithm {
    Rsa = 0,
    Dsa = 1,
    Ec = 2,
    #[default]
    Unknown = 3,
}

impl PublicKeyAlgorithm {
    pub(crate) const fn from_raw(raw: i32) -> Self {
        match raw {
            0 => Self::Rsa,
            1 => Self::Dsa,
            2 => Self::Ec,
            _ => Self::Unknown,
        }
    }
}

/// Result of validating a digital signature.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum SignatureStatus {
    #[default]
    Unknown = 0,
    Valid = 1,
    Invalid = 2,
    DigestMismatch = 3,
    DecodingError = 4,
    GenericError = 5,
    NotFound = 6,
    NotVerified = 7,
}

impl SignatureStatus {
    pub(crate) const fn from_raw(raw: ffi::paperbox_signature_status) -> Self {
        match raw {
            ffi::PAPERBOX_SIGNATURE_STATUS_VALID => Self::Valid,
            ffi::PAPERBOX_SIGNATURE_STATUS_INVALID => Self::Invalid,
            ffi::PAPERBOX_SIGNATURE_STATUS_DIGEST_MISMATCH => Self::DigestMismatch,
            ffi::PAPERBOX_SIGNATURE_STATUS_DECODING_ERROR => Self::DecodingError,
            ffi::PAPERBOX_SIGNATURE_STATUS_GENERIC_ERROR => Self::GenericError,
            ffi::PAPERBOX_SIGNATURE_STATUS_NOT_FOUND => Self::NotFound,
            ffi::PAPERBOX_SIGNATURE_STATUS_NOT_VERIFIED => Self::NotVerified,
            _ => Self::Unknown,
        }
    }
}

/// Trust state of a certificate associated with a signature.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum CertificateStatus {
    #[default]
    Unknown = 0,
    Trusted = 1,
    UntrustedIssuer = 2,
    UnknownIssuer = 3,
    Revoked = 4,
    Expired = 5,
    GenericError = 6,
    NotVerified = 7,
    VerificationInProgress = 8,
}

impl CertificateStatus {
    pub(crate) const fn from_raw(raw: ffi::paperbox_certificate_status) -> Self {
        match raw {
            ffi::PAPERBOX_CERTIFICATE_STATUS_TRUSTED => Self::Trusted,
            ffi::PAPERBOX_CERTIFICATE_STATUS_UNTRUSTED_ISSUER => Self::UntrustedIssuer,
            ffi::PAPERBOX_CERTIFICATE_STATUS_UNKNOWN_ISSUER => Self::UnknownIssuer,
            ffi::PAPERBOX_CERTIFICATE_STATUS_REVOKED => Self::Revoked,
            ffi::PAPERBOX_CERTIFICATE_STATUS_EXPIRED => Self::Expired,
            ffi::PAPERBOX_CERTIFICATE_STATUS_GENERIC_ERROR => Self::GenericError,
            ffi::PAPERBOX_CERTIFICATE_STATUS_NOT_VERIFIED => Self::NotVerified,
            ffi::PAPERBOX_CERTIFICATE_STATUS_VERIFICATION_IN_PROGRESS => {
                Self::VerificationInProgress
            }
            _ => Self::Unknown,
        }
    }
}

/// Digest algorithm identified in a signature CMS payload.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum HashAlgorithm {
    #[default]
    Unknown = 0,
    Md2 = 1,
    Md5 = 2,
    Sha1 = 3,
    Sha256 = 4,
    Sha384 = 5,
    Sha512 = 6,
    Sha224 = 7,
}

impl HashAlgorithm {
    pub(crate) const fn from_raw(raw: ffi::paperbox_hash_algorithm) -> Self {
        match raw {
            ffi::PAPERBOX_HASH_ALGORITHM_MD2 => Self::Md2,
            ffi::PAPERBOX_HASH_ALGORITHM_MD5 => Self::Md5,
            ffi::PAPERBOX_HASH_ALGORITHM_SHA1 => Self::Sha1,
            ffi::PAPERBOX_HASH_ALGORITHM_SHA256 => Self::Sha256,
            ffi::PAPERBOX_HASH_ALGORITHM_SHA384 => Self::Sha384,
            ffi::PAPERBOX_HASH_ALGORITHM_SHA512 => Self::Sha512,
            ffi::PAPERBOX_HASH_ALGORITHM_SHA224 => Self::Sha224,
            _ => Self::Unknown,
        }
    }
}

/// Outcome of a signing operation.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum SigningResult {
    Success = 0,
    #[default]
    GenericError = 1,
    FieldAlreadySigned = 2,
    KeyMissing = 3,
    WriteFailed = 4,
    UserCancelled = 5,
    BadPassphrase = 6,
}

impl SigningResult {
    pub(crate) const fn from_raw(raw: ffi::paperbox_signing_result) -> Self {
        match raw {
            ffi::PAPERBOX_SIGNING_RESULT_SUCCESS => Self::Success,
            ffi::PAPERBOX_SIGNING_RESULT_FIELD_ALREADY_SIGNED => Self::FieldAlreadySigned,
            ffi::PAPERBOX_SIGNING_RESULT_KEY_MISSING => Self::KeyMissing,
            ffi::PAPERBOX_SIGNING_RESULT_WRITE_FAILED => Self::WriteFailed,
            ffi::PAPERBOX_SIGNING_RESULT_USER_CANCELLED => Self::UserCancelled,
            ffi::PAPERBOX_SIGNING_RESULT_BAD_PASSPHRASE => Self::BadPassphrase,
            _ => Self::GenericError,
        }
    }

    pub(crate) const fn as_raw(self) -> ffi::paperbox_signing_result {
        self as ffi::paperbox_signing_result
    }
}

/// Widget type represented by a form field.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum FormFieldType {
    #[default]
    Text = 0,
    CheckBox = 1,
    RadioButton = 2,
    ComboBox = 3,
    ListBox = 4,
    PushButton = 5,
}

impl FormFieldType {
    pub(crate) const fn from_raw(raw: ffi::paperbox_form_field_type) -> Self {
        match raw {
            ffi::PAPERBOX_FORM_FIELD_TYPE_CHECK_BOX => Self::CheckBox,
            ffi::PAPERBOX_FORM_FIELD_TYPE_RADIO_BUTTON => Self::RadioButton,
            ffi::PAPERBOX_FORM_FIELD_TYPE_COMBO_BOX => Self::ComboBox,
            ffi::PAPERBOX_FORM_FIELD_TYPE_LIST_BOX => Self::ListBox,
            ffi::PAPERBOX_FORM_FIELD_TYPE_PUSH_BUTTON => Self::PushButton,
            _ => Self::Text,
        }
    }
}

/// Action performed by a push-button form field.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum FormPushButtonAction {
    #[default]
    None = 0,
    Reset = 1,
    JavaScript = 2,
}

impl FormPushButtonAction {
    pub(crate) const fn from_raw(raw: ffi::paperbox_form_push_button_action) -> Self {
        match raw {
            ffi::PAPERBOX_FORM_PUSH_BUTTON_ACTION_RESET => Self::Reset,
            ffi::PAPERBOX_FORM_PUSH_BUTTON_ACTION_JAVASCRIPT => Self::JavaScript,
            _ => Self::None,
        }
    }
}

/// Row kinds in the default PDF optional-content configuration.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum LayerType {
    #[default]
    Label = 0,
    CheckBox = 1,
    RadioButton = 2,
}

impl LayerType {
    pub(crate) const fn from_raw(raw: ffi::paperbox_layer_type) -> Self {
        match raw {
            ffi::PAPERBOX_LAYER_TYPE_CHECK_BOX => Self::CheckBox,
            ffi::PAPERBOX_LAYER_TYPE_RADIO_BUTTON => Self::RadioButton,
            _ => Self::Label,
        }
    }
}

/// Persistent cache trees managed by the cache helpers.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
#[repr(i32)]
pub enum CacheKind {
    #[default]
    All = 0,
    Ocr = 1,
    EpubAccelerator = 2,
    PdfToc = 3,
}

impl CacheKind {
    pub(crate) const fn as_raw(self) -> ffi::paperbox_cache_kind {
        self as ffi::paperbox_cache_kind
    }
}

/// Diagnostic log threshold.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(i32)]
pub enum LogLevel {
    Critical = 0,
    Warning = 1,
    Debug = 2,
}

impl LogLevel {
    pub(crate) const fn as_raw(self) -> ffi::paperbox_log_level {
        self as ffi::paperbox_log_level
    }
}

/// Elements rendered into a signature appearance stream.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SignatureElements(pub u8);

impl SignatureElements {
    pub const LABELS: Self = Self(1 << 0);
    pub const DISTINGUISHED_NAME: Self = Self(1 << 1);
    pub const DATE: Self = Self(1 << 2);
    pub const TEXT_NAME: Self = Self(1 << 3);
    pub const GRAPHIC_NAME: Self = Self(1 << 4);
    pub const LOGO: Self = Self(1 << 5);
    pub const LOCATION: Self = Self(1 << 6);
    pub const DEFAULT: Self = Self(0x7F);
    pub const SIMPLE: Self = Self(0x0C);

    pub const fn bits(self) -> u8 {
        self.0
    }

    pub const fn from_bits(bits: u8) -> Self {
        Self(bits)
    }
}

impl Default for SignatureElements {
    fn default() -> Self {
        Self::DEFAULT
    }
}

impl std::ops::BitOr for SignatureElements {
    type Output = Self;

    fn bitor(self, other: Self) -> Self {
        Self(self.0 | other.0)
    }
}

/// Optional UTC timestamp represented as milliseconds since the Unix epoch.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct Timestamp {
    pub valid: bool,
    pub unix_milliseconds: i64,
}

/// Positioned UTF-8 text with a flag marking the final box in a source line.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct TextBox {
    pub text: String,
    pub left: f64,
    pub top: f64,
    pub right: f64,
    pub bottom: f64,
    pub end_of_line: bool,
}

/// Recognition outcome and normalized text boxes from an OCR job.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct OcrResult {
    pub status: OcrStatus,
    pub boxes: Vec<TextBox>,
}

/// A point in normalized page or annotation coordinates.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct Point {
    pub x: f64,
    pub y: f64,
}

/// Four-corner quadrilateral stored in clockwise page order.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct Quad {
    pub upper_left: Point,
    pub upper_right: Point,
    pub lower_right: Point,
    pub lower_left: Point,
}

/// Page rectangle normalized to `[0, 1]` with a top-left origin.
#[derive(Debug, Clone, Copy, PartialEq, Default)]
pub struct NormalizedRect {
    pub left: f64,
    pub top: f64,
    pub right: f64,
    pub bottom: f64,
}

/// Optional destination position within a page.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Viewport {
    pub page: i32,
    pub normalized_x: f64,
    pub normalized_y: f64,
    pub coordinate_mask: u8,
}

impl Default for Viewport {
    fn default() -> Self {
        Self {
            page: -1,
            normalized_x: 0.0,
            normalized_y: 0.0,
            coordinate_mask: 0,
        }
    }
}

/// External URI, resolved viewport, or unresolved internal target.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct ResolvedLink {
    pub external: bool,
    pub uri: String,
    pub viewport: Viewport,
    pub valid: bool,
}

/// A normalized clickable page rectangle and its target.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Link {
    pub left: f64,
    pub top: f64,
    pub right: f64,
    pub bottom: f64,
    pub target: ResolvedLink,
}

/// Pixel crop within the full render dimensions, measured from the top-left.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct RenderTile {
    pub x: i32,
    pub y: i32,
    pub width: i32,
    pub height: i32,
}

/// Pixel dimensions, optional crop, and epoch guard for a page render.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct PageRenderRequest {
    pub page: i32,
    pub width: i32,
    pub height: i32,
    pub tile: Option<RenderTile>,
    pub include_links: bool,
    pub document_epoch: Option<u64>,
}

/// Links extracted for a rendered region. A zero generation means no metadata.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct RenderLinks {
    pub generation: u64,
    pub links: Vec<Link>,
    pub error: String,
}

/// Font metadata reported for a document or page.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Font {
    pub name: String,
    pub file: String,
    pub r#type: FontType,
    pub embed_type: FontEmbedType,
}

/// Embedded document attachment and bounded-content status.
#[derive(Debug, Clone, PartialEq)]
pub struct EmbeddedFile {
    pub name: String,
    pub description: String,
    pub size: i64,
    pub creation_date: Timestamp,
    pub modification_date: Timestamp,
    pub data: Vec<u8>,
    pub content_too_large: bool,
}

impl Default for EmbeddedFile {
    fn default() -> Self {
        Self {
            name: String::new(),
            description: String::new(),
            size: -1,
            creation_date: Timestamp::default(),
            modification_date: Timestamp::default(),
            data: Vec::new(),
            content_too_large: false,
        }
    }
}

/// Physical page dimensions and optional presentation metadata.
#[derive(Debug, Clone, PartialEq)]
pub struct PageGeometry {
    pub width_points: f64,
    pub height_points: f64,
    pub duration: f64,
    pub label: String,
}

impl Default for PageGeometry {
    fn default() -> Self {
        Self {
            width_points: 0.0,
            height_points: 0.0,
            duration: -1.0,
            label: String::new(),
        }
    }
}

/// User-controlled EPUB reflow and styling settings.
#[derive(Debug, Clone, PartialEq)]
pub struct EpubLayoutSettings {
    pub font_size: i32,
    pub line_spacing: EpubLineSpacing,
    pub page_size: EpubPageSize,
    pub font_family: EpubFontFamily,
    pub ignore_builtin_css: bool,
    pub custom_css_base64: String,
}

impl Default for EpubLayoutSettings {
    fn default() -> Self {
        Self {
            font_size: 11,
            line_spacing: EpubLineSpacing::Normal,
            page_size: EpubPageSize::B5,
            font_family: EpubFontFamily::Default,
            ignore_builtin_css: false,
            custom_css_base64: String::new(),
        }
    }
}

/// Rendering and layout settings shared by document engines.
#[derive(Debug, Clone, PartialEq)]
pub struct DocumentSettings {
    pub graphics_antialiasing: i32,
    pub text_antialiasing: i32,
    pub image_quality: i32,
    pub interpolate_images: bool,
    pub memory_cache_bytes: i64,
    pub idle_trim_aggressiveness: i32,
    pub paper_color_rgb: u32,
    pub epub: EpubLayoutSettings,
    pub form_javascript_enabled: bool,
    pub overprint_simulation: bool,
    pub document_theme: DocumentTheme,
}

impl Default for DocumentSettings {
    fn default() -> Self {
        Self {
            graphics_antialiasing: 8,
            text_antialiasing: 8,
            image_quality: 0,
            interpolate_images: true,
            memory_cache_bytes: 64 * 1024 * 1024,
            idle_trim_aggressiveness: IDLE_TRIM_BALANCED,
            paper_color_rgb: THEME_DEFAULT_BACKGROUND,
            epub: EpubLayoutSettings::default(),
            form_javascript_enabled: false,
            overprint_simulation: false,
            document_theme: DocumentTheme::Default,
        }
    }
}

/// Operations supported by the current document.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct DocumentCapabilities {
    pub save_changes: bool,
    pub edit_annotations: bool,
    pub sign: bool,
    pub layers: bool,
}

/// One format-specific metadata key and value pair.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct MetadataEntry {
    pub key: String,
    pub value: String,
}

/// Document metadata values and basic document identity.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct DocumentMetadata {
    pub values: Vec<MetadataEntry>,
    pub page_count: i32,
    pub mime_type: String,
    pub capabilities: DocumentCapabilities,
}

impl DocumentMetadata {
    pub fn value(&self, key: &str) -> Option<&str> {
        self.values
            .iter()
            .find(|entry| entry.key == key)
            .map(|entry| entry.value.as_str())
    }
}

/// Hierarchical outline entry with an optional destination and children.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct OutlineNode {
    pub title: String,
    pub open: bool,
    pub link: ResolvedLink,
    pub children: Vec<OutlineNode>,
}

/// Certificate data and trust-independent cryptographic metadata.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Certificate {
    pub version: i32,
    pub serial_number: Vec<u8>,
    pub issuer_common_name: String,
    pub issuer_distinguished_name: String,
    pub issuer_email: String,
    pub issuer_organization: String,
    pub subject_common_name: String,
    pub subject_distinguished_name: String,
    pub subject_email: String,
    pub subject_organization: String,
    pub nickname: String,
    pub validity_start: Timestamp,
    pub validity_end: Timestamp,
    pub key_usage: u32,
    pub public_key: Vec<u8>,
    pub public_key_type: PublicKeyAlgorithm,
    pub public_key_strength: i32,
    pub self_signed: bool,
    pub der: Vec<u8>,
}

/// Signature widget metadata and validation results for one page.
#[derive(Debug, Clone, PartialEq)]
pub struct SignatureField {
    pub page: i32,
    pub object_number: i32,
    pub partial_name: String,
    pub fully_qualified_name: String,
    pub read_only: bool,
    pub visible: bool,
    pub signer_name: String,
    pub signer_subject_dn: String,
    pub reason: String,
    pub location: String,
    pub signing_time: Timestamp,
    pub sub_filter: String,
    pub left: f64,
    pub top: f64,
    pub right: f64,
    pub bottom: f64,
    pub signature_status: SignatureStatus,
    pub certificate_status: CertificateStatus,
    pub certificate_status_at_signing_time: CertificateStatus,
    pub certificate_status_current: CertificateStatus,
    pub certificate_validation_time: Timestamp,
    pub has_trusted_timestamp: bool,
    pub hash_algorithm: HashAlgorithm,
    pub certificate: Option<Certificate>,
    pub byte_range: Vec<i64>,
    pub cms_signature: Vec<u8>,
    pub signs_total_document: bool,
    pub signed_field: bool,
}

impl Default for SignatureField {
    fn default() -> Self {
        Self {
            page: -1,
            object_number: -1,
            partial_name: String::new(),
            fully_qualified_name: String::new(),
            read_only: false,
            visible: true,
            signer_name: String::new(),
            signer_subject_dn: String::new(),
            reason: String::new(),
            location: String::new(),
            signing_time: Timestamp::default(),
            sub_filter: String::new(),
            left: 0.0,
            top: 0.0,
            right: 0.0,
            bottom: 0.0,
            signature_status: SignatureStatus::Unknown,
            certificate_status: CertificateStatus::Unknown,
            certificate_status_at_signing_time: CertificateStatus::Unknown,
            certificate_status_current: CertificateStatus::Unknown,
            certificate_validation_time: Timestamp::default(),
            has_trusted_timestamp: false,
            hash_algorithm: HashAlgorithm::Unknown,
            certificate: None,
            byte_range: Vec::new(),
            cms_signature: Vec::new(),
            signs_total_document: true,
            signed_field: false,
        }
    }
}

/// Form widget metadata and its current value state.
#[derive(Debug, Clone, PartialEq)]
pub struct FormField {
    pub handle: String,
    pub page: i32,
    pub pdf_object_number: i32,
    pub field_object_number: i32,
    pub r#type: FormFieldType,
    pub partial_name: String,
    pub ui_name: String,
    pub fully_qualified_name: String,
    pub group_name: String,
    pub rectangle: NormalizedRect,
    pub read_only: bool,
    pub visible: bool,
    pub printable: bool,
    pub text: String,
    pub maximum_length: i32,
    pub multiline: bool,
    pub password: bool,
    pub format_hint: String,
    pub checked: bool,
    pub on_state: String,
    pub no_toggle_to_off: bool,
    pub radios_in_unison: bool,
    pub button_caption: String,
    pub push_button_action: FormPushButtonAction,
    pub choices: Vec<String>,
    pub export_values: Vec<String>,
    pub current_choices: Vec<i32>,
    pub editable_combo: bool,
    pub multi_select: bool,
}

impl Default for FormField {
    fn default() -> Self {
        Self {
            handle: String::new(),
            page: -1,
            pdf_object_number: -1,
            field_object_number: -1,
            r#type: FormFieldType::Text,
            partial_name: String::new(),
            ui_name: String::new(),
            fully_qualified_name: String::new(),
            group_name: String::new(),
            rectangle: NormalizedRect::default(),
            read_only: false,
            visible: true,
            printable: false,
            text: String::new(),
            maximum_length: 0,
            multiline: false,
            password: false,
            format_hint: String::new(),
            checked: false,
            on_state: String::new(),
            no_toggle_to_off: false,
            radios_in_unison: false,
            button_caption: String::new(),
            push_button_action: FormPushButtonAction::None,
            choices: Vec::new(),
            export_values: Vec::new(),
            current_choices: Vec::new(),
            editable_combo: false,
            multi_select: false,
        }
    }
}

/// Value assigned to a form field.
#[derive(Debug, Clone, PartialEq)]
pub enum FormValue {
    Text(String),
    Check(bool),
    ChoiceSelection(Vec<i32>),
    ChoiceCustomText(String),
}

impl Default for FormValue {
    fn default() -> Self {
        Self::Text(String::new())
    }
}

/// Request to replace the value of a form field identified by handle.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct FormUpdateRequest {
    pub handle: String,
    pub value: FormValue,
}

/// Request to reset a form field identified by handle.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct FormResetRequest {
    pub handle: String,
}

/// Request to activate a JavaScript push button identified by handle.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct FormButtonClickRequest {
    pub handle: String,
}

/// Canonical value of a form field returned after an update.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct FormFieldState {
    pub handle: String,
    pub value: FormValue,
}

/// Fields and pages affected by a form update.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct FormUpdateResponse {
    pub affected_fields: Vec<FormFieldState>,
    pub affected_pages: Vec<i32>,
}

/// Extensible scalar and container value used by annotation metadata.
#[derive(Debug, Clone, PartialEq, Default)]
pub enum Value {
    #[default]
    Null,
    Bool(bool),
    Integer(i64),
    Double(f64),
    String(String),
    Bytes(Vec<u8>),
    Array(Vec<Value>),
    Object(BTreeMap<String, Value>),
}

/// Optional visual properties for text and stamp annotations.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct AnnotationAppearance {
    pub icon: String,
    pub font_name: String,
    pub font_size: f64,
    pub text_color: u32,
    pub border_width: f64,
    pub alignment: i32,
}

/// Optional annotation style overrides supplied by the caller.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct AnnotationStyle {
    pub appearance: Option<AnnotationAppearance>,
    pub border_width: Option<f64>,
    pub interior_color: Option<u32>,
    pub intent: Option<AnnotationIntent>,
    pub first_line_ending: Option<AnnotationLineEnding>,
    pub last_line_ending: Option<AnnotationLineEnding>,
    pub closed: Option<bool>,
}

/// Geometry and extension data specific to an annotation subtype.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct AnnotationExtras {
    pub points: Vec<Point>,
    pub quads: Vec<Quad>,
    pub ink_paths: Vec<Vec<Point>>,
    pub callout: Vec<Point>,
    pub style: AnnotationStyle,
    pub caret_symbol_p: bool,
    pub extension: BTreeMap<String, Value>,
    pub stamp_image: Option<Vec<u8>>,
}

/// Annotation data exchanged between the host and worker.
#[derive(Debug, Clone, PartialEq)]
pub struct Annotation {
    pub subtype: AnnotationType,
    pub uuid: String,
    pub x0: f64,
    pub y0: f64,
    pub x1: f64,
    pub y1: f64,
    pub contents: String,
    pub author: String,
    pub creation_date: Timestamp,
    pub modification_date: Timestamp,
    pub color: u32,
    pub flags: AnnotationFlags,
    pub extras: AnnotationExtras,
    pub native_index: i32,
    pub pdf_object_number: i32,
    pub handle: String,
}

impl Default for Annotation {
    fn default() -> Self {
        Self {
            subtype: AnnotationType::Text,
            uuid: String::new(),
            x0: 0.0,
            y0: 0.0,
            x1: 0.0,
            y1: 0.0,
            contents: String::new(),
            author: String::new(),
            creation_date: Timestamp::default(),
            modification_date: Timestamp::default(),
            color: 0xFFFF_FFFF,
            flags: AnnotationFlags::NONE,
            extras: AnnotationExtras::default(),
            native_index: -1,
            pdf_object_number: -1,
            handle: String::new(),
        }
    }
}

/// Opaque handle for a previously extracted or added annotation.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct AnnotationHandle {
    pub value: String,
}

/// Initial page snapshot. Document-wide link extraction can finish asynchronously.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct PageInfo {
    pub number: i32,
    pub geometry: PageGeometry,
    pub annotations: Vec<Annotation>,
    pub signature_fields: Vec<SignatureField>,
    pub links: Vec<Link>,
    pub form_fields: Vec<FormField>,
}

/// Page snapshots and epoch returned by opening a document.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct OpenedDocument {
    pub pages: Vec<PageInfo>,
    pub document_epoch: u64,
}

/// Notification payload containing links for one page.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct PageLinks {
    pub page: i32,
    pub links: Vec<Link>,
}

/// One row in a PDF optional-content layer tree.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct LayerEntry {
    pub id: i32,
    pub depth: i32,
    pub name: String,
    pub r#type: LayerType,
    pub selected: bool,
    pub locked: bool,
}

/// Changes an entry from the layer snapshot identified by generation.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SetLayerRequest {
    pub generation: u64,
    pub id: i32,
    pub selected: bool,
}

impl Default for SetLayerRequest {
    fn default() -> Self {
        Self {
            generation: 0,
            id: -1,
            selected: false,
        }
    }
}

/// Current layer rows in display order.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct LayersResponse {
    pub generation: u64,
    pub entries: Vec<LayerEntry>,
}

/// Capabilities and content semantics of one export writer profile.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ExportProfile {
    pub id: ExportProfileId,
    pub representation: ExportRepresentation,
    pub content: ExportContent,
    pub supported_flags: ExportFlags,
    pub includes_unsaved_changes: bool,
    pub synchronous: bool,
    pub asynchronous: bool,
    pub cancellation: ExportCancellation,
}

impl Default for ExportProfile {
    fn default() -> Self {
        Self {
            id: ExportProfileId::Invalid,
            representation: ExportRepresentation::Native,
            content: ExportContent::LiveDocument,
            supported_flags: ExportFlags::NONE,
            includes_unsaved_changes: false,
            synchronous: true,
            asynchronous: false,
            cancellation: ExportCancellation::QueuedOnly,
        }
    }
}

/// Output format advertised for the current document.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct OutputFormatInfo {
    pub id: String,
    pub mime_type: String,
    pub extensions: Vec<String>,
    pub profiles: Vec<ExportProfile>,
}

/// Format, profile, page selection, and required flags for an export.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct ExportOptions {
    pub format_id: String,
    pub profile_id: ExportProfileId,
    pub pages: Vec<i32>,
    pub flags: ExportFlags,
}

/// Visual signature content configured by the caller and rendered by the worker.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SignatureAppearance {
    pub elements: SignatureElements,
    pub reason: String,
    pub location: String,
    pub signing_epoch_seconds: i64,
    pub signing_display_date: String,
    pub background_image: Vec<u8>,
    pub draw_border: bool,
    pub emblem_image: Vec<u8>,
}

impl Default for SignatureAppearance {
    fn default() -> Self {
        Self {
            elements: SignatureElements::DEFAULT,
            reason: String::new(),
            location: String::new(),
            signing_epoch_seconds: 0,
            signing_display_date: String::new(),
            background_image: Vec::new(),
            draw_border: false,
            emblem_image: Vec::new(),
        }
    }
}

/// Signing options; output descriptor transfer is owned by the host.
#[derive(Debug, Clone, PartialEq)]
pub struct SignOptions {
    pub page: i32,
    pub rectangle: NormalizedRect,
    pub certificate_nickname: String,
    pub certificate_subject_common_name: String,
    pub existing_field_object_number: i32,
    pub appearance: SignatureAppearance,
}

impl Default for SignOptions {
    fn default() -> Self {
        Self {
            page: -1,
            rectangle: NormalizedRect::default(),
            certificate_nickname: String::new(),
            certificate_subject_common_name: String::new(),
            existing_field_object_number: -1,
            appearance: SignatureAppearance::default(),
        }
    }
}

/// Input to a caller-owned CMS signer.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct SigningInput {
    pub certificate_nickname: String,
    pub digest: [u8; 32],
}

/// Detached CMS payload or failure returned by a signing provider.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct CmsResult {
    pub result: SigningResult,
    pub details: String,
    pub cms: Vec<u8>,
}

impl CmsResult {
    pub fn success(cms: Vec<u8>) -> Self {
        Self {
            result: SigningResult::Success,
            details: String::new(),
            cms,
        }
    }

    pub fn failure(result: SigningResult, details: impl Into<String>) -> Self {
        Self {
            result,
            details: details.into(),
            cms: Vec::new(),
        }
    }
}

/// Signing status returned after the worker processes a sign request.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SignResponse {
    pub result: SigningResult,
    pub details: String,
}

impl Default for SignResponse {
    fn default() -> Self {
        Self {
            result: SigningResult::Success,
            details: String::new(),
        }
    }
}

/// One sandbox protection and whether the active profile requires it.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct ProtectionStatus {
    pub id: String,
    pub category: ProtectionCategory,
    pub state: ProtectionState,
    pub required: bool,
    pub version: String,
    pub diagnostic: String,
}

/// Worker-reported sandbox profile and protection results.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct SandboxStatus {
    pub platform: String,
    pub profile: String,
    pub protections: Vec<ProtectionStatus>,
    pub diagnostics: Vec<String>,
}

/// Persistent cache sizes and error count.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct CacheUsage {
    pub ocr_bytes: u64,
    pub epub_accelerator_bytes: u64,
    pub pdf_toc_bytes: u64,
    pub errors: i32,
}

impl CacheUsage {
    pub fn total_bytes(&self) -> u64 {
        let raw = ffi::paperbox_cache_usage {
            ocr_bytes: self.ocr_bytes,
            epub_accelerator_bytes: self.epub_accelerator_bytes,
            pdf_toc_bytes: self.pdf_toc_bytes,
            errors: self.errors,
        };
        unsafe { ffi::paperbox_cache_usage_total_bytes(&raw) }
    }
}

/// Files, directories, and errors reported by cache maintenance.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct CacheCleanup {
    pub files_removed: i32,
    pub dirs_removed: i32,
    pub errors: i32,
}

/// Worker executable, resource directories, and launch-time sandbox options.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct LaunchOptions {
    pub binary: PathBuf,
    pub tess_data_directories: Vec<PathBuf>,
    pub cache_root: PathBuf,
    pub bubblewrap: PathBuf,
}

/// Document format and optional password used when opening a document.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct OpenOptions {
    pub r#type: DocumentType,
    pub password: String,
}

/// Result of synopsis extraction and whether the outline was generated.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Synopsis {
    pub nodes: Vec<OutlineNode>,
    pub generated: bool,
}

/// Asynchronous event delivered by `Client::take_events`.
#[derive(Debug, Clone, PartialEq)]
pub enum Event {
    OperationFailed {
        message: String,
        code: Status,
    },
    WorkerDied {
        exit_code: i32,
    },
    WorkerRestarted,
    WorkerUnavailable,
    OcrDone {
        job_id: u64,
        page: i32,
    },
    PageLinksReady {
        epoch: u64,
        pages: Vec<PageLinks>,
        resource_limited: bool,
        error: String,
    },
    ExportProgress {
        job_id: u64,
        completed: i32,
        total: i32,
        phase: ExportPhase,
        error: String,
    },
}
