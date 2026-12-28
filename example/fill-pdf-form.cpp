// SPDX-License-Identifier: GPL-3.0-or-later

#include <algorithm>
#include <iostream>
#include <paperbox/client.hpp>
#include <string>
#include <string_view>

int main(int argc, char** argv)
{
    if (argc != 6) {
        std::cerr << "Usage: fill-pdf-form WORKER INPUT.pdf OUTPUT.pdf FIELD VALUE\n";
        return 1;
    }

    paperbox::WorkerClient client;
    if (const auto started = client.startSession({ .binary = argv[1] }); !started) {
        std::cerr << started.error().message << '\n';
        return 1;
    }
    const auto document = client.open(argv[2]);
    if (!document) {
        std::cerr << document.error().message << '\n';
        return 1;
    }

    namespace model = paperbox::model;
    const std::string_view fieldName = argv[4];
    const auto isWritableTextField = [&](const model::FormField& field) {
        return field.fullyQualifiedName == fieldName && field.type == model::FormFieldType::Text && !field.readOnly;
    };

    // A widget handle is valid for the current open document.
    for (const auto& page : document->pages) {
        const auto field = std::ranges::find_if(page.formFields, isWritableTextField);
        if (field == page.formFields.end())
            continue;
        const auto updated = client.updateForm({ field->handle, model::FormTextValue { argv[5] } });
        if (!updated) {
            std::cerr << "Could not update " << fieldName << '\n';
            return 1;
        }

        // The native export profile preserves the filled form in an editable PDF.
        const model::ExportOptions options {
            .formatId = "pdf",
            .profileId = model::ExportProfileId::Native,
            .pages = { },
        };
        if (const auto saved = client.exportToFile(argv[3], options); !saved) {
            std::cerr << saved.error().message << '\n';
            return 1;
        }
        return 0;
    }

    std::cerr << "No writable text field named " << fieldName << '\n';
    return 1;
}
