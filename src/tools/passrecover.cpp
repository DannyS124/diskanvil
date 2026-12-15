// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#include "passrecover.h"

#include <QCoreApplication>
#include <QFile>
#include <QSet>

namespace passrecover {

namespace {

// A word wrapped for the shell, single-quoted with any inner quote escaped.
QString q(const QString &text)
{
    QString out = text;
    out.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
    return QLatin1Char('\'') + out + QLatin1Char('\'');
}

// cryptsetup's --type for a format, with the extra flag VeraCrypt needs.
QString cryptsetupTypeArgs(Format format)
{
    switch (format) {
    case Format::Luks:
        return QStringLiteral("--type luks");
    case Format::VeraCrypt:
        return QStringLiteral("--type tcrypt --veracrypt");
    case Format::BitLocker:
        return QStringLiteral("--type bitlk");
    case Format::None:
        break;
    }
    return QString();
}

// The John/hashcat extractor that reads a format's header into a crackable hash.
QString extractorName(Format format)
{
    switch (format) {
    case Format::Luks:
        return QStringLiteral("luks2john");
    case Format::VeraCrypt:
        return QStringLiteral("veracrypt2john");
    case Format::BitLocker:
        // hashcat's own extractor: it jumps straight to the FVE metadata by the header's offset
        // pointers (seconds, not a whole-drive scan) and prints proper $bitlocker$ mode-22100 hashes.
        // john's bitlocker2john only dumped raw VMK material and scanned the entire device, so we
        // don't use it here.
        return QStringLiteral("bitlocker2hashcat.py");
    case Format::None:
        break;
    }
    return QString();
}

// Bash that runs the already-found extractor ($EX) into the hash file and leaves the tool's full
// output in $ERR for error messages; the caller then checks whether the hash file is non-empty.
// bitlocker2john is special twice over: it needs "-i <image>", and it prints pages of human-readable
// detail (nonces, VMKs, salts) alongside the real "$bitlocker$…" lines — so for it we keep only the
// hash lines. luks2john / luks2hashcat / veracrypt2john already emit a clean hash on stdout.
QStringList extractToHash(Format format, const QString &quotedDev, const QString &quotedHash)
{
    QStringList s;
    if (format == Format::BitLocker) {
        // bitlocker2hashcat.py (the extractor named for BitLocker) takes the device as a positional
        // argument and prints "$bitlocker$<type>$..." lines after some progress text. Force line-
        // buffering (SB) so each line flushes at once, and grep with -a so a stray binary byte in the
        // output can't flip grep into "binary file matches" mode and silently drop every hash line.
        s << QStringLiteral("SB=; command -v stdbuf >/dev/null 2>&1 && SB='stdbuf -oL -eL'");
        s << QStringLiteral("RAW=$(timeout 600 $SB \"$EX\" %1 2>&1)").arg(quotedDev);
        // Keep only the MAC-verified types: 0 = user password, 2 = recovery key. The no-MAC variants
        // (1, 3) are faster but can report a wrong passphrase as a hit, so we never crack those.
        s << QStringLiteral("printf '%s\\n' \"$RAW\" | grep -a '[$]bitlocker[$][02][$]' > %1").arg(quotedHash);
        s << QStringLiteral("ERR=$RAW");
    } else {
        s << QStringLiteral("ERR=$(timeout 600 \"$EX\" %1 2>&1 >%2)").arg(quotedDev, quotedHash);
    }
    return s;
}

// hashcat's numeric mode for a format; -1 when hashcat can't take it.
int hashcatMode(Format format)
{
    switch (format) {
    case Format::Luks:
        return 14600; // reads the LUKS device directly as the hash
    case Format::BitLocker:
        return 22100;
    case Format::VeraCrypt:
    case Format::None:
        break;
    }
    return -1;
}

// A shell snippet that defines find_tool: look up a helper on PATH, then in John's own dirs.
QString findToolFn()
{
    return QStringLiteral(
        "find_tool() { for c in \"$@\"; do command -v \"$c\" >/dev/null 2>&1 && { echo \"$c\"; return 0; }; "
        "for d in /usr/share/diskanvil/tools /usr/local/share/diskanvil/tools /usr/lib/john /usr/share/john "
        "/usr/lib64/john /usr/libexec/john /usr/share/hashcat/tools /usr/lib/hashcat/tools; do "
        "[ -x \"$d/$c\" ] && { echo \"$d/$c\"; return 0; }; done; done; return 1; }\n");
}

} // namespace

Format detect(const QString &fsType)
{
    if (fsType == QLatin1String("crypto_LUKS"))
        return Format::Luks;
    if (fsType == QLatin1String("BitLocker"))
        return Format::BitLocker;
    // What UDisks hands back for VeraCrypt/TrueCrypt, or can't name.
    if (fsType == QLatin1String("crypto_TCRYPT") || fsType == QLatin1String("crypto_unknown"))
        return Format::VeraCrypt;
    return Format::None;
}

QString formatName(Format format)
{
    switch (format) {
    case Format::Luks:
        return QStringLiteral("LUKS");
    case Format::VeraCrypt:
        return QStringLiteral("VeraCrypt / TrueCrypt");
    case Format::BitLocker:
        return QStringLiteral("BitLocker");
    case Format::None:
        break;
    }
    return QString();
}

bool supported(Format format, Engine engine)
{
    if (format == Format::None)
        return false;
    if (engine == Engine::Cryptsetup)
        return true; // works for all three
    if (engine == Engine::John)
        return true; // luks2john / veracrypt2john / bitlocker2john
    // hashcat: LUKS and BitLocker only.
    return format == Format::Luks || format == Format::BitLocker;
}

bool supports(Engine engine, Attack attack)
{
    if (attack == Attack::Mask && engine == Engine::Cryptsetup)
        return false; // only a digit PIN, which the dialog turns into a wordlist instead
    return true;
}

QStringList variants(const QStringList &seeds, int cap)
{
    static const QStringList suffixes = {QString(),
                                         QStringLiteral("1"),
                                         QStringLiteral("12"),
                                         QStringLiteral("123"),
                                         QStringLiteral("1234"),
                                         QStringLiteral("!"),
                                         QStringLiteral("."),
                                         QStringLiteral("?"),
                                         QStringLiteral("@"),
                                         QStringLiteral("2023"),
                                         QStringLiteral("2024"),
                                         QStringLiteral("2025"),
                                         QStringLiteral("2026")};

    QStringList out;
    QSet<QString> seen;
    auto add = [&](const QString &candidate) {
        if (candidate.isEmpty() || seen.contains(candidate) || out.size() >= cap)
            return;
        seen.insert(candidate);
        out << candidate;
    };

    for (const QString &raw : seeds) {
        const QString seed = raw.trimmed();
        if (seed.isEmpty())
            continue;

        // Different shapes of the word itself: as typed, lower, upper, Capitalised, and the
        // usual letter-for-symbol swaps on the lower-case form.
        QStringList bases = {seed, seed.toLower(), seed.toUpper()};
        QString cap1 = seed.toLower();
        if (!cap1.isEmpty())
            cap1[0] = cap1.at(0).toUpper();
        bases << cap1;
        QString leet = seed.toLower();
        leet.replace(QLatin1Char('a'), QLatin1Char('@'))
            .replace(QLatin1Char('e'), QLatin1Char('3'))
            .replace(QLatin1Char('i'), QLatin1Char('1'))
            .replace(QLatin1Char('o'), QLatin1Char('0'))
            .replace(QLatin1Char('s'), QLatin1Char('$'));
        bases << leet;

        QSet<QString> baseSeen;
        for (const QString &base : bases) {
            if (base.isEmpty() || baseSeen.contains(base))
                continue;
            baseSeen.insert(base);
            for (const QString &suffix : suffixes)
                add(base + suffix);
            if (out.size() >= cap)
                return out;
        }
    }
    return out;
}

QStringList commonList()
{
    // The bundled list (data/wordlists/common-passwords.txt), built into the program as a
    // resource. Comment and blank lines are skipped. If it isn't there, the short list below
    // still gives a quick pass.
    QFile file(QStringLiteral(":/data/wordlists/common-passwords.txt"));
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QStringList words;
        while (!file.atEnd()) {
            const QString line = QString::fromUtf8(file.readLine()).trimmed();
            if (!line.isEmpty() && !line.startsWith(QLatin1Char('#')))
                words << line;
        }
        if (!words.isEmpty())
            return words;
    }

