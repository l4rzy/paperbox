// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_MODEL_TYPES_HPP
#define PAPERBOX_MODEL_TYPES_HPP

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <paperbox/limits.hpp>
#include <paperbox/model/export.hpp>
#include <paperbox/model/sandbox_status.hpp>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

/// Shared document values; wire envelopes and transfers remain private.
namespace paperbox::model {

/// Extensible scalar and container value used by annotation metadata.
struct Value {
    /// Recursive array, object, and byte containers used by the value variant.
    using Array = std::vector<Value>;
    /// String-keyed object container used by extension values.
    using Object = std::map<std::string, Value, std::less<>>;
    /// Raw byte container used by binary extension values.
    using Bytes = std::vector<std::uint8_t>;
    /// All scalar and container types representable by a value.
    using Storage = std::variant<std::monostate, bool, std::int64_t, double, std::string, Bytes, Array, Object>;

    /// The stored value; `std::monostate` represents null.
    Storage data;
};

/// Optional UTC timestamp represented as milliseconds since the Unix epoch.
struct Timestamp {
    /// Explicit validity avoids interpreting a missing PDF date in local time.
    bool valid = false;
    /// Meaningful only when `valid` is true.
    std::int64_t unixMilliseconds = 0;
};

/// Positioned UTF-8 text. The producing API determines the coordinate units.
struct TextBox {
    /// UTF-8 text contained in the box.
    std::string text;
    /// Left edge in the coordinate system documented by the producing API.
    double left = 0;
    /// Top edge in the coordinate system documented by the producing API.
    double top = 0;
    /// Right edge in the coordinate system documented by the producing API.
    double right = 0;
    /// Bottom edge in the coordinate system documented by the producing API.
    double bottom = 0;
    /// Marks the final box generated from a source text line.
    bool endOfLine = false;
};

/// Outcome of an OCR request.
enum class OcrStatus : std::uint8_t { Success, Cancelled, Failed, Unavailable };

/// OCR status and text boxes normalized to the page, with a top-left origin.
struct OcrResult {
    /// Recognition outcome for the job.
    OcrStatus status = OcrStatus::Failed;
    /// Recognized text boxes normalized to the page.
    std::vector<TextBox> boxes;
};

/// Stable categories for operation errors.
enum class ErrorCode : std::uint16_t {
    InvalidRequest,
    NotOpen,
    PermissionDenied,
    NotFound,
    ResourceLimit,
    Cancelled,
    Unavailable,
    Internal,
    // Host API errors. These values are not sent across the worker boundary.
    PasswordRequired,
    Io,
    StaleDocument,
};

/// A point in normalized page or annotation coordinates, depending on context.
struct Point {
    /// Horizontal coordinate.
    double x = 0;
    /// Vertical coordinate.
    double y = 0;
};

/// Four-corner quadrilateral stored in clockwise page order.
struct Quad {
    /// Upper-left corner.
    Point upperLeft;
    /// Upper-right corner.
    Point upperRight;
    /// Lower-right corner.
    Point lowerRight;
    /// Lower-left corner.
    Point lowerLeft;
};

/// Stable annotation subtype values exchanged across the worker boundary.
enum class AnnotationType : std::int32_t {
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
};

/// Returns whether an annotation subtype can be created or edited through the
/// annotation mutation protocol. Other subtypes are visible to callers and
/// remain read-only.
[[nodiscard]]
inline constexpr bool isEditableAnnotationType(AnnotationType type) noexcept
{
    switch (type) {
    case AnnotationType::Text:
    case AnnotationType::FreeText:
    case AnnotationType::Line:
    case AnnotationType::Square:
    case AnnotationType::Circle:
    case AnnotationType::Polygon:
    case AnnotationType::PolyLine:
    case AnnotationType::Highlight:
    case AnnotationType::Underline:
    case AnnotationType::Squiggly:
    case AnnotationType::StrikeOut:
    case AnnotationType::Stamp:
    case AnnotationType::Caret:
    case AnnotationType::Ink:
        return true;
    default:
        return false;
    }
}

/// Stable annotation flag bits exchanged across the worker boundary.
enum class AnnotationFlag : std::int32_t {
    Invisible = 1 << 0,
    Hidden = 1 << 1,
    Print = 1 << 2,
    NoZoom = 1 << 3,
    NoRotate = 1 << 4,
    NoView = 1 << 5,
    ReadOnly = 1 << 6,
    Locked = 1 << 7,
    ToggleNoView = 1 << 8,
    LockedContents = 1 << 9,
};

/// Returns the wire bit represented by an annotation flag.
[[nodiscard]]
inline constexpr std::int32_t annotationFlagValue(AnnotationFlag flag) noexcept
{
    return static_cast<std::int32_t>(flag);
}

/// Optional visual properties for text and stamp annotations.
struct AnnotationAppearance {
    /// Icon name for text or stamp annotations.
    std::string icon;
    /// Font family name for free-text annotations.
    std::string fontName;
    /// Font size in page points.
    double fontSize = 0;
    /// ARGB text color.
    std::uint32_t textColor = 0;
    /// Border width in page points.
    double borderWidth = 0;
    /// Engine-specific text alignment value.
    std::int32_t alignment = 0;
};

/// PDF line-ending styles used by line and callout annotations.
enum class AnnotationLineEnding : std::int32_t {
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
};

/// Stable annotation intent values exchanged across the worker boundary.
enum class AnnotationIntent : std::int32_t {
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
};

/// Optional annotation style overrides supplied by the caller.
struct AnnotationStyle {
    /// Visual properties for text and stamp annotations.
    std::optional<AnnotationAppearance> appearance;
    /// Border width override in page points.
    std::optional<double> borderWidth;
    /// ARGB interior color override.
    std::optional<std::uint32_t> interiorColor;
    /// Annotation intent override.
    std::optional<AnnotationIntent> intent;
    /// Line-ending style at the first point.
    std::optional<AnnotationLineEnding> firstLineEnding;
    /// Line-ending style at the last point.
    std::optional<AnnotationLineEnding> lastLineEnding;
    /// Polygon or polyline closed-state override.
    std::optional<bool> closed;
};

/// Geometry and extension data specific to an annotation subtype.
struct AnnotationExtras {
    /// Points used by line, polygon, polyline, and callout annotations.
    std::vector<Point> points;
    /// Quads used by text markup annotations.
    std::vector<Quad> quads;
    /// Freehand ink paths.
    std::vector<std::vector<Point>> inkPaths;
    /// Callout line points.
    std::vector<Point> callout;
    /// Style overrides applied by annotation mutations.
    AnnotationStyle style;
    /// Whether a caret annotation uses the paragraph symbol.
    bool caretSymbolP = false;
    /// Subtype-specific extension values.
    Value::Object extension;
    /// Stamp PNG replacement; absent preserves the appearance, empty restores a native stamp.
    std::optional<std::vector<std::uint8_t>> stampImage;
};

/// Annotation data exchanged between the host and worker.
struct Annotation {
    /// Annotation subtype.
    AnnotationType subtype = AnnotationType::Text;
    /// Stable annotation UUID when the source provides one.
    std::string uuid;
    /// Left bound normalized to the page.
    double x0 = 0;
    /// Top bound normalized to the page.
    double y0 = 0;
    /// Right bound normalized to the page.
    double x1 = 0;
    /// Bottom bound normalized to the page.
    double y1 = 0;
    /// Annotation text contents.
    std::string contents;
    /// Annotation author.
    std::string author;
    /// Creation timestamp, when available.
    Timestamp creationDate;
    /// Last-modification timestamp, when available.
    Timestamp modificationDate;
    /// ARGB color, including annotation opacity in the high byte.
    std::uint32_t color = 0xffffffffU;
    /// Annotation flag bits from AnnotationFlag.
    std::int32_t flags = 0;
    /// Subtype-specific geometry and style values.
    AnnotationExtras extras;
    /// Page-local index used while extracting native annotations.
    std::int32_t nativeIndex = -1;
    /// Stable identity inside the open PDF xref, independent of page caches.
    std::int32_t pdfObjectNumber = -1;
    /// Session-local handle used by later annotation mutations.
    std::string handle;
};

/// Optional destination position within a page.
struct Viewport {
    /// Bit indicating that normalizedX is present in the destination.
    static constexpr std::uint8_t CoordinateX = 1U << 0;
    /// Bit indicating that normalizedY is present in the destination.
    static constexpr std::uint8_t CoordinateY = 1U << 1;

