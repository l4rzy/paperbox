// SPDX-License-Identifier: GPL-3.0-or-later

#include <paperbox/client.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition))                                                                                              \
            throw std::runtime_error(std::to_string(__LINE__) + ": " #condition);                                      \
    } while (false)

namespace {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace Model = paperbox::model;
constexpr Model::RenderTile TestTile{36, 48, 72, 96};

paperbox::Result<paperbox::OpenedDocument> openDocument(paperbox::WorkerClient& client, const fs::path& file,
                                                        const paperbox::OpenOptions& options, bool fromMemory)
{
    if (fromMemory) {
        std::ifstream input(file, std::ios::binary);
        CHECK(input);
        const std::string data((std::istreambuf_iterator<char>(input)), {});
        return client.openData(std::as_bytes(std::span(data)), options);
    }
    return client.open(file, options);
}

paperbox::RenderedFrame render(paperbox::WorkerClient& client, int page, bool tiled,
                               Model::RenderLinks* links = nullptr)
{
    std::optional<Model::RenderTile> tile;
    if (tiled)
        tile = TestTile;
    auto result = client.renderAsync({page, 192, 240, tile, links != nullptr}).takeResult();
    if (!result)
        return {};
    if (links)
        *links = std::move(result->links);
    return std::move(result->frame);
}

void verifyAnnotationEdits(paperbox::WorkerClient& client)
{
    Model::Annotation note;
    note.x0 = 0.1;
    note.y0 = 0.1;
    note.x1 = 0.2;
    note.y1 = 0.2;
    note.contents = "Initial note";
    const auto handle = client.addAnnotation(0, note);
    CHECK(handle && !handle->value.empty());
    note.contents = "Updated note";
    const auto& id = handle->value;
    CHECK(client.modifyAnnotation(0, id, note, true));
    CHECK(client.removeAnnotation(0, id));
    CHECK(!client.removeAnnotation(0, id));
}

void verifyBackgroundExport(paperbox::WorkerClient& client, const fs::path& target, const Model::ExportOptions& options,
                            const fs::path& replacement)
{
    const auto id = client.submitExport(target, options);
    CHECK(id);
    CHECK(client.open(replacement));
    const auto deadline = std::chrono::steady_clock::now() + 20s;
    std::optional<paperbox::signal::ExportProgressEvent> completedExport;
    while (!completedExport && std::chrono::steady_clock::now() < deadline) {
        for (const auto& event : client.takeEvents())
            if (const auto* progress = std::get_if<paperbox::signal::ExportProgressEvent>(&event);
                progress && progress->done())
                completedExport = *progress;
        if (!completedExport)
            std::this_thread::sleep_for(10ms);
    }
    CHECK(completedExport && completedExport->jobId == *id);
    CHECK(completedExport->phase == Model::ExportPhase::Succeeded);
    CHECK(fs::file_size(target) > 0);
}

std::uint64_t checksum(std::span<const std::byte> bytes)
{
    std::uint64_t value = 14695981039346656037ULL;
    for (const auto byte : bytes)
        value = (value ^ std::to_integer<unsigned char>(byte)) * 1099511628211ULL;
    return value;
}

void inspectDocuments(paperbox::WorkerClient& client, const fs::path& fixtures)
{
    using Type = Model::DocumentType;
    struct Case {
        fs::path file;
        Type type;
        const char* mime;
    };
    const Case cases[]{
        {fixtures / "pdf/forms/application.pdf", Type::Pdf, "application/pdf"},
        {fixtures / "epub/linked.epub", Type::Epub, "application/epub+zip"},
        {fixtures / "mobi/toc-uncompressed.mobi", Type::Mobi, "application/x-mobipocket-ebook"},
        {fixtures / "mobi/sample.azw3", Type::Kindle, "application/vnd.amazon.mobi8-ebook"},
        {fixtures / "mobi/sample.kfx", Type::Kindle, "application/vnd.amazon.mobi8-ebook"},
        {fixtures / "xps/text-links.xps", Type::Xps, "application/vnd.ms-xpsdocument"},
#if PAPERBOX_TEST_DJVU
        {fixtures / "djvu/text.djvu", Type::Djvu, "image/vnd.djvu"},
#endif
    };
    struct Snapshot {
        int pageCount;
        double width, height;
        std::string text;
        std::size_t fonts, outlines, formats;
        std::uint64_t fullPixels, tilePixels;

        bool operator==(const Snapshot&) const = default;
    };
    for (const auto& row : cases) {
        std::optional<Snapshot> fileSnapshot;
        for (const bool fromMemory : {false, true}) {
            const auto opened = openDocument(client, row.file, {.type = row.type}, fromMemory);
            CHECK(opened);
            const auto& pages = opened->pages;
            const auto metadata = client.getDocumentInfo();
            CHECK(!pages.empty() && metadata.pageCount == static_cast<decltype(metadata.pageCount)>(pages.size()));
            CHECK(metadata.mimeType == row.mime);
            CHECK(pages.front().geometry.widthPoints > 0 && pages.front().geometry.heightPoints > 0);
            const auto boxes = client.extractPageText(0, 72, 72);
            CHECK(boxes && !boxes->empty());
            std::string text;
            for (const auto& box : *boxes)
                text += box.text;
            const auto fonts = client.fonts(0);
            const auto outline = client.synopsis(false);
            CHECK(outline);
            const auto formats = client.queryOutputFormats();
            CHECK(formats && formats->empty() == (row.type == Type::Djvu));
            CHECK(!render(client, -1, false));
            Model::RenderLinks links;
            const auto full = render(client, 0, false, &links);
            const auto tile = render(client, 0, true);
            CHECK(full.width() == 192 && full.height() == 240 && !full.pixels().empty());
            CHECK(tile.width() == 72 && tile.height() == 96 && !tile.pixels().empty());
            if (row.type == Type::Epub) {
                CHECK(links.error.empty());
                const auto found = std::find_if(links.links.begin(), links.links.end(), [](const auto& link) {
                    return !link.target.external && !link.target.uri.empty();
                });
                CHECK(found != links.links.end());
                CHECK(client.resolveLink(found->target.uri).valid);
                CHECK(!client.resolveLink("missing.xhtml").valid);
            }
            CHECK(client.close());
            CHECK(client.getDocumentInfo().pageCount == 0);
            CHECK(!full.pixels().empty() && !tile.pixels().empty());
            const Snapshot current{metadata.pageCount,
                                   pages.front().geometry.widthPoints,
                                   pages.front().geometry.heightPoints,
                                   std::move(text),
                                   fonts.size(),
                                   outline->size(),
                                   formats->size(),
                                   checksum(full.pixels()),
                                   checksum(tile.pixels())};
            if (fileSnapshot)
                CHECK(current == *fileSnapshot);
            else
                fileSnapshot = current;
            if (row.type == Type::Epub) {
                const auto profile = std::find_if(
                    formats->front().profiles.begin(), formats->front().profiles.end(),
                    [](const auto& entry) { return entry.id == Model::ExportProfileId::SourceWithReferences; });
                CHECK(profile != formats->front().profiles.end());
                CHECK(profile->cancellation == Model::ExportCancellation::DrainAndDiscard);
            }
        }
    }
}

void inspectDjvu(paperbox::WorkerClient& client, const fs::path& fixtures)
{
    constexpr auto type = Model::DocumentType::Djvu;
    const auto directory = fixtures / "djvu";
#if PAPERBOX_TEST_DJVU
    struct Case {
        const char* fixture;
        bool fromMemory;
        std::size_t pages;
    };
    const Case cases[]{
        {"single.djvu", false, 1},   {"bundled.djvu", true, 2}, {"links.djvu", false, 2},
        {"indirect.djvu", false, 0}, {"README.md", true, 0},
    };

    for (const auto& row : cases) {
        if (!row.pages)
            CHECK(client.open(fixtures / "pdf/forms/application.pdf"));
        const auto opened = openDocument(client, directory / row.fixture, {.type = type}, row.fromMemory);
        CHECK(opened.has_value() == (row.pages != 0));
        CHECK(client.isConnected());
        if (!opened) {
            CHECK(opened.error().code == Model::ErrorCode::InvalidRequest);
            CHECK(client.getDocumentInfo().pageCount == 0);
            continue;
        }
        const auto& pages = opened->pages;
        CHECK(pages.size() == row.pages);
        CHECK(pages.front().geometry.widthPoints == 32 * 72.0 / 100);
        CHECK(pages.front().geometry.heightPoints == 48 * 72.0 / 100);
        if (std::string_view(row.fixture) == "links.djvu") {
            const auto target = client.resolveLink("#Chapter%20One");
            CHECK(target.valid && !target.external && target.viewport.page == 1);
            const auto outline = client.synopsis(false);
            CHECK(outline && outline->size() == 2);
            const auto& cover = outline->front();
            CHECK(cover.title == "Cover" && cover.link.valid && cover.link.viewport.page == 0);
            CHECK(cover.children.size() == 2);
            CHECK(cover.children[0].title == "Chapter One" && cover.children[0].link.valid &&
                  cover.children[0].link.viewport.page == 1);
            CHECK(cover.children[1].link.valid && cover.children[1].link.external);
            CHECK(cover.children[1].link.uri == "https://example.com/book");
            CHECK(outline->back().title == "Unresolved" && !outline->back().link.valid);

            std::optional<paperbox::signal::PageLinksReadyEvent> links;
            const auto deadline = std::chrono::steady_clock::now() + 3s;
            while (!links && std::chrono::steady_clock::now() < deadline) {
                for (auto& event : client.takeEvents()) {
                    auto* ready = std::get_if<paperbox::signal::PageLinksReadyEvent>(&event);
                    if (ready && ready->epoch == opened->documentEpoch)
                        links = std::move(*ready);
                }
                if (!links)
                    std::this_thread::sleep_for(10ms);
            }
            CHECK(links && links->error.empty() && !links->resourceLimited);
            CHECK(links->pages.size() == 2);
            CHECK(links->pages[0].page == 0 && links->pages[0].links.size() == 6);
            CHECK(links->pages[1].page == 1 && links->pages[1].links.size() == 1);
        }

        for (const auto theme : {Model::DocumentTheme::Default, Model::DocumentTheme::Dark}) {
            Model::DocumentSettings settings;
            settings.documentTheme = theme;
            CHECK(client.applySettings(settings));
            const auto full = render(client, 0, false);
            const auto tile = render(client, 0, true);
            CHECK(full && tile);
            for (int rowIndex = 0; rowIndex < tile.height(); ++rowIndex) {
                const auto tileRow = tile.pixels().subspan(rowIndex * tile.stride(), tile.width() * 4);
                const auto fullRow =
                    full.pixels().subspan((rowIndex + TestTile.y) * full.stride() + TestTile.x * 4, tile.width() * 4);
                CHECK(std::ranges::equal(tileRow, fullRow));
            }
        }
        CHECK(client.close());
    }
    CHECK(client.applySettings(Model::DocumentSettings{}));
#else
    for (const bool fromMemory : {false, true}) {
        CHECK(client.open(fixtures / "pdf/forms/application.pdf"));
        const auto opened = openDocument(client, directory / "single.djvu", {.type = type}, fromMemory);
        CHECK(!opened && opened.error().code == Model::ErrorCode::InvalidRequest);
        CHECK(opened.error().message == "DjVu support is disabled in this worker");
        CHECK(client.isConnected());
        CHECK(client.getDocumentInfo().pageCount == 0);
    }
#endif
}

void inspectPdfOperations(paperbox::WorkerClient& client, const fs::path& fixtures, const fs::path& output)
{
    const auto encrypted = fixtures / "pdf/forms/encrypted.pdf";
    for (const bool fromMemory : {false, true}) {
        for (const auto* password : {"", "wrong"}) {
            const auto locked = openDocument(client, encrypted, {.password = password}, fromMemory);
            CHECK(!locked && locked.error().code == Model::ErrorCode::PasswordRequired);
        }
        CHECK(openDocument(client, encrypted, {.password = "forms-test"}, fromMemory));
        CHECK(client.close());
    }
    const auto application = client.open(fixtures / "pdf/forms/application.pdf");
    CHECK(application && !application->pages.empty());
    const auto& fields = application->pages.front().formFields;
    const auto field = std::find_if(fields.begin(), fields.end(), [](const auto& entry) {
        return entry.type == Model::FormFieldType::Text && !entry.readOnly;
    });
    CHECK(field != fields.end());
    constexpr char updatedName[] = "Updated name";
    const auto changed = client.updateForm({field->handle, Model::FormTextValue{updatedName}});
    CHECK(changed && !changed->affectedFields.empty());
    const auto* value = std::get_if<Model::FormTextValue>(&changed->affectedFields.front().value);
    CHECK(value && value->text == updatedName);
    CHECK(!client.resetForm({field->handle}));
    verifyAnnotationEdits(client);
    const auto printed = output / "print.pdf";
    CHECK(!client.exportToFile(printed, {"pdf", Model::ExportProfileId::Print, {99999}, 0}));
    CHECK(!fs::exists(printed));
    CHECK(client.exportToFile(printed, {"pdf", Model::ExportProfileId::Print, {0}, 0}));
    const auto printedDocument = client.open(printed);
    CHECK(printedDocument && printedDocument->pages.size() == 1);
    CHECK(client.close());
    const auto resetDocument = client.open(fixtures / "pdf/form_reset_button.pdf");
    CHECK(resetDocument && !resetDocument->pages.empty());
    const auto& resetFields = resetDocument->pages.front().formFields;
    const auto button = std::find_if(resetFields.begin(), resetFields.end(), [](const auto& entry) {
        return entry.pushButtonAction == Model::FormPushButtonAction::Reset;
    });
    CHECK(button != resetFields.end());
    const auto reset = client.resetForm({button->handle});
    CHECK(reset && reset->affectedFields.size() == 2);
    CHECK(client.close());
    CHECK(client.open(fixtures / "pdf/layers.pdf"));
    const auto layers = client.layers();
    CHECK(layers && !layers->entries.empty());
    const auto layer = std::find_if(layers->entries.begin(), layers->entries.end(), [](const auto& entry) {
        return entry.type == Model::LayerType::CheckBox && !entry.locked;
    });
    CHECK(layer != layers->entries.end());
    const auto toggled = client.setLayer({layers->generation, layer->id, !layer->selected});
    CHECK(toggled && toggled->entries.at(static_cast<std::size_t>(layer->id)).selected != layer->selected);
    CHECK(client.close());
    CHECK(client.open(fixtures / "epub/linked.epub", {.type = Model::DocumentType::Epub}));
    const auto exported = output / "background.pdf";
    verifyBackgroundExport(client, exported, {"pdf", Model::ExportProfileId::SourceWithReferences, {0}, 0},
                           fixtures / "pdf/layers.pdf");
    const auto exportedDocument = client.open(exported);
    CHECK(exportedDocument && exportedDocument->pages.size() == 1);
    CHECK(client.close());
    std::cout << "PDF password retries, annotations, forms, layers, and exports passed\n";
}

void verifyResultApi(paperbox::WorkerClient& client, const fs::path& fixtures, const fs::path& output)
{
    using enum Model::ErrorCode;
    const auto encrypted = fixtures / "pdf/forms/encrypted.pdf";
    struct OpenCase {
        fs::path input;
        std::string password;
        Model::ErrorCode code;
    };
    for (const auto& row : {OpenCase{output / "missing.pdf", {}, Io}, OpenCase{encrypted, {}, PasswordRequired},
                            OpenCase{encrypted, "wrong", PasswordRequired}}) {
        const auto result = client.open(row.input, {.password = row.password});
        CHECK(!result && result.error().code == row.code && !result.error().message.empty());
    }
    const auto pdf = client.open(encrypted, {.password = "forms-test"});
    CHECK(pdf && !pdf->pages.empty() && pdf->documentEpoch == client.documentEpoch());

    const auto text = client.extractPageText(0, 72, 72);
    CHECK(text && !text->empty());
    const auto missingText = client.extractPageText(-1, 72, 72);
    CHECK(!missingText && missingText.error().code == InvalidRequest);
    const auto badOcr = client.submitOcrPage(0, "", 0);
    CHECK(!badOcr && badOcr.error().code == InvalidRequest);
    const auto missingOcr = client.takeOcrResult(1);
    CHECK(!missingOcr && missingOcr.error().code == Unavailable);

    const auto formats = client.queryOutputFormats();
    CHECK(formats && !formats->empty());
    const Model::ExportOptions options{"pdf", Model::ExportProfileId::Print, {0}, 0};
    const auto badOutput = client.exportToFile(output / "missing-directory/print.pdf", options);
    CHECK(!badOutput && badOutput.error().code == Io && !badOutput.error().message.empty());
    const auto target = output / "result-api.pdf";
    CHECK(client.exportToFile(target, options));
    CHECK(fs::file_size(target) > 0);

    const paperbox::PageRenderRequest request{
        .width = 192,
        .height = 240,
        .documentEpoch = pdf->documentEpoch,
    };
    auto cancelled = client.renderAsync(request);
    cancelled.cancel();
    const auto cancellation = cancelled.takeResult();
    CHECK(!cancellation && cancellation.error().code == Cancelled);
    auto queued = client.renderAsync(request);

    const auto ebookPath = fixtures / "epub/linked.epub";
    std::ifstream input(ebookPath, std::ios::binary);
    CHECK(input);
    const std::string data((std::istreambuf_iterator<char>(input)), {});
    const auto ebook = client.openData(std::as_bytes(std::span(data)), {.type = Model::DocumentType::Epub});
    CHECK(ebook && !ebook->pages.empty() && ebook->documentEpoch == client.documentEpoch());
    CHECK(ebook->documentEpoch != pdf->documentEpoch);
    const auto oldRender = queued.takeResult();
    CHECK(oldRender && oldRender->frame && oldRender->documentEpoch == pdf->documentEpoch);

    struct RenderCase {
        paperbox::PageRenderRequest request;
        Model::ErrorCode code;
    };
    for (const auto& row :
         {RenderCase{request, StaleDocument}, RenderCase{{.width = -1, .height = 240}, InvalidRequest},
          RenderCase{{.page = 99999, .width = 192, .height = 240}, InvalidRequest}}) {
        const auto result = client.renderAsync(row.request).takeResult();
        CHECK(!result && result.error().code == row.code && !result.error().message.empty());
    }
    const auto newRender = client.renderAsync({.width = 192, .height = 240, .includeLinks = true}).takeResult();
    CHECK(newRender && newRender->frame && newRender->documentEpoch == ebook->documentEpoch);

    const auto unsupported = client.submitExport(target, options);
    CHECK(!unsupported && unsupported.error().code == Unavailable);
    verifyBackgroundExport(client, output / "result-api-background.pdf",
                           {"pdf", Model::ExportProfileId::SourceWithReferences, {0}, 0}, fixtures / "pdf/layers.pdf");
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 3)
        return 2;
    char pattern[] = "/tmp/paperbox-host-documents-XXXXXX";
    if (!::mkdtemp(pattern))
        return 1;
    struct TemporaryDirectory {
        fs::path path;
        ~TemporaryDirectory()
        {
            std::error_code error;
            fs::remove_all(path, error);
        }
    } temporary{pattern};
    try {
        paperbox::WorkerClient client;
        CHECK(client.startSession({argv[1], {}, temporary.path / "cache"}));
        inspectDocuments(client, argv[2]);
        inspectDjvu(client, argv[2]);
        inspectPdfOperations(client, argv[2], temporary.path);
        verifyResultApi(client, argv[2], temporary.path);
        client.stop();
        CHECK(!client.isConnected());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
