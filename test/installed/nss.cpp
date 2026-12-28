// SPDX-License-Identifier: GPL-3.0-or-later
#include <paperbox/nss.hpp>

int main()
{
    return paperbox::nss::initializeNss() == paperbox::nss::RuntimeMode::NoDb ? 0 : 1;
}