    /// Destination page index, or -1 when the destination is unresolved.
    std::int32_t page = -1;
    /// Optional normalized horizontal destination coordinate.
    double normalizedX = 0;
    /// Optional normalized vertical destination coordinate.
    double normalizedY = 0;
    /// Combination of CoordinateX and CoordinateY describing present coordinates.
    std::uint8_t coordinateMask = 0;
};

/// External URI, resolved viewport, or named internal target.
/// A nonempty URI with external=false and valid=false is an unresolved internal target.
struct ResolvedLink {
    /// True when uri should be opened outside the current document.
    bool external = false;
    /// External URI or the original unresolved link target.
    std::string uri;
    /// Internal destination, when one was resolved.
    Viewport viewport;
    /// Whether the target was resolved successfully.
    bool valid = false;
};

/// A normalized clickable page rectangle and its target.
struct Link {
    /// Normalized left edge.
    double left = 0;
    /// Normalized top edge.
    double top = 0;
    /// Normalized right edge.
    double right = 0;
    /// Normalized bottom edge.
    double bottom = 0;
    /// Link destination or external URI.
    ResolvedLink target;
};

/// Font technology reported by the document engine.
enum class FontType : std::int32_t {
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
};

/// Embedding state of a document font.
enum class FontEmbedType : std::int32_t {
    NotEmbedded = 0,
    EmbeddedSubset = 1,
    FullyEmbedded = 2,
};

/// Font metadata reported for a document or page.
struct Font {
    /// Font name reported by the document engine.
    std::string name;
    /// Embedded font file name, when available.
    std::string file;
    /// Font technology.
    FontType type = FontType::Unknown;
    /// Font embedding state.
    FontEmbedType embedType = FontEmbedType::NotEmbedded;
};

/// Embedded document attachment and bounded-content status.
struct EmbeddedFile {
    /// Attachment filename.
    std::string name;
    /// Attachment description, when available.
    std::string description;
    /// Declared or discovered byte size, or -1 when unknown.
    std::int64_t size = -1;
    /// Creation timestamp, when available.
    Timestamp creationDate;
    /// Last-modification timestamp, when available.
    Timestamp modificationDate;
    /// Attachment bytes; empty when content was not buffered.
    std::vector<std::uint8_t> data;
    /// True when the attachment was intentionally not fully buffered.
    bool contentTooLarge = false;
};

/// Physical page dimensions and optional presentation metadata.
struct PageGeometry {
    /// Page width in PDF points.
    double widthPoints = 0;
    /// Page height in PDF points.
    double heightPoints = 0;
    /// Presentation duration in seconds, or -1 when not specified.
    double duration = -1;
    /// Format-provided page label, if available.
    std::string label;
};

/// Supported EPUB layout paper sizes.
enum class EpubPageSize : std::uint8_t { B5, A5, SixByNine, Letter, A3 };

/// Supported EPUB layout font families.
enum class EpubFontFamily : std::uint8_t { Default, Serif, SansSerif, Monospace };

/// EPUB body line-height presets.
enum class EpubLineSpacing : std::uint8_t { Dense, Normal, Sparse };

using ::paperbox::limit::MaxEpubCustomCssCharacters;

/// User-controlled EPUB reflow and styling settings.
struct EpubLayoutSettings {
    /// Base font size in points.
    std::int32_t fontSize = 11;
    /// Body line-height preset.
    EpubLineSpacing lineSpacing = EpubLineSpacing::Normal;
    /// Target paper size used by EPUB pagination.
    EpubPageSize pageSize = EpubPageSize::B5;
    /// Default family used when EPUB content does not select one.
    EpubFontFamily fontFamily = EpubFontFamily::Default;
    /// Whether to ignore the ebook's built-in stylesheet.
    bool ignoreBuiltinCss = false;
    /// Base64-encoded UTF-8 CSS supplied by the caller.
    std::string customCssBase64;
};

/// Idle-trim aggressiveness levels for the worker's memory trim on idle.
/// Higher levels trim sooner and evict more of the MuPDF store.
struct IdleTrimLevel {
    /// Disable idle trimming.
    static constexpr std::int32_t Off = 0;
    /// Trim only clearly idle resources.
    static constexpr std::int32_t Conservative = 1;
    /// Balance responsiveness and memory use.
    static constexpr std::int32_t Balanced = 2;
    /// Trim sooner and evict more resources.
    static constexpr std::int32_t Aggressive = 3;
};

/// Viewing palettes shared by all document formats.
enum class DocumentTheme : std::uint8_t { Default, Twilight, Dusk, Dark };

/// Rendering and layout settings shared by document engines.
struct DocumentSettings {
    /// MuPDF graphics antialiasing level.
    std::int32_t graphicsAntialiasing = 8;
    /// MuPDF text antialiasing level.
    std::int32_t textAntialiasing = 8;
    /// Image quality setting selected by the caller.
    std::int32_t imageQuality = 0;
    /// Whether images should be interpolated while rendering.
    bool interpolateImages = true;
    /// Maximum document-engine cache size in bytes.
    std::int64_t memoryCacheBytes = 64ULL * 1024ULL * 1024ULL;
    /// Idle-trim aggressiveness, one of IdleTrimLevel::*.
    std::int32_t idleTrimAggressiveness = IdleTrimLevel::Balanced;
    /// Opaque page background as 0xRRGGBB.
    std::uint32_t paperColorRgb = 0xFFFFFF;
    /// EPUB reflow and styling settings.
    EpubLayoutSettings epub;
    /// Whether the PDF engine may execute embedded form JavaScript.
    bool formJavaScriptEnabled = false;
    /// Simulate PDF overprinting when rasterizing pages for viewing.
    bool overprintSimulation = false;
    /// Viewing-only palette; exports, printing, and OCR retain original colors.
    DocumentTheme documentTheme = DocumentTheme::Default;
};

/// Operations supported by the current document.
struct DocumentCapabilities {
    /// Whether the document can save changes.
    bool saveChanges = false;
    /// Whether PDF annotations can be edited.
    bool editAnnotations = false;
    /// Whether the document can be signed.
    bool sign = false;
    /// Whether PDF optional-content layers are available.
    bool layers = false;
};

/// Document metadata values and basic document identity.
struct DocumentMetadata {
    /// Format-specific name and value pairs. Unavailable keys may be omitted.
    std::map<std::string, std::string, std::less<>> values;
    /// Number of pages in the document.
    std::int32_t pageCount = 0;
    /// MIME type of the active document.
    std::string mimeType;
    /// Operations supported by the active document.
    DocumentCapabilities capabilities;
};

/// Hierarchical outline entry with an optional destination and children.
struct OutlineNode {
    /// Outline entry title.
    std::string title;
    /// Whether the entry is initially expanded.
    bool open = false;
    /// Destination associated with the entry.
    ResolvedLink link;
    /// Nested outline entries.
    std::vector<OutlineNode> children;
};

/// Public-key algorithm of a certificate. The numeric values deliberately match
/// Okular's CertificateInfo::PublicKeyType so conversion stays a plain cast.
enum class PublicKeyAlgorithm : std::int32_t {
    Rsa = 0,
    Dsa = 1,
    Ec = 2,
    Unknown = 3,
};

/// Certificate data and trust-independent cryptographic metadata.
struct Certificate {
    /// True when no certificate was available.
    bool null = true;
    /// X.509 certificate version.
    std::int32_t version = 0;
    /// DER-encoded serial number.
    std::vector<std::uint8_t> serialNumber;
    /// Issuer common name.
    std::string issuerCommonName;
    /// Issuer distinguished name.
    std::string issuerDistinguishedName;
    /// Issuer email address.
    std::string issuerEmail;
    /// Issuer organization.
    std::string issuerOrganization;
    /// Subject common name.
    std::string subjectCommonName;
    /// Subject distinguished name.
    std::string subjectDistinguishedName;
    /// Subject email address.
    std::string subjectEmail;
    /// Subject organization.
    std::string subjectOrganization;
    /// Certificate nickname in the source store.
    std::string nickname;
    /// Start of the certificate validity period.
    Timestamp validityStart;
    /// End of the certificate validity period.
    Timestamp validityEnd;
    /// X.509 key-usage bits.
    std::uint32_t keyUsage = 0;
    /// DER-encoded public-key bits.
    std::vector<std::uint8_t> publicKey;
    /// PublicKeyAlgorithm value for the public key.
    std::int32_t publicKeyType = 0;
    /// Public-key strength in bits.
    std::int32_t publicKeyStrength = 0;
    /// Whether the certificate is self-signed.
    bool selfSigned = false;
    /// Complete DER-encoded certificate.
    std::vector<std::uint8_t> der;
};

/// Result of validating a digital signature's cryptographic contents.
enum class SignatureStatus : std::int32_t {
    Unknown = 0,
    Valid = 1,
    Invalid = 2,
    DigestMismatch = 3,
    DecodingError = 4,
    GenericError = 5,
    NotFound = 6,
    NotVerified = 7,
};

/// Trust state of the certificate associated with a signature.
enum class CertificateStatus : std::int32_t {
    Unknown = 0,
    Trusted = 1,
    UntrustedIssuer = 2,
    UnknownIssuer = 3,
    Revoked = 4,
    Expired = 5,
    GenericError = 6,
    NotVerified = 7,
    VerificationInProgress = 8,
};

/// Digest algorithm identified in a signature's CMS payload.
enum class HashAlgorithm : std::int32_t {
    Unknown = 0,
    Md2 = 1,
    Md5 = 2,
    Sha1 = 3,
    Sha256 = 4,
    Sha384 = 5,
    Sha512 = 6,
    Sha224 = 7,
};

/// Outcome of a signing operation.
enum class SigningResult : std::int32_t {
    Success = 0,
    GenericError = 1,
    FieldAlreadySigned = 2,
    KeyMissing = 3,
    WriteFailed = 4,
    UserCancelled = 5,
    BadPassphrase = 6,
};

/// Signature widget metadata and validation results for one page.
struct SignatureField {
    /// Page containing the signature widget.
    std::int32_t page = -1;
    /// PDF object number of the widget annotation.
    std::int32_t objectNumber = -1;
    /// Partial field name.
    std::string partialName;
    /// Fully qualified field name.
    std::string fullyQualifiedName;
    /// Whether the field is read-only.
    bool readOnly = false;
    /// Whether the widget is visible.
    bool visible = true;
    /// Signer display name.
    std::string signerName;
    /// Signer certificate subject distinguished name.
    std::string signerSubjectDn;
    /// Signing reason.
    std::string reason;
    /// Signing location.
    std::string location;
    /// Timestamp recorded in the signature.
    Timestamp signingTime;
    /// Signature sub-filter name.
    std::string subFilter;
    /// Normalized left edge of the signature widget.
    double left = 0;
    /// Normalized top edge of the signature widget.
    double top = 0;
    /// Normalized right edge of the signature widget.
    double right = 0;
    /// Normalized bottom edge of the signature widget.
    double bottom = 0;
    /// Cryptographic validation result for the signature.
    SignatureStatus signatureStatus = SignatureStatus::Unknown;
    /// Certificate trust result using current-time validation rules.
    CertificateStatus certificateStatus = CertificateStatus::Unknown;
    /// Certificate status at the signing time.
    CertificateStatus certificateStatusAtSigningTime = CertificateStatus::Unknown;
    /// Current certificate status.
    CertificateStatus certificateStatusCurrent = CertificateStatus::Unknown;
    /// Time at which the current certificate status was evaluated.
    Timestamp certificateValidationTime;
    /// Whether a trusted signing timestamp is present.
    bool hasTrustedTimestamp = false;
    /// Digest algorithm identified in the CMS payload.
    HashAlgorithm hashAlgorithm = HashAlgorithm::Unknown;
    /// Signer certificate details.
    Certificate certificate;
    /// Two offset and length pairs in source-file bytes, when available.
    std::vector<std::int64_t> byteRange;
    /// DER-encoded CMS signature contents, when available.
    std::vector<std::uint8_t> cmsSignature;
    /// Whether the signature's byte ranges cover the complete document.
    bool signsTotalDocument = true;
    /// Whether the field contains a signature value rather than an empty widget.
    bool signedField = false;
};

/// Page rectangle normalized to [0, 1], with x increasing right and y increasing down from the top-left.
struct NormalizedRect {
    /// Left edge normalized to the page.
    double left = 0;
    /// Top edge normalized to the page.
    double top = 0;
    /// Right edge normalized to the page.
    double right = 0;
    /// Bottom edge normalized to the page.
    double bottom = 0;
};

/// Widget type represented by a form field.
enum class FormFieldType : std::uint8_t {
    Text,
    CheckBox,
    RadioButton,
    ComboBox,
    ListBox,
    PushButton,
};

/// Action performed by a push button form field.
enum class FormPushButtonAction : std::uint8_t {
    None,
    Reset,
    JavaScript,
};

/// Form widget metadata and its current value state.
struct FormField {
    /// Opaque handle for updates in the current open document.
    std::string handle;
    /// Page containing the widget.
    std::int32_t page = -1;
    /// PDF object number of the widget annotation.
    std::int32_t pdfObjectNumber = -1;
    /// PDF object number of the logical field object.
    std::int32_t fieldObjectNumber = -1;
    /// Widget type.
    FormFieldType type = FormFieldType::Text;

