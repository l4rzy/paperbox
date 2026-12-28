// SPDX-License-Identifier: GPL-3.0-or-later

#include <chrono>
#include <iomanip>
#include <iostream>
#include <paperbox/client.hpp>
#include <paperbox/ocr.hpp>
#include <thread>
#include <variant>

int main(int argc, char** argv)
{
    if (argc != 3 && argc != 4) {
        std::cerr << "Usage: ocr-page WORKER INPUT.pdf [LANGUAGE]\n";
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
    if (document->pages.empty()) {
        std::cerr << "Document has no pages\n";
        return 1;
    }

    const auto job =
        client.submitOcrPage(document->pages.front().number, argc == 4 ? argv[3] : "eng", paperbox::ocr::BalancedDpi);
    if (!job) {
        std::cerr << job.error().message << '\n';
        return 1;
    }

    // Poll the event queue in this CLI. A GUI can use setEventWakeup to schedule a drain.
    using namespace std::chrono_literals;
    const auto deadline = std::chrono::steady_clock::now() + 70s;
    while (std::chrono::steady_clock::now() < deadline) {
        for (const auto& event : client.takeEvents()) {
            if (std::holds_alternative<paperbox::signal::WorkerDiedEvent>(event)
                || std::holds_alternative<paperbox::signal::WorkerUnavailableEvent>(event)) {
                std::cerr << "Lost the worker while waiting for OCR\n";
                return 1;
            }
            const auto* done = std::get_if<paperbox::signal::OcrDoneEvent>(&event);
            if (!done || done->jobId != *job)
                continue;

            const auto result = client.takeOcrResult(done->jobId);
            if (!result) {
                std::cerr << result.error().message << '\n';
                return 1;
            }
            switch (result->status) {
            case paperbox::model::OcrStatus::Success:
                // OCR box coordinates are normalized to the page with a top-left origin.
                std::cout << "left\ttop\tright\tbottom\ttext\n";
                for (const auto& box : result->boxes)
                    std::cout << box.left << '\t' << box.top << '\t' << box.right << '\t' << box.bottom << '\t'
                              << std::quoted(box.text) << '\n';
                return 0;
            case paperbox::model::OcrStatus::Cancelled:
                std::cerr << "OCR was cancelled\n";
                return 1;
            case paperbox::model::OcrStatus::Failed:
                std::cerr << "OCR failed\n";
                return 1;
            case paperbox::model::OcrStatus::Unavailable:
                std::cerr << "OCR is unavailable\n";
                return 1;
            }
        }
        std::this_thread::sleep_for(20ms);
    }
    std::cerr << "Timed out waiting for OCR\n";
    return 1;
}
