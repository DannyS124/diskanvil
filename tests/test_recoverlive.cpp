// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

// Recover a Forgotten Passphrase, end to end: the real scripts the worker generates, run against
// a real LUKS container with a known passphrase. It works on a plain file (not a device node), so
// it needs no root — which is how it catches the script-level bugs the unit tests can't see:
// an undefined shell function, a wrong cryptsetup flag, a bad quote, an extractor that chokes.
//
// Needs cryptsetup on PATH; skips with a note if it isn't there.

#include "testkit.h"

#include "../src/tools/passrecover.h"
#include "../src/tools/passverify.h"

#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace passrecover;

namespace {

QString runScript(const QString &script)
{
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.start(QStringLiteral("bash"), {QStringLiteral("-c"), script});
    p.waitForFinished(120000);
    return QString::fromLocal8Bit(p.readAll());
}

bool makeLuks(const QString &path, const QString &pass, const QString &type)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || !f.resize(32ll * 1024 * 1024))
        return false;
    f.close();
    QProcess p;
    p.start(QStringLiteral("cryptsetup"),
            {QStringLiteral("luksFormat"), QStringLiteral("--type"), type, QStringLiteral("--pbkdf"), QStringLiteral("pbkdf2"),
             QStringLiteral("--pbkdf-force-iterations"), QStringLiteral("1000"), QStringLiteral("--batch-mode"), path, QStringLiteral("-")});
    if (!p.waitForStarted(5000))
        return false;
    p.write(pass.toUtf8());
    p.closeWriteChannel();
    p.waitForFinished(60000);
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

// Like makeLuks but with the exact cryptsetup arguments given, so a test can pick the version,
// cipher and KDF (Argon2, aes-xts, ...). The path and the stdin passphrase marker are appended.
bool makeLuksRaw(const QString &path, const QString &pass, const QStringList &args)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || !f.resize(32ll * 1024 * 1024))
        return false;
    f.close();
    QProcess p;
    p.start(QStringLiteral("cryptsetup"), args + QStringList{path, QStringLiteral("-")});
    if (!p.waitForStarted(5000))
        return false;
    p.write(pass.toUtf8());
    p.closeWriteChannel();
    p.waitForFinished(60000);
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

bool writeWords(const QStringList &words)
{
    QFile f{QLatin1String(kWords)};
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    for (const QString &w : words)
        f.write(w.toUtf8() + '\n');
    return true;
}

bool makeVeraCrypt(const QString &path, const QString &pass)
{
    QProcess p;
    p.start(QStringLiteral("veracrypt"),
            {QStringLiteral("--text"), QStringLiteral("--create"), path, QStringLiteral("--size"), QStringLiteral("10M"),
             QStringLiteral("--password"), pass, QStringLiteral("--volume-type"), QStringLiteral("normal"),
             QStringLiteral("--encryption"), QStringLiteral("AES"), QStringLiteral("--hash"), QStringLiteral("sha-512"),
             QStringLiteral("--filesystem"), QStringLiteral("FAT"), QStringLiteral("--pim"), QStringLiteral("0"),
             QStringLiteral("--keyfiles"), QString(), QStringLiteral("--random-source"), QStringLiteral("/dev/urandom")});
    if (!p.waitForStarted(5000))
        return false;
    p.waitForFinished(120000);
    return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
}

Job luksJob(const QString &device, Engine engine, Attack attack)
{
    Job j;
    j.format = Format::Luks;
    j.device = device;
    j.engine = engine;
    j.attack = attack;
    j.wordlistPath = QLatin1String(kWords);
    return j;
}

} // namespace