    /// Partial field name.
    std::string partialName;
    /// User-interface field name.
    std::string uiName;
    /// Fully qualified field name.
    std::string fullyQualifiedName;
    /// Radio-button or checkbox group name.
    std::string groupName;
    /// Normalized widget rectangle.
    NormalizedRect rectangle;

    /// Whether the field accepts updates.
    bool readOnly = false;
    /// Whether the widget is visible.
    bool visible = true;
    /// Whether the widget is printable.
    bool printable = false;

    /// Text field attributes.
    std::string text;
    /// Maximum text length, or zero when unrestricted.
    int maximumLength = 0;
    /// Whether the text field accepts multiple lines.
    bool multiline = false;
    /// Whether the text field masks its value.
    bool password = false;
    /// Optional input-format hint extracted without executing field scripts.
    std::string formatHint;

    /// Button (CheckBox / RadioButton) attributes.
    bool checked = false;
    /// Export value associated with the checked state.
    std::string onState;
    /// Whether a selected radio button can be toggled off.
    bool noToggleToOff = false;
    /// Whether radio buttons in the group update together.
    bool radiosInUnison = false;

    /// Push button attributes.
    std::string buttonCaption;
    /// Action performed when the push button is activated.
    FormPushButtonAction pushButtonAction = FormPushButtonAction::None;