    return {QStringLiteral("password"),    QStringLiteral("Password1"),  QStringLiteral("123456"),
            QStringLiteral("12345678"),     QStringLiteral("123456789"),  QStringLiteral("1234567890"),
            QStringLiteral("qwerty"),       QStringLiteral("qwerty123"),  QStringLiteral("letmein"),
            QStringLiteral("admin"),        QStringLiteral("welcome"),    QStringLiteral("welcome1"),
            QStringLiteral("abc123"),       QStringLiteral("password1"),  QStringLiteral("password123"),
            QStringLiteral("iloveyou"),     QStringLiteral("monkey"),     QStringLiteral("dragon"),
            QStringLiteral("sunshine"),     QStringLiteral("princess"),   QStringLiteral("football"),
            QStringLiteral("changeme"),     QStringLiteral("secret"),     QStringLiteral("master"),
            QStringLiteral("passw0rd"),     QStringLiteral("P@ssw0rd"),   QStringLiteral("trustno1"),
            QStringLiteral("whatever"),     QStringLiteral("superman"),   QStringLiteral("000000"),
            QStringLiteral("111111"),       QStringLiteral("1234"),       QStringLiteral("0000")};
}

QStringList digitMask(const QString &mask, int cap)
{
    // Accept either "?d?d?d?d" or a plain length like "4".
    int length = 0;
    const QString trimmed = mask.trimmed();
    bool isNumber = false;
    const int asNumber = trimmed.toInt(&isNumber);
    if (isNumber) {
        length = asNumber;
    } else {
        QString rest = trimmed;
        while (rest.startsWith(QLatin1String("?d"))) {
            rest.remove(0, 2);
            ++length;
        }
        if (!rest.isEmpty())
            return {}; // something other than digit placeholders
    }
    if (length <= 0 || length > 9)
        return {};

    quint64 total = 1;
    for (int i = 0; i < length; ++i)
        total *= 10;
    if (total > quint64(cap))
        return {};

    QStringList out;
    out.reserve(int(total));
    for (quint64 i = 0; i < total; ++i)
        out << QStringLiteral("%1").arg(i, length, 10, QLatin1Char('0'));
    return out;
}

