// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Recover a Forgotten Passphrase (DiskAnvil Live): for someone locked out of their own
// encrypted drive. It only ever works on a drive that is attached to this machine, and the
// dialog makes the person confirm the drive is theirs before anything runs. Nothing here
// touches the network, and the drive is only ever read, never written.
//
// Three encrypted formats are understood: LUKS (Linux), VeraCrypt/TrueCrypt and BitLocker
// (Windows). Three engines try candidate passphrases against the drive's own key slots:
//   * cryptsetup  - tries each candidate straight against the drive. Works for every format
//                   and every key-derivation (LUKS2's Argon2 included); slow but always right.
//   * John the Ripper - pulls the header's hash out (luks2john / bitlocker2john /
//                   veracrypt2john) and cracks that, with wordlists, rules or masks.
//   * hashcat     - the same idea on the GPU, for LUKS and BitLocker.
// None of these can break a strong passphrase; they only help when the real one is close to
// something the person still half-remembers, is in a wordlist, or is short enough to run
// through.

#include <QString>
#include <QStringList>

namespace passrecover {

enum class Format { None, Luks, VeraCrypt, BitLocker };
enum class Engine { Cryptsetup, John, Hashcat };
enum class Attack { Variants, Wordlist, Mask };

// How much of the processor the cryptsetup engine is allowed to use. One keeps the machine cool and
// responsive; Half is a safe middle; All is fastest but runs every core flat out. Argon2's memory
// cost caps the real worker count on top of this so a parallel run can't exhaust RAM.
enum class Cores { One, Half, All };

// Markers the script prints on its own line, read back by the dialog.
inline constexpr char kStart[] = "DISKANVIL-REC-START";
inline constexpr char kTry[] = "DISKANVIL-REC-TRY"; // followed by a running count
inline constexpr char kFound[] = "DISKANVIL-REC-FOUND"; // followed by the passphrase
inline constexpr char kNone[] = "DISKANVIL-REC-NONE";
inline constexpr char kError[] = "DISKANVIL-REC-ERROR"; // followed by a message
inline constexpr char kDone[] = "DISKANVIL-REC-DONE";

// Markers around the extracted hash when it's pulled out to show.
inline constexpr char kHashBegin[] = "DISKANVIL-REC-HASH-BEGIN";
inline constexpr char kHashEnd[] = "DISKANVIL-REC-HASH-END";

// Scratch files, all under /tmp, all removed and remade each run.
inline constexpr char kWords[] = "/tmp/diskanvil-rec.words";
inline constexpr char kHash[] = "/tmp/diskanvil-rec.hash";
inline constexpr char kPot[] = "/tmp/diskanvil-rec.pot";
// The dialog creates this to stop a run: the escalated worker polls it and quits (killing its
// cryptsetup/hashcat children), which an unprivileged signal to the root process could not do.
inline constexpr char kCancel[] = "/tmp/diskanvil-rec.cancel";

// Which encrypted format a volume's file-system type names; None when it isn't encrypted.
Format detect(const QString &fsType);
// The format's name for the window, e.g. "LUKS".
QString formatName(Format format);
// Whether an engine can work on a format, and whether an attack suits an engine.
bool supported(Format format, Engine engine);
bool supports(Engine engine, Attack attack);

// From the handful of guesses the person types, many near-misses: letter case, a digit or a
// common ending tacked on, the usual letter-for-symbol swaps. Deduplicated, and never more
// than `cap` so the run stays finite.
QStringList variants(const QStringList &seeds, int cap = 50000);
// A short built-in list of the passphrases people pick most, for a quick first pass.
QStringList commonList();
// A digit-only mask (?d?d?d?d, or plain "4") spelled out to every PIN of that length, for the
// cryptsetup engine which has no mask of its own; empty when the mask isn't digits-only or is
// larger than `cap` candidates.
QStringList digitMask(const QString &mask, int cap = 2000000);

struct Job {
    Format format = Format::None;
    QString device;                 // the locked block device, e.g. /dev/sda3
    Engine engine = Engine::Cryptsetup;
    Attack attack = Attack::Variants;
    QString wordlistPath;           // candidates on disk (Variants and Wordlist, and expanded masks)
    QString mask;                   // engine-native mask string (John/hashcat Mask attack)
    Cores cores = Cores::Half;      // how hard the cryptsetup engine may work the processor
};

// The whole run as one bash script, to run as root; it prints the markers above.
QString script(const Job &job);

// The passphrase from a finished run's output, or empty if it wasn't found.
QString foundPassphrase(const QString &output);

// A script (run as root) that only pulls the drive's header hash out and prints it between
// kHashBegin/kHashEnd, so the person can take it to their own cracking tools. Uses the same
// extractors as the crack itself (luks2john / bitlocker2john / veracrypt2john).
QString extractScript(Format format, const QString &device);
// The hash text between the markers in a finished extract run, or empty.
QString extractedHash(const QString &output);
// One line naming what to crack the extracted hash with elsewhere (hashcat mode, John format).
QString crackingHint(Format format);

} // namespace passrecover
