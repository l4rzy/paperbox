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
using Pages = std::vector<Model::PageInfo>;

Model::OpenStatus openDocument(paperbox::WorkerClient& client, const fs::path& file, const std::string& password,
                               Pages& pages, Model::DocumentType type, bool fromMemory)
{
    if (fromMemory) {
        std::ifstream input(file, std::ios::binary);
        CHECK(input);
        const std::string data((std::istreambuf_iterator<char>(input)), {});
        return client.openData(std::as_bytes(std::span(data)), password, &pages, type);
    }
    return client.open(file, password, &pages, type);
}

paperbox::RenderedFrame render(paperbox::WorkerClient& client, int page, bool tiled,
                               Model::RenderLinks* links = nullptr)
{
    std::optional<Model::RenderTile> tile;
    if (tiled)
        tile = Model::RenderTile{36, 48, 72, 96};
    auto result = client.renderAsync(page, 192, 240, tile, links != nullptr).take();
    if (links)
        *links = std::move(result.links);
    return std::move(result.frame);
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
    const auto id = client.startExport(target, options);
    CHECK(id);
    Pages pages;
    CHECK(openDocument(client, replacement, {}, pages, Model::DocumentType::Pdf, false) == Model::OpenStatus::Success);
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
            Pages pages;
            CHECK(openDocument(client, row.file, {}, pages, row.type, fromMemory) == Model::OpenStatus::Success);
            const auto metadata = client.getDocumentInfo();
            CHECK(!pages.empty() && metadata.pageCount == static_cast<decltype(metadata.pageCount)>(pages.size()));
            CHECK(metadata.mimeType == row.mime);
            CHECK(pages.front().geometry.widthPoints > 0 && pages.front().geometry.heightPoints > 0);
            bool textOk = false;
            const auto boxes = client.getTextBoxesForPage(0, 72, 72, false, &textOk);
            CHECK(textOk && !boxes.empty());
            std::string text;
            for (const auto& box : boxes)
                text += box.text;
            const auto fonts = client.fonts(0);
            const auto outline = client.synopsis(false);
            CHECK(outline);
            const auto formats = client.outputFormats();
            CHECK(formats && !formats->empty());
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

void inspectPdfOperations(paperbox::WorkerClient& client, const fs::path& fixtures, const fs::path& output)
{
    using Type = Model::DocumentType;
    Pages pages;
    const auto encrypted = fixtures / "pdf/forms/encrypted.pdf";
    for (const bool fromMemory : {false, true}) {
        CHECK(openDocument(client, encrypted, {}, pages, Type::Pdf, fromMemory) == Model::OpenStatus::NeedsPassword);
        CHECK(openDocument(client, encrypted, "wrong", pages, Type::Pdf, fromMemory) ==
              Model::OpenStatus::NeedsPassword);
        CHECK(openDocument(client, encrypted, "forms-test", pages, Type::Pdf, fromMemory) ==
              Model::OpenStatus::Success);
        CHECK(client.close());
    }
    CHECK(openDocument(client, fixtures / "pdf/forms/application.pdf", {}, pages, Type::Pdf, false) ==
          Model::OpenStatus::Success);
    const auto& fields = pages.front().formFields;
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
    CHECK(!client.exportDocument(printed, {"pdf", Model::ExportProfileId::Print, {99999}, 0}));
    CHECK(!fs::exists(printed));
    CHECK(client.exportDocument(printed, {"pdf", Model::ExportProfileId::Print, {0}, 0}));
    CHECK(openDocument(client, printed, {}, pages, Type::Pdf, false) == Model::OpenStatus::Success &&
          pages.size() == 1);
    CHECK(client.close());
    CHECK(openDocument(client, fixtures / "pdf/form_reset_button.pdf", {}, pages, Type::Pdf, false) ==
          Model::OpenStatus::Success);
    const auto& resetFields = pages.front().formFields;
    const auto button = std::find_if(resetFields.begin(), resetFields.end(), [](const auto& entry) {
        return entry.pushButtonAction == Model::FormPushButtonAction::Reset;
    });
    CHECK(button != resetFields.end());
    const auto reset = client.resetForm({button->handle});
    CHECK(reset && reset->affectedFields.size() == 2);
    CHECK(client.close());
    CHECK(openDocument(client, fixtures / "pdf/layers.pdf", {}, pages, Type::Pdf, false) == Model::OpenStatus::Success);
    const auto layers = client.layers();
    CHECK(layers && !layers->entries.empty());
    const auto layer = std::find_if(layers->entries.begin(), layers->entries.end(), [](const auto& entry) {
        return entry.type == Model::LayerType::CheckBox && !entry.locked;
    });
    CHECK(layer != layers->entries.end());
    const auto toggled = client.setLayer({layers->generation, layer->id, !layer->selected});
    CHECK(toggled && toggled->entries.at(static_cast<std::size_t>(layer->id)).selected != layer->selected);
    CHECK(client.close());
    CHECK(openDocument(client, fixtures / "epub/linked.epub", {}, pages, Type::Epub, false) ==
          Model::OpenStatus::Success);
    const auto exported = output / "background.pdf";
    verifyBackgroundExport(client, exported, {"pdf", Model::ExportProfileId::SourceWithReferences, {0}, 0},
                           fixtures / "pdf/layers.pdf");
    CHECK(openDocument(client, exported, {}, pages, Type::Pdf, false) == Model::OpenStatus::Success &&
          pages.size() == 1);
    CHECK(client.close());
    std::cout << "PDF password retries, annotations, forms, layers, and exports passed\n";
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
        CHECK(client.start({argv[1], {}, temporary.path / "cache"}));
        inspectDocuments(client, argv[2]);
        inspectPdfOperations(client, argv[2], temporary.path);
        client.stop();
        CHECK(!client.isConnected());
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
