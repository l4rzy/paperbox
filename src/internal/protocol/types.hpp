// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef PAPERBOX_INTERNAL_PROTOCOL_TYPES_HPP
#define PAPERBOX_INTERNAL_PROTOCOL_TYPES_HPP

#include <cstdint>
#include <optional>
#include <paperbox/event.hpp>
#include <paperbox/model/export.hpp>
#include <paperbox/model/sandbox_status.hpp>
#include <paperbox/model/types.hpp>
#include <paperbox/ocr.hpp>
#include <paperbox/signing_provider.hpp>
#include <string>
#include <variant>
#include <vector>

namespace paperbox::internal::protocol {

using namespace ::paperbox::model;

/// Structured operation failure reported by the worker.
struct Error {
    ErrorCode code = ErrorCode::Internal;
    std::string operation;
    std::string message;
};

/// Pixel format used by shared-memory render frames.
inline constexpr std::uint32_t PixelFormatRgba8888 = 1;

/// Description of a rendered shared-memory frame.
struct RenderFrame {
    /// Identifier used to match a newly-created or transient frame with its
    /// FD-channel transfer. It is zero when an existing pooled slot is reused.
    std::uint64_t transferId = 0;
    /// Non-zero worker-owned reusable frame slot, or zero for a transient frame.
    std::uint64_t slotId = 0;
    /// Lease generation required to release a pooled slot.
    std::uint64_t leaseId = 0;
    /// Actual pixel dimensions and row stride in bytes. Dimensions can be
    /// lower than the request when the shared-memory frame budget is reached.
    std::int32_t width = 0, height = 0, stride = 0;
    /// PixelFormatRgba8888 for the current frame protocol.
    std::uint32_t format = PixelFormatRgba8888;
};

/// Identifier for a file transferred over the descriptor side channel.
struct FileTransfer {
    std::uint64_t transferId = 0;
};

/// Input supplied to the host for one CMS signing round trip.
struct SignInput {
    /// Identifier of the originating SignRequest.
    std::uint64_t jobId = 0;
    /// Nonce echoed by the signer to bind the response to this request.
    std::string nonce;
    SigningInput input;
};

/// Result returned by the host after one CMS signing round trip.
struct SignReply {
    /// Identifier and nonce copied from the corresponding SignInput.
    std::uint64_t jobId = 0;
    std::string nonce;
    CmsResult outcome;
};

/// Liveness and compatibility request sent when opening the worker session.
struct PingRequest {
    std::string compat;
};

/// Opens a transferred document and optionally supplies EPUB acceleration data.
struct OpenRequest {
    /// Input document descriptor received over the FD channel.
    FileTransfer file;
    /// Display name used for format detection and diagnostics.
    std::string displayName;
    /// Password supplied when opening an encrypted document.
    std::string password;
    /// Explicit document format selected by the caller.
    DocumentType documentType = DocumentType::Pdf;
    /// Optional cached EPUB layout accelerator.
    std::vector<std::uint8_t> epubAccelerator;
};

/// Closes the active document.
struct CloseRequest { };

/// Page render request, optionally restricted to a tile. A response may use a
/// lower raster resolution when the requested RGBA frame exceeds its limit.
struct RenderRequest {
    std::int32_t page = -1, width = 0, height = 0;
    std::optional<RenderTile> tile;
    std::uint64_t cancelTransferId = 0;
    bool includeLinks = false;
    std::uint64_t generation = 0;
};

/// Resolve one named destination in the current document/layout.
struct ResolveLinkRequest {
    std::string uri;
    std::uint64_t generation = 0;
};

struct ResolveLinkResponse {
    ResolvedLink target;
};

/// Releases a pooled render slot after the final QImage copy is destroyed.
struct ReleaseFrameSlotRequest {
    std::uint64_t slotId = 0;
    std::uint64_t leaseId = 0;
};

/// Requests text extraction at the specified device resolution.
struct TextBoxesRequest {
    std::int32_t page = -1;
    double dpiX = 0, dpiY = 0;
    bool skipAnnots = false;
};

/// Requests OCR for a transferred document page. Recognition always runs in
/// the background; the result is collected with a separate request.
struct OcrPageRequest {
    FileTransfer file;
    std::int32_t page = -1, dpi = ocr::BalancedDpi;
    std::string language;
};

/// Requests the result of a previously submitted OCR job.
struct OcrResultRequest {
    std::uint64_t jobId = 0;
};

/// Cancels all pending OCR jobs.
struct CancelOcrJobsRequest { };

/// Requests selected metadata keys from the open document.
struct MetadataRequest {
    std::vector<std::string> keys;
};

/// Requests the document outline.
struct SynopsisRequest {
    /// PDF-only fallback; embedded outlines always take precedence.
    bool generateFallback = false;
};

struct LayersRequest { };

/// Requests font metadata for a page.
struct FontsRequest {
    std::int32_t page = -1;
};

/// Requests all embedded files in the open document.
struct EmbeddedFilesRequest { };

/// Adds an annotation to a page.
struct AnnotationAddRequest {
    std::int32_t page = -1;
    Annotation annotation;
};

/// Annotation mutation request with its target page and identity.
struct AnnotationMutation {
    std::int32_t page = -1;
    AnnotationHandle handle;
    Annotation annotation;
    bool appearanceChanged = true;
};

/// Modifies an existing annotation.
struct AnnotationModifyRequest {
    AnnotationMutation mutation;
};

/// Removes an annotation identified by handle.
struct AnnotationRemoveRequest {
    std::int32_t page = -1;
    AnnotationHandle handle;
};

/// Updates the active document rendering and layout settings.
struct SettingsRequest {
    DocumentSettings settings;
};

struct OutputFormatsRequest { };

struct ExportRequest {
    FileTransfer output;
    FileTransfer input; // Nonzero only for background original-source export.
    ExportOptions options;
    bool asynchronous = false;
};

/// Creates or updates a PDF signature widget and requests CMS signing.
struct SignRequest {
    FileTransfer file;
    SignOptions options;
};

/// All request body alternatives supported by the worker protocol.
using RequestPayload = std::variant<PingRequest,
                                    OpenRequest,
                                    CloseRequest,
                                    RenderRequest,
                                    ReleaseFrameSlotRequest,
                                    TextBoxesRequest,
                                    OcrPageRequest,
                                    OcrResultRequest,
                                    CancelOcrJobsRequest,
                                    MetadataRequest,
                                    SynopsisRequest,
                                    FontsRequest,
                                    EmbeddedFilesRequest,
                                    AnnotationAddRequest,
                                    AnnotationModifyRequest,
                                    AnnotationRemoveRequest,
                                    SettingsRequest,
                                    OutputFormatsRequest,
                                    ExportRequest,
                                    SignRequest,
                                    SignReply,
                                    FormUpdateRequest,
                                    FormResetRequest,
                                    FormButtonClickRequest,
                                    LayersRequest,
                                    SetLayerRequest,
                                    ResolveLinkRequest>;

/// Correlated request envelope sent over the control channel.
struct RequestMessage {
    /// Non-zero identifier echoed by the matching response.
    std::uint64_t id = 0;
    /// One of the request payload alternatives listed in RequestPayload.
    RequestPayload payload;
};

/// Result of opening a document, including page data and EPUB acceleration.
struct OpenResponse {
    std::vector<PageInfo> pages;
    std::uint64_t linkGeneration = 0;
    std::vector<std::uint8_t> epubAccelerator;
};

/// Incremental page-link update associated with a document link generation.
struct PageLinksNotification {
    /// Generation used to discard updates from a previous document state.
    std::uint64_t generation = 0;
    std::vector<PageLinks> pages;
    /// True when one or more links could not be returned due to resource limits.
    bool resourceLimited = false;
    std::string error;
};

/// Render response carrying the shared-memory frame descriptor.
struct RenderResponse {
    RenderFrame frame;
    std::optional<RenderLinks> links;
};

struct OutputFormatsResponse {
    std::vector<OutputFormatInfo> formats;
};

/// Identifier of an asynchronous worker job.
struct JobResponse {
    std::uint64_t jobId = 0;
};

/// Text extraction response for one page.
struct TextBoxesResponse {
    std::vector<TextBox> boxes;
};

/// OCR response containing status and any recognized text boxes.
struct OcrResponse {
    OcrResult result;
};

/// Document metadata response.
struct MetadataResponse {
    DocumentMetadata metadata;
};

/// Document outline response.
struct OutlineResponse {
    std::vector<OutlineNode> nodes;
};

/// Font metadata response.
struct FontsResponse {
    std::vector<Font> fonts;
};

/// Embedded-file metadata and content response.
struct EmbeddedFilesResponse {
    std::vector<EmbeddedFile> files;
};

/// Handle assigned to a newly created annotation.
struct AnnotationResponse {
    AnnotationHandle handle;
};

/// Worker identity, process, sandbox and engine facts.
struct PingResponse {
    std::string compat;
    std::int64_t pid = 0;
    SandboxStatus sandbox;
    std::string engineVersion;
    bool systemMuPdf = false;
};

/// All successful response body alternatives supported by the worker protocol.
using ResponsePayload = std::variant<std::monostate,
                                     OpenResponse,
                                     RenderResponse,
                                     JobResponse,
                                     OutputFormatsResponse,
                                     TextBoxesResponse,
                                     OcrResponse,
                                     MetadataResponse,
                                     OutlineResponse,
                                     FontsResponse,
                                     EmbeddedFilesResponse,
                                     AnnotationResponse,
                                     PingResponse,
                                     SignResponse,
                                     FormUpdateResponse,
                                     LayersResponse,
                                     ResolveLinkResponse>;

struct ResponseMessage {
    /// Identifier matching the request that produced this response.
    std::uint64_t id = 0;
    /// Successful response payload; monostate is used for empty responses.
    ResponsePayload payload;
    /// Present when the request failed instead of producing a normal payload.
    std::optional<Error> error;
};

/// Uncorrelated event body alternatives sent outside request/response matching.
using NotificationPayload =
    std::variant<signal::OcrDoneEvent, PageLinksNotification, SignInput, signal::ExportProgressEvent>;

/// Event sent by the worker outside the request-response exchange.
struct NotificationMessage {
    NotificationPayload payload = signal::OcrDoneEvent { 0, -1 };
};

} // namespace paperbox::internal::protocol

#endif // PAPERBOX_INTERNAL_PROTOCOL_TYPES_HPP
