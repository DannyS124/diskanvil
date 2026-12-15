// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

// Recover a Forgotten Passphrase: the pure logic, no drives and no root. Format detection, the
// engine/attack matrix, the candidate and variant generation, the scripts each engine builds,
// and reading the found passphrase back out.

#include "testkit.h"

#include "../src/tools/passrecover.h"
#include "../src/tools/passverify.h"

#include <QSet>
#include <QTemporaryFile>

using namespace passrecover;

namespace {

bool scriptFor(Format format, Engine engine, Attack attack, const QString &mask, QString *outScript)
{
    Job job;
    job.format = format;
    job.device = QStringLiteral("/dev/sdz9");
    job.engine = engine;
    job.attack = attack;
    job.mask = mask;
    if (attack != Attack::Mask || engine == Engine::Cryptsetup)
        job.wordlistPath = QLatin1String(kWords);
    *outScript = script(job);
    return !outScript->isEmpty();
}

void detectTests()
{
    report(detect(QStringLiteral("crypto_LUKS")) == Format::Luks, QStringLiteral("passrecover: LUKS is detected"));
    report(detect(QStringLiteral("BitLocker")) == Format::BitLocker, QStringLiteral("passrecover: BitLocker is detected"));
    report(detect(QStringLiteral("crypto_TCRYPT")) == Format::VeraCrypt, QStringLiteral("passrecover: TCRYPT is VeraCrypt"));
    report(detect(QStringLiteral("crypto_unknown")) == Format::VeraCrypt, QStringLiteral("passrecover: unknown crypto is tried as VeraCrypt"));
    report(detect(QStringLiteral("ext4")) == Format::None, QStringLiteral("passrecover: a plain filesystem is not encrypted"));
}

void matrixTests()
{
    // cryptsetup and John handle all three formats; hashcat skips VeraCrypt.
    report(supported(Format::Luks, Engine::Cryptsetup) && supported(Format::VeraCrypt, Engine::Cryptsetup)
               && supported(Format::BitLocker, Engine::Cryptsetup),
           QStringLiteral("passrecover: cryptsetup takes every format"));
    report(supported(Format::Luks, Engine::John) && supported(Format::VeraCrypt, Engine::John)
               && supported(Format::BitLocker, Engine::John),
           QStringLiteral("passrecover: John takes every format"));
    report(supported(Format::Luks, Engine::Hashcat) && supported(Format::BitLocker, Engine::Hashcat)
               && !supported(Format::VeraCrypt, Engine::Hashcat),
           QStringLiteral("passrecover: hashcat takes LUKS and BitLocker but not VeraCrypt"));
    report(!supported(Format::None, Engine::Cryptsetup), QStringLiteral("passrecover: nothing is tried on an unencrypted volume"));

    // A mask is for John/hashcat; cryptsetup has no mask of its own.
    report(!supports(Engine::Cryptsetup, Attack::Mask), QStringLiteral("passrecover: cryptsetup has no mask attack"));
    report(supports(Engine::Cryptsetup, Attack::Variants) && supports(Engine::Cryptsetup, Attack::Wordlist),
           QStringLiteral("passrecover: cryptsetup does variants and word lists"));
    report(supports(Engine::John, Attack::Mask) && supports(Engine::Hashcat, Attack::Mask),
           QStringLiteral("passrecover: John and hashcat do masks"));
}

void variantTests()
{
    const QStringList v = variants({QStringLiteral("Summer")});
    report(v.contains(QStringLiteral("Summer")), QStringLiteral("passrecover: the seed itself is tried"));
    report(v.contains(QStringLiteral("summer")) && v.contains(QStringLiteral("SUMMER")),
           QStringLiteral("passrecover: upper and lower case are tried"));
    report(v.contains(QStringLiteral("Summer1")) && v.contains(QStringLiteral("summer123")),
           QStringLiteral("passrecover: a digit or two on the end is tried"));
    report(v.contains(QStringLiteral("summer2026")), QStringLiteral("passrecover: a year on the end is tried"));
    report(v.contains(QStringLiteral("$umm3r")), QStringLiteral("passrecover: letter-for-symbol swaps are tried"));
    report(QSet<QString>(v.begin(), v.end()).size() == v.size(), QStringLiteral("passrecover: there are no duplicate candidates"));

    const QStringList capped = variants({QStringLiteral("abc"), QStringLiteral("def")}, 5);
    report(capped.size() <= 5, QStringLiteral("passrecover: the candidate count is capped"));

    report(variants({QStringLiteral("  ")}).isEmpty(), QStringLiteral("passrecover: blank seeds give nothing"));
}

void digitMaskTests()
{
    const QStringList four = digitMask(QStringLiteral("?d?d?d?d"));
    report(four.size() == 10000, QStringLiteral("passrecover: a 4-digit mask is 10000 PINs"));
    report(four.first() == QStringLiteral("0000") && four.last() == QStringLiteral("9999"),
           QStringLiteral("passrecover: PINs run 0000 to 9999, zero-padded"));
    report(digitMask(QStringLiteral("4")).size() == 10000, QStringLiteral("passrecover: a plain length works like a mask"));
    report(digitMask(QStringLiteral("?l?l")).isEmpty(), QStringLiteral("passrecover: a letter mask is not a digit PIN"));
    report(digitMask(QStringLiteral("?d?d?d?d?d?d?d?d?d?d")).isEmpty(), QStringLiteral("passrecover: too long a PIN is refused"));
    report(digitMask(QString()).isEmpty(), QStringLiteral("passrecover: an empty mask gives nothing"));
}

void scriptTests()
{
    QString s;

    // cryptsetup, per format: the right --type, --test-passphrase (read-only), the device, markers.
    scriptFor(Format::Luks, Engine::Cryptsetup, Attack::Wordlist, {}, &s);
    report(s.contains(QLatin1String("--test-passphrase")) && s.contains(QLatin1String("--type luks"))
               && s.contains(QLatin1String("/dev/sdz9")) && s.contains(QLatin1String(kStart)) && s.contains(QLatin1String(kDone)),
           QStringLiteral("passrecover: the LUKS cryptsetup script is read-only and complete"));
    report(!s.contains(QLatin1String("luksFormat")) && !s.contains(QLatin1String("luksAddKey"))
               && !s.contains(QLatin1String("luksChangeKey")) && !s.contains(QLatin1String("luksRemoveKey")),
           QStringLiteral("passrecover: the cryptsetup script never writes a key slot"));

    scriptFor(Format::VeraCrypt, Engine::Cryptsetup, Attack::Wordlist, {}, &s);
    report(s.contains(QLatin1String("--veracrypt")) && s.contains(QLatin1String("--type tcrypt")),
           QStringLiteral("passrecover: the VeraCrypt cryptsetup script passes --veracrypt"));

    scriptFor(Format::BitLocker, Engine::Cryptsetup, Attack::Wordlist, {}, &s);
    report(s.contains(QLatin1String("--type bitlk")), QStringLiteral("passrecover: the BitLocker cryptsetup script uses bitlk"));

    // John: pull the hash out with the right extractor, then crack it.
    scriptFor(Format::Luks, Engine::John, Attack::Wordlist, {}, &s);
    report(s.contains(QLatin1String("luks2john")) && s.contains(QLatin1String("--wordlist=")),
           QStringLiteral("passrecover: the John LUKS script extracts and runs a word list"));
    scriptFor(Format::BitLocker, Engine::John, Attack::Mask, QStringLiteral("?d?d?d?d?d?d"), &s);
    report(s.contains(QLatin1String("bitlocker2hashcat.py")) && s.contains(QLatin1String("--mask=")),
           QStringLiteral("passrecover: the John BitLocker mask script extracts and runs a mask"));
    scriptFor(Format::VeraCrypt, Engine::John, Attack::Wordlist, {}, &s);
    report(s.contains(QLatin1String("veracrypt2john")), QStringLiteral("passrecover: the John VeraCrypt script uses veracrypt2john"));

    // hashcat on LUKS decides at run time by version: LUKS2 → luks2hashcat.py + mode 34100,
    // LUKS1 → the device at mode 14600.
    scriptFor(Format::Luks, Engine::Hashcat, Attack::Wordlist, {}, &s);
    report(s.contains(QLatin1String("luks2hashcat")) && s.contains(QLatin1String("MODE=34100"))
               && s.contains(QLatin1String("MODE=14600")) && s.contains(QLatin1String("/dev/sdz9"))
               && s.contains(QLatin1String("Version:")),
           QStringLiteral("passrecover: the hashcat LUKS script picks the extractor and mode by version"));
    // BitLocker is a fixed mode 22100, extracted with bitlocker2hashcat.py; mask uses -a 3.
    scriptFor(Format::BitLocker, Engine::Hashcat, Attack::Mask, QStringLiteral("?d?d?d?d?d?d"), &s);
    report(s.contains(QLatin1String("MODE=22100")) && s.contains(QLatin1String("bitlocker2hashcat.py"))
               && s.contains(QLatin1String("-a 3")),
           QStringLiteral("passrecover: the hashcat BitLocker mask script uses 22100 and -a 3"));
}

void foundTests()
{
    const QString log = QStringLiteral("DISKANVIL-REC-START\nDISKANVIL-REC-TRY 40\nDISKANVIL-REC-FOUND hunter2\nDISKANVIL-REC-DONE\n");
    report(foundPassphrase(log) == QStringLiteral("hunter2"), QStringLiteral("passrecover: the found passphrase is read back"));

    const QString spaced = QStringLiteral("DISKANVIL-REC-FOUND correct horse battery\nDISKANVIL-REC-DONE\n");
    report(foundPassphrase(spaced) == QStringLiteral("correct horse battery"),
           QStringLiteral("passrecover: a passphrase with spaces survives"));

    const QString none = QStringLiteral("DISKANVIL-REC-START\nDISKANVIL-REC-NONE\nDISKANVIL-REC-DONE\n");
    report(foundPassphrase(none).isEmpty(), QStringLiteral("passrecover: no false find when nothing worked"));
}

void extractTests()
{
    const QString luks = extractScript(Format::Luks, QStringLiteral("/dev/sdz9"));
    report(luks.contains(QLatin1String("luks2john")) && luks.contains(QLatin1String("/dev/sdz9"))
               && luks.contains(QLatin1String(kHashBegin)) && luks.contains(QLatin1String(kHashEnd))
               && luks.contains(QLatin1String("cat ")),
           QStringLiteral("passrecover: the LUKS extract script runs luks2john and prints the hash"));
    const QString bl = extractScript(Format::BitLocker, QStringLiteral("/dev/sdz9"));
    report(bl.contains(QLatin1String("bitlocker2hashcat.py")) && bl.contains(QLatin1String("'/dev/sdz9'"))
               && !bl.contains(QLatin1String("-i '/dev/sdz9'"))
               && bl.contains(QLatin1String("grep -a '[$]bitlocker[$][02][$]'")),
           QStringLiteral("passrecover: the BitLocker extract runs bitlocker2hashcat.py and keeps MAC-verified $bitlocker$ lines"));

    const QString out = QStringLiteral("noise\nDISKANVIL-REC-HASH-BEGIN\n$luks$1$sha256$aes$xts-plain64$...\n"
                                       "DISKANVIL-REC-HASH-END\nDISKANVIL-REC-DONE\n");
    report(extractedHash(out) == QStringLiteral("$luks$1$sha256$aes$xts-plain64$..."),
           QStringLiteral("passrecover: the hash is read from between the markers"));
    report(extractedHash(QStringLiteral("DISKANVIL-REC-ERROR nope\n")).isEmpty(),
           QStringLiteral("passrecover: no hash when extraction failed"));

    report(crackingHint(Format::Luks).contains(QLatin1String("14600")), QStringLiteral("passrecover: LUKS hint names hashcat 14600"));
    report(crackingHint(Format::BitLocker).contains(QLatin1String("22100")), QStringLiteral("passrecover: BitLocker hint names hashcat 22100"));
    report(!crackingHint(Format::VeraCrypt).isEmpty(), QStringLiteral("passrecover: VeraCrypt has a cracking hint"));
}

// The built-in (in-process) engine's BitLocker maths, checked against hashcat's own published test
// vector for mode 22100 (its example password is "hashcat"). This needs no drive and no tools, so
// it proves the stretch + AES-CCM path is correct wherever it runs - including the Windows build.
void builtinBitlockerTests()
{
    const QString vec = QStringLiteral(
        "$bitlocker$1$16$6f972989ddc209f1eccf07313a7266a2$1048576$12$3a33a8eaff5e6f81d907b591$60$"
        "316b0f6d4cb445fb056f0e3e0633c413526ff4481bbf588917b70a4e8f8075f5ceb45958a800b42cb7ff9b7f5e17c6145bf8561ea86f52d3592059fb");
    const passverify::Result good = passverify::bitlkTestHash(vec, QByteArray("hashcat"));
    report(good.matched && good.usable,
           QStringLiteral("passrecover: built-in engine cracks hashcat's BitLocker test vector"), good.error);
    const passverify::Result bad = passverify::bitlkTestHash(vec, QByteArray("not-the-password"));
    report(!bad.matched && bad.usable,
           QStringLiteral("passrecover: built-in engine rejects a wrong BitLocker password (MAC check)"));
}

void builtinVeracryptTests()
{
    // The real 512-byte header of a VeraCrypt AES/SHA-512 volume whose passphrase is "banana"
    // (created once with veracrypt --create, then captured). This keeps the test self-contained, so
    // it runs in CI and on Windows without the veracrypt tool present.
    const QByteArray header = QByteArray::fromBase64(QByteArray(
        "pfvhreawgVxW9A8FLtC5bYWWqyNtXduL7aapqJKt6ke1Dtvm4XN2z+CJjmq0XoDg6E49wQk5ceIx69RbQDNRNUbwWoJ5FEjeGIzU"
        "N34+xhHzZmk16zMWB2/QBQBaSRyavrMit08cjlaYgWwG/ZKqy0NyUP6DGTuERKs0VdTe4RGSpGHUwzGTzzsGm/eGkOpPkGqo1cmP"
        "dXlnzoRF5WJcoAvLmFUOALZrdzQ+pdMyrlUTnSAfJ3XG17wtlnyoOpi9D5Ow3tQi0fQpGFMD3zVkL118nnHjd4xi1lz1NEspqM/D"
        "M5xHTVzF9c/W8XpKL/Zh1kcGKzDtZtVhbdgTJP9HZQEN5vZyWcQKPKgc8TetKgCWr8GcXI8pF8YCvHNg2BDEz8XglzFByxSJMDuF"
        "0c91QaHufmhDjQfZUHYAb+iaDc3QPRnPXOmctO6jCPspiVrCdoSIePV0sZ8gc+v66Z/qhIsv4oEKVPgUWtNXJdr0tazzE3wmpFCl"
        "Y4ycNkN+JWTDVrJnqGfSsnkhrChBLXLL21zjJN1VEHE+TAiZB+qZfp++EJ6MRHRexsMuCLbUilCAsQuH72VB5Avv/2tNMG7bckN6"
        "CPpmEn1iRKfFU6KUp969bAjmIIjEmwNzrXDFGb4f2AyMEOVlYLBwY1W5g2v0uYMwBysrVY5VNAT3peNaaGE="));
    QTemporaryFile vol;
    if (!vol.open() || vol.write(header) != header.size()) {
        report(false, QStringLiteral("passrecover: could not write the VeraCrypt test header"));
        return;
    }
    vol.flush();
    const passverify::Result good = passverify::veraTest(vol.fileName(), QByteArray("banana"));
    report(good.matched && good.usable,
           QStringLiteral("passrecover: built-in engine unlocks a VeraCrypt AES/SHA-512 header"), good.error);
    const passverify::Result bad = passverify::veraTest(vol.fileName(), QByteArray("not-banana"));
    report(!bad.matched && bad.usable,
           QStringLiteral("passrecover: built-in engine rejects a wrong VeraCrypt passphrase (magic+CRC check)"));
}

} // namespace

void passrecoverTests()
{
    detectTests();
    matrixTests();
    variantTests();
    digitMaskTests();
    scriptTests();
    foundTests();
    extractTests();
    builtinBitlockerTests();
    builtinVeracryptTests();
}
