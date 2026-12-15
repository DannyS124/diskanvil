// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Testing a passphrase against an encrypted drive, in-process, with no cryptsetup and no kernel
// device-mapper - so it works the same on Linux and Windows. It never unlocks or mounts anything:
// it reads the header, runs the drive's own key-derivation (Argon2 or PBKDF2) on the candidate,
// derives the key, and checks it against the digest the header stores. A match means the passphrase
// is right; the person can then unlock the drive the normal way. Everything is done with OpenSSL,
// which DiskAnvil already links and ships on both platforms.
//
// This is what the "Recover a Forgotten Passphrase" feature calls for each candidate. On Linux it
// replaces the per-guess `cryptsetup --test-passphrase` fork; on Windows, where there is no
// cryptsetup, it is the only way the feature can work at all.

#include <QByteArray>
#include <QString>

#include <atomic>
#include <functional>

namespace passverify {

// What kind of header `path` holds, as far as this module can test it.
enum class Format { Unknown, Luks1, Luks2, BitLocker };

Format detect(const QString &path);

struct Result {
    bool matched = false;   // the passphrase opened a key slot
    bool usable = false;    // the header parsed and at least one slot could be tried
    QString error;          // why it could not be tried (unsupported cipher/KDF, read error, ...)
};

// Test one passphrase against the LUKS drive or header file at `path`. Reads only. `matched` is
// true when it fits an active key slot. On an unsupported layout `usable` is false and `error`
// says why, so the caller can fall back (e.g. to cryptsetup on Linux) rather than trust a "no".
Result luksTest(const QString &path, const QByteArray &passphrase);

// Test one passphrase against the BitLocker drive at `path` (a volume protected by a password).
// Reads only. Parses the FVE metadata to find the password-protected VMK, then stretches the
// passphrase and AES-CCM-decrypts it; the CCM MAC check is the answer. `usable` is false (with a
// reason) when the volume has no password protector to try (TPM-only, recovery-key-only, ...).
Result bitlkTest(const QString &path, const QByteArray &passphrase);

// The BitLocker crack core on its own, for a hashcat-style "$bitlocker$..." string instead of a
// drive. Used to check the maths against known test vectors. `matched` is true when the passphrase
// makes the MAC verify. `usable` is false if the string could not be parsed.
Result bitlkTestHash(const QString &hash, const QByteArray &passphrase);

// Test one passphrase against the VeraCrypt/TrueCrypt volume at `path`. Reads only. VeraCrypt has no
// signature in the clear, so this derives the header key (PBKDF2 over the salt, trying each hash),
// AES-256-XTS-decrypts the header and checks the "VERA"/"TRUE" magic and its CRC-32s. Only AES
// volumes are covered (OpenSSL has no Serpent/Twofish); `matched` stays false for a cascade.
Result veraTest(const QString &path, const QByteArray &passphrase);

// Test one passphrase against whatever `path` holds (LUKS, BitLocker, or - when it has no LUKS or
// BitLocker signature - VeraCrypt), dispatching on detect().
Result test(const QString &path, const QByteArray &passphrase);

// Try every line of the file at `wordlistPath` against the drive at `path`, one per line, until one
// matches or `cancel` becomes true. `progress` is called now and then with the number tried so far.
// Returns the matching passphrase, or empty if none did. `usable` is set false (with `error`) when
// the header could not be tested at all, so the caller can fall back rather than trust the miss.
QString brute(const QString &path, const QString &wordlistPath, const std::atomic<bool> &cancel,
              const std::function<void(int)> &progress, bool *usable, QString *error);

} // namespace passverify
