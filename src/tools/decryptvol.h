// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Remove Encryption: turn an encrypted drive back into a plain one in place, keeping the data, so
// the person no longer needs a passphrase to use it. This is the opposite of locking a drive: it is
// for someone who has decided they no longer want encryption on a drive that is theirs.
//
// Only LUKS is done here, with `cryptsetup reencrypt --decrypt`, which rewrites the whole drive
// without a backup/restore step (cryptsetup 2.5+). It is slow and must not be interrupted, so the
// dialog makes the person confirm they have a backup first. BitLocker is removed on Windows with
// "Turn off BitLocker"; DiskAnvil points there rather than reimplementing it.

#include <QString>

namespace decryptvol {

// Whether DiskAnvil can remove this encryption in place: LUKS only.
bool possible(const QString &fsType);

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
