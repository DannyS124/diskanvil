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

    // --- Windows BitLocker (manage-bde) path. Pure text, so it runs on Linux too. ---
    report(possibleBitLocker(QStringLiteral("BitLocker")),
           QStringLiteral("decryptvol: a BitLocker volume can be decrypted on Windows"));
    report(!possibleBitLocker(QStringLiteral("crypto_LUKS")),
           QStringLiteral("decryptvol: LUKS is not the BitLocker path"));

    report(winOffCommand(QStringLiteral("D:")) == QStringList({QStringLiteral("manage-bde"), QStringLiteral("-off"), QStringLiteral("D:")}),
           QStringLiteral("decryptvol: the off command is manage-bde -off <drive>"));
    report(winStatusCommand(QStringLiteral("D:")).contains(QStringLiteral("-status")),
           QStringLiteral("decryptvol: the status command is manage-bde -status <drive>"));

    // A real manage-bde -status block, mid-decryption and when finished.
    const QString mid = QStringLiteral(
        "Volume D: [Data]\n    Conversion Status:    Decryption in Progress\n"
        "    Percentage Encrypted: 57.2%\n    Lock Status:          Unlocked\n");
    const QString done = QStringLiteral(
        "Volume D: [Data]\n    Conversion Status:    Fully Decrypted\n"
        "    Percentage Encrypted: 0.0%\n");
    report(winDecryptProgress(mid) == 43,
           QStringLiteral("decryptvol: 57.2% still encrypted reads as 43% decrypted"));
    report(winDecryptProgress(done) == 100,
           QStringLiteral("decryptvol: 0% encrypted reads as 100% decrypted"));
    report(winDecryptProgress(QStringLiteral("no percentage line")) == -1,
           QStringLiteral("decryptvol: no percentage line gives -1"));
    report(!winFullyDecrypted(mid), QStringLiteral("decryptvol: decryption in progress is not finished"));
    report(winFullyDecrypted(done), QStringLiteral("decryptvol: Fully Decrypted is recognised as finished"));

    report(driveLetterOf(QStringLiteral("D:\\")) == QStringLiteral("D:"),
           QStringLiteral("decryptvol: a D:\\ mount point becomes the drive letter D:"));
    report(driveLetterOf(QStringLiteral("e:/")) == QStringLiteral("E:"),
           QStringLiteral("decryptvol: a drive letter is upper-cased"));
    report(driveLetterOf(QStringLiteral("/mnt/data")).isEmpty(),
           QStringLiteral("decryptvol: a non-letter mount point yields no drive letter"));
}
