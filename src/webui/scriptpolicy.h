// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <QString>

namespace ScriptPolicy
{
    // Only process translated, built-in HTML resources.
    QString hashes(const QString &html, bool fragment);
}