    /// Choice (ComboBox / ListBox) attributes.
    std::vector<std::string> choices;
    /// Export values corresponding to choices.
    std::vector<std::string> exportValues;
    /// Selected zero-based choice indices.
    std::vector<int> currentChoices;
    /// Whether a combo box accepts custom text.
    bool editableCombo = false;
    /// Whether multiple choices can be selected.
    bool multiSelect = false;
};

/// Text assigned to a text or editable combo-box field.
struct FormTextValue {
    /// Text assigned to the field.
    std::string text;
};

/// Checked state assigned to a checkbox or radio-button field.
struct FormCheckValue {
    /// Desired checked state.
    bool checked = false;
};

/// Selected zero-based choice indices assigned to a list or combo field.
struct FormChoiceSelection {
    /// Selected zero-based choice indices.
    std::vector<int> selectedIndices;
};

/// Custom text assigned to an editable combo-box field.
struct FormChoiceCustomText {
    /// Custom text assigned to an editable combo box.
    std::string text;
};

/// Type-safe value accepted by a form update request.
using FormValue = std::variant<FormTextValue, FormCheckValue, FormChoiceSelection, FormChoiceCustomText>;

/// Request to replace the value of a form field identified by handle.
struct FormUpdateRequest {
    /// Field handle from FormField::handle.
    std::string handle;
    /// Value appropriate for the field type.
    FormValue value;
};

/// Request to reset a form field identified by handle.
struct FormResetRequest {
    /// Field handle from FormField::handle.
    std::string handle;
};

/// Activates a JavaScript push button identified by its worker field handle.
struct FormButtonClickRequest {
    /// Field handle from FormField::handle.
    std::string handle;
};

/// Value of a form field returned after an update.
struct FormFieldState {
    /// Field handle from FormField::handle.
    std::string handle;
    /// Canonical value after the update.
    FormValue value;
};

/// Fields and pages affected by a form update.
struct FormUpdateResponse {
    /// Canonical values after the update, including changes to related fields.
    std::vector<FormFieldState> affectedFields;
    /// Zero-based pages whose rendered contents may need refreshing.
    std::vector<int> affectedPages;
};

/// Initial page snapshot. Document-wide link extraction can finish asynchronously.
struct PageInfo {
    /// Zero-based page index.
    std::int32_t number = 0;
    /// Page geometry.
    PageGeometry geometry;
    /// Native annotations on the page.
    std::vector<Annotation> annotations;
    /// Signature widgets and validation results.
    std::vector<SignatureField> signatureFields;
    /// Links extracted with the initial page snapshot.
    std::vector<Link> links;
    /// Form widgets on the page.
    std::vector<FormField> formFields;
};

/// Notification payload containing links for one page.
struct PageLinks {
    /// Zero-based page index.
    std::int32_t page = -1;
    /// Links extracted for the page.
    std::vector<Link> links;
};

/// Opaque handle for a previously extracted annotation.
struct AnnotationHandle {
    /// Session-local annotation handle value.
    std::string value;
};

/// Document formats supported by the worker.
enum class DocumentType : std::uint8_t { Pdf = 0, Epub = 1, Mobi = 2, Kindle = 3, Xps = 4, Unknown = 255 };

/// Returns whether the format uses reflowable EPUB-style layout.
inline bool isReflowableDocument(DocumentType type) noexcept
{
    return type == DocumentType::Epub || type == DocumentType::Mobi || type == DocumentType::Kindle;
}

namespace detail {

/// MIME type entries used by documentTypeToMime() and documentTypeFromMime().
struct DocumentMimeType {
    /// Document format mapped by the entry.
    DocumentType type;
    /// Canonical MIME type for the format.
    std::string_view canonical;
    /// Additional accepted MIME type aliases.
    std::array<std::string_view, 2> aliases { };
};

inline constexpr std::array DocumentMimeTypes {
    DocumentMimeType { DocumentType::Epub, "application/epub+zip" },
    DocumentMimeType { DocumentType::Mobi, "application/x-mobipocket-ebook" },
    DocumentMimeType { DocumentType::Kindle, "application/vnd.amazon.mobi8-ebook", { "application/x-mobi8-ebook" } },
    DocumentMimeType { DocumentType::Pdf, "application/pdf", { "application/x-pdf" } },
    DocumentMimeType { DocumentType::Xps, "application/vnd.ms-xpsdocument", { "application/xps", "application/oxps" } },
};

} // namespace detail

/// Converts a document type to its canonical MIME type.
inline std::string documentTypeToMime(DocumentType type)
{
    for (const auto& entry : detail::DocumentMimeTypes) {
        if (entry.type == type)
            return std::string(entry.canonical);
    }
    return "application/octet-stream";
}

/// Converts a canonical MIME type or accepted alias to a document type.
inline DocumentType documentTypeFromMime(const std::string& mime)
{
    if (mime.empty())
        return DocumentType::Unknown;
    for (const auto& entry : detail::DocumentMimeTypes) {
        if (mime == entry.canonical)
            return entry.type;
        for (const auto alias : entry.aliases) {
            if (mime == alias)
                return entry.type;
        }
    }
    return DocumentType::Unknown;
}

/// Pixel crop within the full render dimensions, measured from the top-left.
struct RenderTile {
    /// Left offset within the full render.
    std::int32_t x = 0;
    /// Top offset within the full render.
    std::int32_t y = 0;
    /// Tile width in pixels.
    std::int32_t width = 0;
    /// Tile height in pixels.
    std::int32_t height = 0;
};

/// Row kinds in the default PDF optional-content configuration.
enum class LayerType : std::uint8_t { Label, CheckBox, RadioButton };

/// One row in the layer tree, with nesting indicated by depth.
struct LayerEntry {
    /// Entry ID within the layer snapshot.
    std::int32_t id = -1;
    /// Nesting depth in the layer tree.
    std::int32_t depth = 0;
    /// Display name.
    std::string name;
    /// Row type.
    LayerType type = LayerType::Label;
    /// Whether the layer is selected.
    bool selected = false;
    /// Whether the layer selection is locked.
    bool locked = false;
};

/// Changes an entry from the layer snapshot identified by generation.
struct SetLayerRequest {
    /// Generation of the layer snapshot being changed.
    std::uint64_t generation = 0;
    /// Entry ID to change.
    std::int32_t id = -1;
    /// Desired selection state.
    bool selected = false;
};

/// Current layer rows in display order. Retain generation for selection requests.
struct LayersResponse {
    /// Snapshot generation retained for selection requests.
    std::uint64_t generation = 0;
    /// Layer rows in display order.
    std::vector<LayerEntry> entries;
};

/// Elements rendered into the signature appearance stream (bitmask).
enum class SignatureElement : std::uint8_t {
    Labels = 1 << 0, // "Digitally signed by", "DN:", "Date:" prefixes
    DistinguishedName = 1 << 1,
    Date = 1 << 2,
    TextName = 1 << 3, // signer nickname as a text line
    GraphicName = 1 << 4, // signer common name as the left graphic text
    Logo = 1 << 5,
    Location = 1 << 6,
};

/// All appearance elements enabled.
inline constexpr std::uint8_t SignatureElementDefault = static_cast<std::uint8_t>(SignatureElement::Labels)
    | static_cast<std::uint8_t>(SignatureElement::DistinguishedName) | static_cast<std::uint8_t>(SignatureElement::Date)
    | static_cast<std::uint8_t>(SignatureElement::TextName) | static_cast<std::uint8_t>(SignatureElement::GraphicName)
    | static_cast<std::uint8_t>(SignatureElement::Logo) | static_cast<std::uint8_t>(SignatureElement::Location);

/// Simple profile: signer name, reason, and time only. Location remains
/// available as signature metadata but is omitted from the appearance.
inline constexpr std::uint8_t SignatureElementSimple =
    static_cast<std::uint8_t>(SignatureElement::TextName) | static_cast<std::uint8_t>(SignatureElement::Date);

/// Visual signature content configured by the caller and rendered by the worker.
struct SignatureAppearance {
    /// Bitmask of SignatureElement values included in the appearance stream.
    std::uint8_t elements = SignatureElementDefault;
    /// Reason text included in the signature dictionary and appearance.
    std::string reason;
    /// Embedded in /Location regardless of whether the Location element is rendered.
    std::string location;
    /// Signing timestamp (epoch seconds) shared by /M and the appearance; 0 = worker uses time(NULL).
    std::int64_t signingEpochSeconds = 0;
    /// Pre-formatted appearance date ("Sep 7, 2026 13:14 CDT"); empty = worker-side fallback format.
    std::string signingDisplayDate;
    /// Background image PNG bytes; empty = no graphic.
    std::vector<std::uint8_t> backgroundImage;
    /// Draw a 1px border around the signature box.
    bool drawBorder = false;
    /// Optional PNG watermark behind signature text; mutually exclusive with Logo.
    std::vector<std::uint8_t> emblemImage { };
};

/// Links delivered with a render. A zero generation means no link metadata was delivered.
struct RenderLinks {
    /// Link snapshot generation, or zero when no metadata was delivered.
    std::uint64_t generation = 0;
    /// Links extracted for the rendered region.
    std::vector<Link> links;
    /// Link extraction may fail while the rendered frame remains usable.
    std::string error;
};

/// Input to a caller-owned CMS signer. Transport correlation stays private.
struct SigningInput {
    /// NSS certificate nickname selected for signing.
    std::string certificateNickname;
    /// SHA-256 digest of the byte range that must be signed.
    std::array<std::uint8_t, 32> digest { };
};

/// Signing options; output descriptor transfer is owned by the host.
struct SignOptions {
    /// Page containing the signature widget.
    std::int32_t page = -1;
    /// Normalized widget rectangle for a new signature field.
    NormalizedRect rectangle;
    /// Certificate nickname used to select the signing key.
    std::string certificateNickname;
    /// Subject common name used for display and validation.
    std::string certificateSubjectCommonName;
    /// Existing widget object number, or a negative value to create a widget.
    std::int32_t existingFieldObjectNumber = -1;
    /// Appearance and metadata rendered into the signature widget.
    SignatureAppearance appearance;
};

/// Signing status returned after the worker processes a sign request.
struct SignResponse {
    /// Outcome of the signing operation.
    SigningResult result = SigningResult::Success;
    /// Human-readable failure details or signing diagnostics.
    std::string details;
};

} // namespace paperbox::model

#endif // PAPERBOX_MODEL_TYPES_HPP
