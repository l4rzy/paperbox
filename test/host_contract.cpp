// SPDX-License-Identifier: GPL-3.0-or-later
#include <paperbox/client.hpp>
#include <paperbox/limits.hpp>
#include <paperbox/logging.hpp>
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

static_assert(!std::is_copy_constructible_v<paperbox::WorkerClient>);
static_assert(!std::is_copy_constructible_v<paperbox::RenderJob>);
static_assert(std::is_nothrow_move_constructible_v<paperbox::RenderJob>);
static_assert(std::is_nothrow_move_assignable_v<paperbox::RenderJob>);
static_assert(std::is_copy_constructible_v<paperbox::RenderedFrame>);
static_assert(paperbox::limit::MaxTiledRenderDimension > 0);

#if __has_include("host/transport/worker_connection.hpp") || __has_include("internal/protocol/types.hpp")
#error "The host CMake target must publish only the public include directory"
#endif

#if __has_include(<paperbox/input_file.hpp>) || __has_include(<paperbox/cancellation.hpp>)
#error "Input and cancellation internals must stay private"
#endif

#if __has_include(<paperbox/paperbox.h>)
#error "The draft C interface must stay outside the public headers"
#endif

#ifdef PAPERBOX_LOG
#error "Logging macros must stay outside the public headers"
#endif

namespace {

bool checkLogging()
{
    using paperbox::log::Level;
    constexpr struct {
        Level level;
        std::string_view suffix;
    } cases[] = {
        {Level::Critical, " [critical] [test] message"},
        {Level::Warning, " [warning] [test] message"},
        {Level::Debug, " [debug] [test] message"},
    };

    std::stringstream output;
    auto* previousBuffer = std::clog.rdbuf(output.rdbuf());
    for (const auto& test : cases)
        paperbox::log::write(test.level, "test", "message");
    std::clog.rdbuf(previousBuffer);

    std::string line;
    for (const auto& test : cases) {
        if (!std::getline(output, line) || !line.ends_with(test.suffix))
            return false;
    }
    return !std::getline(output, line);
}

} // namespace

int main()
{
    paperbox::WorkerClient client;
    if (client.state() != paperbox::State::Stopped || client.isConnected())
        return 1;
    const auto open = client.open("document.pdf");
    const auto render = client.renderAsync({.width = 72, .height = 72}).takeResult();
    if (open || open.error().code != paperbox::model::ErrorCode::Unavailable || render ||
        render.error().code != paperbox::model::ErrorCode::Unavailable)
        return 5;
    paperbox::RenderedFrame frame;
    auto retained = frame;
    if (retained || !retained.pixels().empty())
        return 2;
    paperbox::FileDescriptor descriptor;
    auto moved = std::move(descriptor);
    if (descriptor || moved || moved.release() != -1)
        return 3;
    client.stop();
    if (!checkLogging())
        return 4;
}