void recoverLiveTests()
{
    if (QStandardPaths::findExecutable(QStringLiteral("cryptsetup")).isEmpty()) {
        out << "SKIP  recover-live: cryptsetup isn't installed" << Qt::endl;
        return;
    }

    QTemporaryDir dir;
    const QString img = dir.filePath(QStringLiteral("luks2.img"));
    if (!makeLuks(img, QStringLiteral("banana"), QStringLiteral("luks2"))) {
        report(false, QStringLiteral("recover-live: couldn't make a test LUKS2 container"));
        return;
    }
    report(true, QStringLiteral("recover-live: made a LUKS2 test container"));

    // 0. The built-in engine (passverify): our own in-process check, no cryptsetup and no kernel, so
    // it is what makes recovery work on Windows. It must crack the same containers and never report a
    // wrong passphrase. Argon2 is the case hashcat can't crack - the whole reason for this engine.
    {
        passverify::Result good = passverify::luksTest(img, QByteArray("banana"));
        report(good.matched, QStringLiteral("recover-live: built-in engine cracks LUKS2 (pbkdf2)"), good.error);
        passverify::Result bad = passverify::luksTest(img, QByteArray("definitely-wrong"));
        report(!bad.matched && bad.usable,
               QStringLiteral("recover-live: built-in engine rejects a wrong passphrase (no false positive)"), bad.error);

        const QString argon = dir.filePath(QStringLiteral("luks2-argon.img"));
        if (makeLuksRaw(argon, QStringLiteral("banana"),
                        {QStringLiteral("luksFormat"), QStringLiteral("--type"), QStringLiteral("luks2"),
                         QStringLiteral("--pbkdf"), QStringLiteral("argon2id"), QStringLiteral("--pbkdf-memory"),
                         QStringLiteral("65536"), QStringLiteral("--pbkdf-force-iterations"), QStringLiteral("4"),
                         QStringLiteral("--pbkdf-parallel"), QStringLiteral("4"), QStringLiteral("--batch-mode")})) {
            report(passverify::luksTest(argon, QByteArray("banana")).matched,
                   QStringLiteral("recover-live: built-in engine cracks LUKS2 Argon2id, multi-lane (hashcat can't)"));
        }

        const QString l1 = dir.filePath(QStringLiteral("luks1-xts.img"));
        if (makeLuksRaw(l1, QStringLiteral("banana"),
                        {QStringLiteral("luksFormat"), QStringLiteral("--type"), QStringLiteral("luks1"),
                         QStringLiteral("--cipher"), QStringLiteral("aes-xts-plain64"), QStringLiteral("--hash"),
                         QStringLiteral("sha256"), QStringLiteral("--pbkdf-force-iterations"), QStringLiteral("1000"),
                         QStringLiteral("--batch-mode")})) {
            report(passverify::luksTest(l1, QByteArray("banana")).matched,
                   QStringLiteral("recover-live: built-in engine cracks LUKS1 (aes-xts)"));
        }

        // The brute driver the app calls: find the passphrase among a list of guesses.
        const QString wlpath = dir.filePath(QStringLiteral("pv-words.txt"));
        QFile w(wlpath);
        if (w.open(QIODevice::WriteOnly)) {
            w.write("apple\ncherry\nbanana\ndurian\n");
            w.close();
        }
        std::atomic<bool> cancel{false};
        bool usable = false;
        QString err;
        const QString hit = passverify::brute(img, wlpath, cancel, nullptr, &usable, &err);
        report(hit == QStringLiteral("banana"),
               QStringLiteral("recover-live: built-in engine brute-forces a LUKS2 word list"), err);

        // The base-offset read path, which is how the engine reads a partition inside a whole
        // physical drive on Windows: put the LUKS2 container 1 MiB in and crack it via "<path>|<off>".
        const QString padded = dir.filePath(QStringLiteral("luks-at-offset.img"));
        QFile src(img);
        QFile dst(padded);
        if (src.open(QIODevice::ReadOnly) && dst.open(QIODevice::WriteOnly)) {
            dst.write(QByteArray(1024 * 1024, '\0'));
            dst.write(src.readAll());
            dst.close();
            src.close();
            const QString withBase = padded + QStringLiteral("|1048576");
            report(passverify::luksTest(withBase, QByteArray("banana")).matched,
                   QStringLiteral("recover-live: built-in engine reads a container at a byte offset (Windows whole-disk path)"));
        }
    }

    // 1. cryptsetup engine finds the passphrase from a word list that contains it.
    writeWords({QStringLiteral("apple"), QStringLiteral("cherry"), QStringLiteral("banana"), QStringLiteral("durian")});
    QString outp = runScript(script(luksJob(img, Engine::Cryptsetup, Attack::Wordlist)));
    report(foundPassphrase(outp) == QStringLiteral("banana"),
           QStringLiteral("recover-live: cryptsetup finds the passphrase in a word list"), outp.right(120));

    // 1b. a word list at the person's own path (not the scratch file) is used, not ignored.
    {
        const QString custom = dir.filePath(QStringLiteral("my-words.txt"));
        QFile f{custom};
        if (f.open(QIODevice::WriteOnly)) {
            f.write("one\ntwo\nbanana\nthree\n");
            f.close();
        }
        Job j = luksJob(img, Engine::Cryptsetup, Attack::Wordlist);
        j.wordlistPath = custom; // a path other than kWords
        QFile::remove(QLatin1String(kWords)); // prove it isn't secretly reading the scratch file
        outp = runScript(script(j));
        report(foundPassphrase(outp) == QStringLiteral("banana"),
               QStringLiteral("recover-live: a custom word-list path is read (not just the built-in file)"), outp.right(120));
    }

    // 2. and reports none when it isn't there.
    writeWords({QStringLiteral("apple"), QStringLiteral("cherry"), QStringLiteral("durian")});
    outp = runScript(script(luksJob(img, Engine::Cryptsetup, Attack::Wordlist)));
    report(foundPassphrase(outp).isEmpty() && outp.contains(QLatin1String(kNone)),
           QStringLiteral("recover-live: cryptsetup reports no match cleanly"), outp.right(120));

    // 3. the variant generator reaches a near-miss of what the person half-remembers.
    {
        const QString img2 = dir.filePath(QStringLiteral("luks2b.img"));
        report(makeLuks(img2, QStringLiteral("Secret1"), QStringLiteral("luks2")),
               QStringLiteral("recover-live: made a second container (passphrase Secret1)"));
        writeWords(variants({QStringLiteral("secret")})); // should generate Secret1
        outp = runScript(script(luksJob(img2, Engine::Cryptsetup, Attack::Variants)));
        report(foundPassphrase(outp) == QStringLiteral("Secret1"),
               QStringLiteral("recover-live: variants of a remembered word crack a near-miss"), outp.right(120));
    }

    // 4. the hash-engine scripts are well-formed: find_tool is defined, so they never die with
    //    'command not found'. They may legitimately say a tool isn't installed or can't read the
    //    cipher, but the shell itself must run cleanly.
    writeWords({QStringLiteral("banana")});
    for (Engine e : {Engine::John, Engine::Hashcat}) {
        const QString name = e == Engine::John ? QStringLiteral("John") : QStringLiteral("hashcat");
        outp = runScript(script(luksJob(img, e, Attack::Wordlist)));
        report(!outp.contains(QLatin1String("command not found")) && !outp.contains(QLatin1String("syntax error")),
               QStringLiteral("recover-live: the %1 LUKS script has no shell errors").arg(name), outp.right(120));
        // The crux: neither tool can crack this LUKS2 container, so neither may EVER claim it found
        // a passphrase. A tool error must surface as an error, never as a bogus "found" result.
        const QString claimed = foundPassphrase(outp);
        report(claimed.isEmpty(),
               QStringLiteral("recover-live: %1 doesn't invent a passphrase when it can't crack LUKS2").arg(name),
               claimed.isEmpty() ? QString() : QStringLiteral("falsely reported: '%1'").arg(claimed));
    }

    // 5. the extract (Show Hash) script runs cleanly too.
    outp = runScript(extractScript(Format::Luks, img));
    report(!outp.contains(QLatin1String("command not found")) && !outp.contains(QLatin1String("syntax error"))
               && outp.contains(QLatin1String(kDone)),
           QStringLiteral("recover-live: the Show-Hash extract script has no shell errors"), outp.right(120));

    // 6. VeraCrypt, through the same cryptsetup engine. Needs the veracrypt tool to make a test
    //    container (cryptsetup can open one but not create one), so skip cleanly when it's absent.
    if (QStandardPaths::findExecutable(QStringLiteral("veracrypt")).isEmpty()) {
        out << "SKIP  recover-live: veracrypt isn't installed (VeraCrypt brute test)" << Qt::endl;
    } else {
        const QString vc = dir.filePath(QStringLiteral("vc.hc"));
        if (!makeVeraCrypt(vc, QStringLiteral("banana"))) {
            report(false, QStringLiteral("recover-live: couldn't make a test VeraCrypt container"));
        } else {
            report(true, QStringLiteral("recover-live: made a VeraCrypt test container"));
            writeWords({QStringLiteral("apple"), QStringLiteral("banana"), QStringLiteral("cherry")});
            Job j;
            j.format = Format::VeraCrypt;
            j.device = vc;
            j.engine = Engine::Cryptsetup;
            j.attack = Attack::Wordlist;
            j.wordlistPath = QLatin1String(kWords);
            outp = runScript(script(j));
            report(foundPassphrase(outp) == QStringLiteral("banana"),
                   QStringLiteral("recover-live: cryptsetup brute-forces a VeraCrypt container"), outp.right(120));
        }
    }

    QFile::remove(QLatin1String(kWords));
    QFile::remove(QLatin1String(kHash));
    QFile::remove(QLatin1String(kPot));
}
