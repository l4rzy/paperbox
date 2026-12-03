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
    using Object = std::map<std::string, Value, std::less<>>;
    using Bytes = std::vector<std::uint8_t>;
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
    /// Page text extraction uses device pixels at the requested DPI.
    /// OCR and its cache use normalized page coordinates.
    double left = 0, top = 0, right = 0, bottom = 0;
    /// Marks the final box generated from a source text line.
    bool endOfLine = false;
};

/// Outcome of an OCR request.
enum class OcrStatus : std::uint8_t { Success, Cancelled, Failed, Unavailable };

/// OCR status and text boxes normalized to the page, with a top-left origin.
struct OcrResult {
    OcrStatus status = OcrStatus::Failed;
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
    double x = 0, y = 0;
};

/// Four-corner quadrilateral stored in clockwise page order.
struct Quad {
    Point upperLeft, upperRight, lowerRight, lowerLeft;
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
    std::string icon;
    std::string fontName;
    double fontSize = 0;
    std::uint32_t textColor = 0;
    double borderWidth = 0;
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
    std::optional<AnnotationAppearance> appearance;
    std::optional<double> borderWidth;
    std::optional<std::uint32_t> interiorColor;
    std::optional<AnnotationIntent> intent;
    std::optional<AnnotationLineEnding> firstLineEnding;
    std::optional<AnnotationLineEnding> lastLineEnding;
    std::optional<bool> closed;
};

/// Geometry and extension data specific to an annotation subtype.
struct AnnotationExtras {
    std::vector<Point> points;
    std::vector<Quad> quads;
    std::vector<std::vector<Point>> inkPaths;
    std::vector<Point> callout;
    AnnotationStyle style;
    bool caretSymbolP = false;
    Value::Object extension;
    /// Stamp PNG replacement; absent preserves the appearance, empty restores a native stamp.
    std::optional<std::vector<std::uint8_t>> stampImage;
};

/// Annotation data exchanged between the host and worker.
struct Annotation {
    AnnotationType subtype = AnnotationType::Text;
    std::string uuid;
    /// Normalized page bounds in the inclusive [0, 1] range.
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::string contents, author;
    Timestamp creationDate, modificationDate;
    /// ARGB color, including annotation opacity in the high byte.
    std::uint32_t color = 0xffffffffU;
    std::int32_t flags = 0;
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
    double left = 0, top = 0, right = 0, bottom = 0;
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
    std::string name;
    std::string file;
    FontType type = FontType::Unknown;
    FontEmbedType embedType = FontEmbedType::NotEmbedded;
};

/// Embedded document attachment and bounded-content status.
struct EmbeddedFile {
    std::string name;
    std::string description;
    /// Declared or discovered byte size, or -1 when unknown.
    std::int64_t size = -1;
    Timestamp creationDate;
    Timestamp modificationDate;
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
enum class EpubPageSize : std::uint8_t { B5, A5, SixByNine, Letter };

/// Supported EPUB layout font families.
enum class EpubFontFamily : std::uint8_t { Default, Serif, SansSerif, Monospace };

/// EPUB body line-height presets.
enum class EpubLineSpacing : std::uint8_t { Dense, Normal, Sparse };

using ::paperbox::limit::MaxEpubCustomCssCharacters;

/// User-controlled EPUB reflow and styling settings.
struct EpubLayoutSettings {
    /// Base font size in points.
    std::int32_t fontSize = 11;
    EpubLineSpacing lineSpacing = EpubLineSpacing::Normal;
    /// Target paper size used by EPUB pagination.
    EpubPageSize pageSize = EpubPageSize::B5;
    /// Default family used when EPUB content does not select one.
    EpubFontFamily fontFamily = EpubFontFamily::Default;
    bool ignoreBuiltinCss = false;
    /// Base64-encoded UTF-8 CSS supplied by the caller.
    std::string customCssBase64;
};

/// Idle-trim aggressiveness levels for the worker's memory trim on idle.
/// Higher levels trim sooner and evict more of the MuPDF store.
struct IdleTrimLevel {
    static constexpr std::int32_t Off = 0;
    static constexpr std::int32_t Conservative = 1;
    static constexpr std::int32_t Balanced = 2;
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
    bool saveChanges = false;
    bool editAnnotations = false;
    bool sign = false;
    bool layers = false;
};

/// Document metadata values and basic document identity.
struct DocumentMetadata {
    /// Format-specific name and value pairs. Unavailable keys may be omitted.
    std::map<std::string, std::string, std::less<>> values;
    std::int32_t pageCount = 0;
    std::string mimeType;
    DocumentCapabilities capabilities;
};

/// Hierarchical outline entry with an optional destination and children.
struct OutlineNode {
    std::string title;
    bool open = false;
    ResolvedLink link;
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
    std::int32_t version = 0;
    std::vector<std::uint8_t> serialNumber;
    std::string issuerCommonName;
    std::string issuerDistinguishedName;
    std::string issuerEmail;
    std::string issuerOrganization;
    std::string subjectCommonName;
    std::string subjectDistinguishedName;
    std::string subjectEmail;
    std::string subjectOrganization;
    std::string nickname;
    Timestamp validityStart;
    Timestamp validityEnd;
    std::uint32_t keyUsage = 0;
    std::vector<std::uint8_t> publicKey;
    std::int32_t publicKeyType = 0;
    std::int32_t publicKeyStrength = 0;
    bool selfSigned = false;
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
    std::string partialName;
    std::string fullyQualifiedName;
    bool readOnly = false;
    bool visible = true;
    std::string signerName;
    std::string signerSubjectDn;
    std::string reason;
    std::string location;
    Timestamp signingTime;
    std::string subFilter;
    double left = 0, top = 0, right = 0, bottom = 0;
    SignatureStatus signatureStatus = SignatureStatus::Unknown;
    CertificateStatus certificateStatus = CertificateStatus::Unknown;
    CertificateStatus certificateStatusAtSigningTime = CertificateStatus::Unknown;
    CertificateStatus certificateStatusCurrent = CertificateStatus::Unknown;
    /// Time at which the current certificate status was evaluated.
    Timestamp certificateValidationTime;
    bool hasTrustedTimestamp = false;
    HashAlgorithm hashAlgorithm = HashAlgorithm::Unknown;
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
    double left = 0, top = 0, right = 0, bottom = 0;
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
    FormFieldType type = FormFieldType::Text;

