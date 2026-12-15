// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Remove Encryption: turn an encrypted drive back into a plain one in place, keeping the data, so
// the person no longer needs a passphrase to use it. This is the opposite of locking a drive: it is
// for someone who has decided they no longer want encryption on a drive that is theirs.
//
// On Linux this is LUKS, with `cryptsetup reencrypt --decrypt`, which rewrites the whole drive
// without a backup/restore step (cryptsetup 2.5+). It is slow and must not be interrupted, so the
// dialog makes the person confirm they have a backup first.
//
// On Windows this is BitLocker, with Windows' own `manage-bde -off`, which decrypts the volume in
// place in the background. DiskAnvil starts it and then polls `manage-bde -status` to show how far
// along it is. The volume must be unlocked (have a drive letter); no passphrase is needed.

#include <QString>
#include <QStringList>

namespace decryptvol {

// Whether DiskAnvil can remove this encryption in place: LUKS only.
bool possible(const QString &fsType);

// Whether this looks like a BitLocker volume, for the Windows "Remove Encryption" (manage-bde) path.
bool possibleBitLocker(const QString &fsType);

// --- Windows (BitLocker via manage-bde). The parsing is pure text, so it is tested on Linux too. ---

// The command that starts decrypting the drive letter (e.g. "D:") in the background.
QStringList winOffCommand(const QString &driveLetter);
// The command that reports how far the decryption has got.
QStringList winStatusCommand(const QString &driveLetter);
// How far decryption has progressed (0-100) from a `manage-bde -status` report, or -1 if it has no
// "Percentage Encrypted" line yet. (100 - the still-encrypted percentage.)
int winDecryptProgress(const QString &statusText);
// Whether a `manage-bde -status` report says the volume is now fully decrypted.
bool winFullyDecrypted(const QString &statusText);
// The bare drive letter with a colon ("D:") from a Windows mount point like "D:\\" or "D:/".
QString driveLetterOf(const QString &mountPoint);

// A bash script that removes LUKS encryption from `device` in place, keeping the data. The
// passphrase is read from the script's standard input. Progress is printed on its own lines so the
// dialog can show it, and a final marker tells done from failed.
QString script(const QString &device);

// The percentage (0-100) a cryptsetup progress line reports, or -1 when the line carries none.
int progressPercent(const QString &line);

// Markers the script prints, so the dialog can tell the outcome apart from cryptsetup's chatter.
inline constexpr char kDone[] = "DISKANVIL-DECRYPT-DONE";
inline constexpr char kError[] = "DISKANVIL-DECRYPT-ERROR";

} // namespace decryptvol
