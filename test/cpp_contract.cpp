// SPDX-License-Identifier: GPL-3.0-or-later
#include <paperbox/model/geometry.hpp>
#include <paperbox/model/types.hpp>
#include <type_traits>

using namespace paperbox::model;
static_assert(std::is_aggregate_v<DocumentSettings>);
static_assert(std::is_same_v<decltype(ExportOptions { }.pages), std::vector<std::int32_t>>);
static_assert(std::is_same_v<decltype(SignOptions { }.appearance), SignatureAppearance>);
static_assert(std::is_same_v<decltype(SigningInput { }.digest), std::array<std::uint8_t, 32>>);
static_assert(std::is_same_v<decltype(normalizedToUserSpace({ }, 1, 1)), Point>);
static_assert(static_cast<unsigned>(AnnotationType::Text) == 0);
static_assert(static_cast<unsigned>(HashAlgorithm::Sha256) == 4);

int main()
{
    DocumentSettings settings;
    ExportOptions options;
    SandboxStatus sandbox;
    return settings.memoryCacheBytes != 64LL * 1024 * 1024 || settings.documentTheme != DocumentTheme::Default
        || !options.pages.empty() || sandbox.isFullyHardened();
}