    std::string partialName;
    std::string uiName;
    std::string fullyQualifiedName;
    std::string groupName;
    NormalizedRect rectangle;

    bool readOnly = false;
    bool visible = true;
    bool printable = false;

    /// Text field attributes.
    std::string text;
    int maximumLength = 0;
    bool multiline = false;
    bool password = false;
    /// Optional input-format hint extracted without executing field scripts.
    std::string formatHint;

    /// Button (CheckBox / RadioButton) attributes.
    bool checked = false;
    std::string onState;
    bool noToggleToOff = false;
    bool radiosInUnison = false;

    /// Push button attributes.
    std::string buttonCaption;
    FormPushButtonAction pushButtonAction = FormPushButtonAction::None;

    /// Choice (ComboBox / ListBox) attributes.
    std::vector<std::string> choices;
    std::vector<std::string> exportValues;
    std::vector<int> currentChoices;
    bool editableCombo = false;
    bool multiSelect = false;
};

/// Text assigned to a text or editable combo-box field.
struct FormTextValue {
    std::string text;
};

/// Checked state assigned to a checkbox or radio-button field.
struct FormCheckValue {
    bool checked = false;
};

/// Selected zero-based choice indices assigned to a list or combo field.
struct FormChoiceSelection {
    std::vector<int> selectedIndices;
};

/// Custom text assigned to an editable combo-box field.
struct FormChoiceCustomText {
    std::string text;
};

/// Type-safe value accepted by a form update request.
using FormValue = std::variant<FormTextValue, FormCheckValue, FormChoiceSelection, FormChoiceCustomText>;

/// Request to replace the value of a form field identified by handle.
struct FormUpdateRequest {
    std::string handle;
    FormValue value;
};

/// Request to reset a form field identified by handle.
struct FormResetRequest {
    std::string handle;
};

/// Activates a JavaScript push button identified by its worker field handle.
struct FormButtonClickRequest {
    std::string handle;
};

/// Value of a form field returned after an update.
struct FormFieldState {
    std::string handle;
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
    PageGeometry geometry;
    std::vector<Annotation> annotations;
    std::vector<SignatureField> signatureFields;
    std::vector<Link> links;
    std::vector<FormField> formFields;
};

/// Notification payload containing links for one page.
struct PageLinks {
    std::int32_t page = -1;
    std::vector<Link> links;
};

/// Opaque handle for a previously extracted annotation.
struct AnnotationHandle {
    std::string value;
};

/// Document formats supported by the worker.
enum class DocumentType : std::uint8_t { Pdf = 0, Epub = 1, Mobi = 2, Kindle = 3, Xps = 4, Djvu = 5, Unknown = 255 };

inline bool isReflowableDocument(DocumentType type) noexcept
{
    return type == DocumentType::Epub || type == DocumentType::Mobi || type == DocumentType::Kindle;
}

namespace detail {

struct DocumentMimeType {
    DocumentType type;
    std::string_view canonical;
    std::array<std::string_view, 3> aliases{};
};

inline constexpr std::array DocumentMimeTypes{
    DocumentMimeType{
        DocumentType::Djvu, "image/vnd.djvu", {"image/vnd.djvu+multipage", "image/x-djvu", "image/x.djvu"}},
    DocumentMimeType{DocumentType::Epub, "application/epub+zip"},
    DocumentMimeType{DocumentType::Mobi, "application/x-mobipocket-ebook"},
    DocumentMimeType{DocumentType::Kindle, "application/vnd.amazon.mobi8-ebook", {"application/x-mobi8-ebook"}},
    DocumentMimeType{DocumentType::Pdf, "application/pdf", {"application/x-pdf"}},
    DocumentMimeType{DocumentType::Xps, "application/vnd.ms-xpsdocument", {"application/xps", "application/oxps"}},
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
    std::int32_t x = 0, y = 0, width = 0, height = 0;
};

/// Row kinds in the default PDF optional-content configuration.
enum class LayerType : std::uint8_t { Label, CheckBox, RadioButton };

/// One row in the layer tree, with nesting indicated by depth.
struct LayerEntry {
    std::int32_t id = -1;
    std::int32_t depth = 0;
    std::string name;
    LayerType type = LayerType::Label;
    bool selected = false;
    bool locked = false;
};

/// Changes an entry from the layer snapshot identified by generation.
struct SetLayerRequest {
    std::uint64_t generation = 0;
    std::int32_t id = -1;
    bool selected = false;
};

/// Current layer rows in display order. Retain generation for selection requests.
struct LayersResponse {
    std::uint64_t generation = 0;
    std::vector<LayerEntry> entries;
};

/// Elements rendered into the signature appearance stream (bitmask).
enum class SignatureElement : std::uint8_t {
    Labels = 1 << 0, // "Digitally signed by", "DN:", "Date:" prefixes
    DistinguishedName = 1 << 1,
    Date = 1 << 2,
    TextName = 1 << 3,    // signer nickname as a text line
    GraphicName = 1 << 4, // signer common name as the left graphic text
    Logo = 1 << 5,
    Location = 1 << 6,
};

inline constexpr std::uint8_t SignatureElementDefault =
    static_cast<std::uint8_t>(SignatureElement::Labels) |
    static_cast<std::uint8_t>(SignatureElement::DistinguishedName) | static_cast<std::uint8_t>(SignatureElement::Date) |
    static_cast<std::uint8_t>(SignatureElement::TextName) | static_cast<std::uint8_t>(SignatureElement::GraphicName) |
    static_cast<std::uint8_t>(SignatureElement::Logo) | static_cast<std::uint8_t>(SignatureElement::Location);

/// Simple profile: signer name, reason, and time only. Location remains
/// available as signature metadata but is omitted from the appearance.
inline constexpr std::uint8_t SignatureElementSimple =
    static_cast<std::uint8_t>(SignatureElement::TextName) | static_cast<std::uint8_t>(SignatureElement::Date);

/// Visual signature content configured by the caller and rendered by the worker.
struct SignatureAppearance {
    /// Bitmask of SignatureElement values included in the appearance stream.
    std::uint8_t elements = SignatureElementDefault;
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
    std::vector<std::uint8_t> emblemImage{};
};

/// Links delivered with a render. A zero generation means no link metadata was delivered.
struct RenderLinks {
    std::uint64_t generation = 0;
    std::vector<Link> links;
    /// Link extraction may fail while the rendered frame remains usable.
    std::string error;
};

/// Input to a caller-owned CMS signer. Transport correlation stays private.
struct SigningInput {
    /// NSS certificate nickname selected for signing.
    std::string certificateNickname;
    /// SHA-256 digest of the byte range that must be signed.
    std::array<std::uint8_t, 32> digest{};
};

/// Signing options; output descriptor transfer is owned by the host.
struct SignOptions {
    std::int32_t page = -1;
    NormalizedRect rectangle;
    std::string certificateNickname;
    std::string certificateSubjectCommonName;
    /// Existing widget object number, or a negative value to create a widget.
    std::int32_t existingFieldObjectNumber = -1;
    SignatureAppearance appearance;
};

/// Signing status returned after the worker processes a sign request.
struct SignResponse {
    SigningResult result = SigningResult::Success;
    std::string details;
};

} // namespace paperbox::model

#endif // PAPERBOX_MODEL_TYPES_HPP
