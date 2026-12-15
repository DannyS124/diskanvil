// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

// Remove Encryption: the pure logic - which formats it offers, the cryptsetup decrypt script, and
// reading a percentage out of cryptsetup's progress lines. No drives and no root.

#include "testkit.h"

#include "../src/tools/decryptvol.h"

using namespace decryptvol;

void decryptvolTests()
{
    report(possible(QStringLiteral("crypto_LUKS")), QStringLiteral("decryptvol: LUKS can be decrypted in place"));
    report(!possible(QStringLiteral("BitLocker")),
           QStringLiteral("decryptvol: BitLocker is not offered here (use Windows' Turn off BitLocker)"));
    report(!possible(QStringLiteral("ext4")), QStringLiteral("decryptvol: a plain filesystem has no encryption to remove"));

    const QString s = script(QStringLiteral("/dev/sdz9"));
    report(s.contains(QLatin1String("reencrypt --decrypt")) && s.contains(QLatin1String("'/dev/sdz9'")),
           QStringLiteral("decryptvol: the script runs cryptsetup reencrypt --decrypt on the drive"));
    report(s.contains(QLatin1String("isLuks")) && s.contains(QLatin1String("status")),
           QStringLiteral("decryptvol: it refuses a non-LUKS or an unlocked drive before touching it"));
    report(s.contains(QLatin1String(kDone)) && s.contains(QLatin1String(kError)),
           QStringLiteral("decryptvol: the script marks done and error for the dialog"));

    // A path with an awkward character is quoted, not left to the shell.
    report(script(QStringLiteral("/dev/x'y")).contains(QLatin1String("'\\''")),
           QStringLiteral("decryptvol: a quote in the device path is escaped for the shell"));

    report(progressPercent(QStringLiteral("Progress: 45.2%, ETA 00:12")) == 45,
           QStringLiteral("decryptvol: a percentage is read from a cryptsetup progress line"));
    report(progressPercent(QStringLiteral("Progress: 100%")) == 100,
           QStringLiteral("decryptvol: 100% is read"));
    report(progressPercent(QStringLiteral("no number here")) == -1,
           QStringLiteral("decryptvol: a line with no percentage gives -1"));
}