QString script(const Job &job)
{
    const QString dev = q(job.device);
    // The candidates come from whatever the dialog prepared: the built-in list and the remembered-
    // variants are written to kWords, but a word list the person chose is used from its own path.
    const QString wordsPath = job.wordlistPath.isEmpty() ? QString::fromLatin1(kWords) : job.wordlistPath;
    const QString words = q(wordsPath);
    const QString hash = q(QLatin1String(kHash));
    const QString pot = q(QLatin1String(kPot));
    // Scratch files for the parallel cryptsetup engine: a sentinel carrying the found passphrase (its
    // presence also tells the other workers to stop) and a running tally of how many were tried.
    const QString foundRaw = QStringLiteral("/tmp/diskanvil-rec.found");
    const QString progRaw = QStringLiteral("/tmp/diskanvil-rec.prog");
    const QString cancelRaw = QLatin1String(kCancel);
    const QString found = q(foundRaw);
    const QString prog = q(progRaw);
    const QString cancel = q(cancelRaw);

    QStringList s;
    s << QStringLiteral("set +e");
    s << QStringLiteral("export LC_ALL=C");
    // These scratch files hold key material; keep them private and remove them on any exit so
    // nothing root-owned and readable is left behind in /tmp.
    s << QStringLiteral("umask 077");
    s << QStringLiteral("trap 'rm -f %1 %2 %3 %4 %5' EXIT")
             .arg(QLatin1String(kHash), QLatin1String(kPot)).arg(foundRaw, progRaw, cancelRaw);
    // Never trust a leftover from before - a stale cancel file would stop the new run at once.
    s << QStringLiteral("rm -f %1 %2 %3").arg(hash, pot, cancel);
    s << QStringLiteral("echo %1").arg(QLatin1String(kStart));

    if (job.engine == Engine::Cryptsetup) {
        // Try each candidate straight against the drive. --test-passphrase only reads; it never
        // unlocks or writes, and the passphrase goes in on stdin so it never shows in a process list.
        // The tries run in parallel across the chosen number of cores: a shared sentinel file carries
        // the hit (its presence also stops the others), and `nice` keeps the desktop responsive.
        const QString typeArgs = cryptsetupTypeArgs(job.format);
        s << QStringLiteral("[ -s %1 ] || { echo '%2 no candidate passphrases'; echo %3; exit 1; }")
                 .arg(words, QLatin1String(kError), QLatin1String(kDone));
        s << QStringLiteral("export DA_ARGS='%1'").arg(typeArgs);
        s << QStringLiteral("export DA_DEV=%1").arg(dev);
        s << QStringLiteral("export DA_FOUND=%1").arg(found);
        s << QStringLiteral("export DA_STOP=%1").arg(cancel);
        s << QStringLiteral("export DA_PROG=%1").arg(prog);
        s << QStringLiteral(": > \"$DA_PROG\"");
        s << QStringLiteral("CORES=$(nproc 2>/dev/null || echo 2)");
        switch (job.cores) {
        case Cores::One:  s << QStringLiteral("P=1"); break;
        case Cores::Half: s << QStringLiteral("P=$(( (CORES + 1) / 2 ))"); break;
        case Cores::All:  s << QStringLiteral("P=$CORES"); break;
        }
        s << QStringLiteral("[ \"$P\" -lt 1 ] && P=1");
        // Argon2 (LUKS2) allocates a lot of memory per try; cap the workers so parallel tries can't
        // run the machine out of RAM. luksDump is empty for BitLocker/VeraCrypt, so there is no cap.
        s << QStringLiteral("MEM=$(cryptsetup luksDump \"$DA_DEV\" 2>/dev/null | awk '/Memory:/{print $2; exit}')");
        s << QStringLiteral("if [ -n \"$MEM\" ] && [ \"$MEM\" -gt 0 ]; then "
                            "AV=$(awk '/MemAvailable/{print $2; exit}' /proc/meminfo 2>/dev/null || echo 1048576); "
                            "SAFE=$(( AV / (MEM * 2) )); [ \"$SAFE\" -lt 1 ] && SAFE=1; "
                            "[ \"$P\" -gt \"$SAFE\" ] && P=$SAFE; fi");
        s << QStringLiteral("echo \"[DiskAnvil] Trying on $P of $CORES CPU core(s)…\"");
        // Report the running count every couple of seconds until a worker records a hit.
        s << QStringLiteral("( while [ ! -e \"$DA_FOUND\" ] && [ ! -e \"$DA_STOP\" ]; do "
                            "c=$(wc -l < \"$DA_PROG\" 2>/dev/null); "
                            "echo \"%1 ${c:-0}\"; sleep 2; done ) &").arg(QLatin1String(kTry));
        s << QStringLiteral("RPID=$!");
        // One worker per candidate: skip at once if another already found it, or if the dialog asked
        // to stop (DA_STOP appears), record a hit in the sentinel, and exit 255 so xargs stops
        // launching the rest. So Stop halts the whole swarm even when the app can't signal root.
        s << QStringLiteral("nice -n 10 xargs -P \"$P\" -d '\\n' -n 1 sh -c '"
                            "{ [ -e \"$DA_FOUND\" ] || [ -e \"$DA_STOP\" ]; } && exit 255; "
                            "if printf \"%s\\n\" \"$1\" | cryptsetup open --test-passphrase $DA_ARGS \"$DA_DEV\" "
                            ">/dev/null 2>&1; then printf \"%s\" \"$1\" > \"$DA_FOUND\"; exit 255; fi; "
                            "echo x >> \"$DA_PROG\"' _ < %1").arg(words);
        s << QStringLiteral("kill \"$RPID\" 2>/dev/null; wait \"$RPID\" 2>/dev/null");
        s << QStringLiteral("if [ -e %1 ]; then printf '%2 %s\\n' \"$(cat %1)\"; echo %3; exit 0; fi")
                 .arg(found, QLatin1String(kFound), QLatin1String(kDone));
        s << QStringLiteral("echo %1").arg(QLatin1String(kNone));
        s << QStringLiteral("echo %1").arg(QLatin1String(kDone));
        return s.join(QLatin1Char('\n')) + QLatin1Char('\n');
    }

    // John and hashcat both crack a hash pulled out of the header.
    s << findToolFn();

    if (job.engine == Engine::John) {
        // John only reads its own *2john hash format (luks2john is LUKS1-only in practice).
        const QString tool = extractorName(job.format);
        s << QStringLiteral("EX=$(find_tool %1) || { echo '%2 %1 is not installed'; echo %3; exit 1; }")
                 .arg(q(tool), QLatin1String(kError), QLatin1String(kDone));
        s << extractToHash(job.format, dev, hash);
        s << QStringLiteral("[ -s %1 ] || { echo \"%2 couldn't get a crackable hash from this drive ($ERR). Its "
                            "encryption may be too new for John; try 'against the drive' instead.\"; echo %3; exit 1; }")
                 .arg(hash, QLatin1String(kError), QLatin1String(kDone));
        s << QStringLiteral("JOHN=$(find_tool john) || { echo '%1 john is not installed'; echo %2; exit 1; }")
                 .arg(QLatin1String(kError), QLatin1String(kDone));
        QString run = QStringLiteral("\"$JOHN\" --pot=%1").arg(pot);
        if (job.attack == Attack::Mask)
            run += QStringLiteral(" --mask=%1").arg(q(job.mask));
        else
            run += QStringLiteral(" --wordlist=%1").arg(words);
        run += QStringLiteral(" %1").arg(hash);
        s << run;
        // --show reprints the cracked entries as login:password; the password is the 2nd field.
        // Only read it when the potfile actually has a crack, so a failed run can't be misread.
        s << QStringLiteral("PASS=");
        s << QStringLiteral("[ -s %1 ] && PASS=$(\"$JOHN\" --pot=%1 --show %2 2>/dev/null | grep -v 'password hash' "
                            "| grep ':' | head -n1 | cut -d: -f2-)")
                 .arg(pot, hash);
    } else { // hashcat
        s << QStringLiteral("HC=$(find_tool hashcat) || { echo '%1 hashcat is not installed'; echo %2; exit 1; }")
                 .arg(QLatin1String(kError), QLatin1String(kDone));
        // Force line-buffering so hashcat's status reaches the app live; without it, output through the
        // pkexec pipe is block-buffered and the log looks dead for the whole run. stdbuf is optional.
        s << QStringLiteral("SB=; command -v stdbuf >/dev/null 2>&1 && SB='stdbuf -oL -eL'");
        s << QStringLiteral("echo '[DiskAnvil] Reading the hash from the drive…'");
        // MODE and TARGET are decided below (at run time for LUKS, since the right tool and hashcat
        // mode depend on the LUKS version — which the static code can't know).
        if (job.format == Format::Luks) {
            s << QStringLiteral("VER=$(cryptsetup luksDump %1 2>/dev/null | awk '/^Version:/{print $2; exit}')").arg(dev);
            s << QStringLiteral("if [ \"$VER\" = 2 ]; then");
            // LUKS2: hashcat mode 34100 via its own extractor (argon2 + SHA-256 + AES only).
            s << QStringLiteral("  EX=$(find_tool luks2hashcat.py luks2hashcat) || { echo '%1 luks2hashcat.py is not "
                                "installed (it ships with hashcat)'; echo %2; exit 1; }")
                     .arg(QLatin1String(kError), QLatin1String(kDone));
            s << extractToHash(Format::Luks, dev, hash);
            s << QStringLiteral("  [ -s %1 ] || { echo \"%2 couldn't extract a LUKS2 hash ($ERR). hashcat only takes "
                                "LUKS2 that uses argon2 + SHA-256 + AES; otherwise use 'against the drive'.\"; echo %3; "
                                "exit 1; }")
                     .arg(hash, QLatin1String(kError), QLatin1String(kDone));
            s << QStringLiteral("  MODE=34100; TARGET=%1").arg(hash);
            s << QStringLiteral("else");
            // LUKS1: hashcat mode 14600 reads the device header directly.
            s << QStringLiteral("  MODE=14600; TARGET=%1").arg(dev);
            s << QStringLiteral("fi");
        } else { // BitLocker
            const QString tool = extractorName(job.format);
            s << QStringLiteral("EX=$(find_tool %1) || { echo '%2 %1 is not installed'; echo %3; exit 1; }")
                     .arg(q(tool), QLatin1String(kError), QLatin1String(kDone));
            s << extractToHash(job.format, dev, hash);
            s << QStringLiteral("[ -s %1 ] || { echo \"%2 couldn't get a crackable hash from this drive ($ERR).\"; "
                                "echo %3; exit 1; }")
                     .arg(hash, QLatin1String(kError), QLatin1String(kDone));
            s << QStringLiteral("MODE=%1; TARGET=%2").arg(QString::number(hashcatMode(job.format)), hash);
        }
        // Piped (not a terminal) hashcat shows no live screen, so the log would look dead while the GPU
        // works. --status --status-timer prints a progress block on a timer so there is visible output.
        s << QStringLiteral("echo '[DiskAnvil] Starting hashcat on the GPU. Building the GPU kernel on the "
                            "first run can take up to a minute with no output — this is normal.'");
        // A hashcat left over from an earlier run that was stopped keeps holding GPU memory and would
        // starve this one (the app can't kill it — pkexec detaches it as root — but this run can, by
        // the PID we stored). Clear it, then record this run's PID so a future run can do the same.
        s << QStringLiteral("HCPID=/tmp/diskanvil-rec.hcpid");
        s << QStringLiteral("[ -f \"$HCPID\" ] && kill -9 \"$(cat \"$HCPID\" 2>/dev/null)\" 2>/dev/null");
        s << QStringLiteral("rm -f \"$HCPID\"");
        // -D 2 = GPU devices only (full graphics card, not split with the CPU); -w 3 = high workload
        // so it pushes the card hard. --force gets past a missing CUDA SDK by using the OpenCL/HIP path.
        QString run = QStringLiteral("$SB \"$HC\" -m \"$MODE\" --potfile-path=%1 -D 2 -w 3 --force "
                                     "--status --status-timer=5").arg(pot);
        if (job.attack == Attack::Mask)
            run += QStringLiteral(" -a 3 \"$TARGET\" %1").arg(q(job.mask));
        else
            run += QStringLiteral(" -a 0 \"$TARGET\" %1").arg(words);
        // Run in the background so we can capture the PID (for the cleanup above), then wait on it.
        s << (run + QStringLiteral(" &"));
        s << QStringLiteral("HC_RUN=$!");
        s << QStringLiteral("echo \"$HC_RUN\" > \"$HCPID\"");
        // Watch for the dialog's Stop (the cancel file): kill hashcat at once so the GPU stops instead
        // of running on after Stop. A signal from the app can't reach a root-owned hashcat; this can.
        s << QStringLiteral("( while kill -0 \"$HC_RUN\" 2>/dev/null; do "
                            "[ -e %1 ] && { kill -9 \"$HC_RUN\" 2>/dev/null; break; }; sleep 1; done ) &")
                 .arg(cancel);
        s << QStringLiteral("WPID=$!");
        s << QStringLiteral("wait \"$HC_RUN\"; rc=$?");
        s << QStringLiteral("kill \"$WPID\" 2>/dev/null; wait \"$WPID\" 2>/dev/null");
        s << QStringLiteral("rm -f \"$HCPID\"");
        // hashcat writes the potfile only on a genuine crack, so read the result from there — never
        // from --show's stdout, which also prints diagnostics that must not be mistaken for a match.
        s << QStringLiteral("PASS=");
        s << QStringLiteral("[ -s %1 ] && PASS=$(\"$HC\" -m \"$MODE\" --potfile-path=%1 --show \"$TARGET\" 2>/dev/null "
                            "| head -n1 | cut -d: -f2-)")
                 .arg(pot);
        // An exit that is neither 'cracked' (0) nor 'exhausted' (1) is a real failure. The most common
        // one is the graphics card being out of free memory (other GPU apps, or a stuck earlier run),
        // which reads as 'Not enough allocatable device memory'. Name that cause; don't invent a match.
        s << QStringLiteral("if [ -z \"$PASS\" ] && [ \"$rc\" -ne 0 ] && [ \"$rc\" -ne 1 ]; then "
                            "echo \"%1 hashcat couldn't run on the GPU (rc=$rc). This is usually the graphics card being "
                            "low on free memory — close other GPU apps (browser, games) and retry, or use the 'against "
                            "the drive' engine.\"; echo %2; exit 1; fi")
                 .arg(QLatin1String(kError), QLatin1String(kDone));
    }

    s << QStringLiteral("if [ -n \"$PASS\" ]; then printf '%1 %s\\n' \"$PASS\"; else echo %2; fi")
             .arg(QLatin1String(kFound), QLatin1String(kNone));
    s << QStringLiteral("echo %1").arg(QLatin1String(kDone));
    return s.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

QString foundPassphrase(const QString &output)
{
    const QString marker = QLatin1String(kFound) + QLatin1Char(' ');
    const QStringList lines = output.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.startsWith(marker))
            return line.mid(marker.size());
    }
    return QString();
}

QString extractScript(Format format, const QString &device)
{
    const QString dev = q(device);
    const QString hash = q(QLatin1String(kHash));

    QStringList s;
    s << QStringLiteral("set +e");
    s << QStringLiteral("export LC_ALL=C");
    // The hash is key material; keep it private and remove it on any exit (we print it to stdout).
    s << QStringLiteral("umask 077");
    s << QStringLiteral("trap 'rm -f %1' EXIT").arg(QLatin1String(kHash));
    s << QStringLiteral("rm -f %1").arg(hash);
    s << findToolFn();

    if (format == Format::Luks) {
        // Pick the extractor by LUKS version: LUKS2 → luks2hashcat.py ($luks$2$…, hashcat mode
        // 34100, crackable on a real GPU elsewhere); LUKS1 → luks2john ($luks$1$…, hashcat 14600).
        s << QStringLiteral("VER=$(cryptsetup luksDump %1 2>/dev/null | awk '/^Version:/{print $2; exit}')").arg(dev);
        s << QStringLiteral("if [ \"$VER\" = 2 ]; then EX=$(find_tool luks2hashcat.py luks2hashcat); "
                            "else EX=$(find_tool luks2john); fi");
        s << QStringLiteral("[ -n \"$EX\" ] || { echo '%1 the hash extractor (luks2hashcat.py / luks2john) is not "
                            "installed'; echo %2; exit 1; }")
                 .arg(QLatin1String(kError), QLatin1String(kDone));
    } else {
        s << QStringLiteral("EX=$(find_tool %1) || { echo '%2 %1 is not installed'; echo %3; exit 1; }")
                 .arg(q(extractorName(format)), QLatin1String(kError), QLatin1String(kDone));
    }
    s << extractToHash(format, dev, hash);
    s << QStringLiteral("[ -s %1 ] || { echo \"%2 couldn't get a crackable hash from this drive ($ERR). Its "
                        "encryption may be too new for the installed tools.\"; echo %3; exit 1; }")
             .arg(hash, QLatin1String(kError), QLatin1String(kDone));
    s << QStringLiteral("echo %1").arg(QLatin1String(kHashBegin));
    s << QStringLiteral("cat %1").arg(hash);
    s << QStringLiteral("echo %1").arg(QLatin1String(kHashEnd));
    s << QStringLiteral("echo %1").arg(QLatin1String(kDone));
    return s.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

QString extractedHash(const QString &output)
{
    const int begin = output.indexOf(QLatin1String(kHashBegin));
    const int end = output.indexOf(QLatin1String(kHashEnd));
    if (begin < 0 || end < 0 || end <= begin)
        return QString();
    const int from = output.indexOf(QLatin1Char('\n'), begin);
    if (from < 0 || from > end)
        return QString();
    return output.mid(from + 1, end - from - 1).trimmed();
}

QString crackingHint(Format format)
{
    switch (format) {
    case Format::Luks:
        return QCoreApplication::translate(
            "passrecover", "Crack it with hashcat: a $luks$2$ hash is LUKS2 (mode 34100), a $luks$1$ hash is LUKS1 (mode 14600). "
            "John the Ripper also reads LUKS1.");
    case Format::BitLocker:
        return QCoreApplication::translate("passrecover", "Crack it with hashcat mode 22100, or John the Ripper.");
    case Format::VeraCrypt:
        return QCoreApplication::translate(
            "passrecover", "Crack it with John the Ripper, or hashcat's VeraCrypt modes (13711–13783, by cipher and hash).");
    case Format::None:
        break;
    }
    return QString();
}

} // namespace passrecover
