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

    // 1. cryptsetup engine finds the passphrase from a word list that contains it.
    writeWords({QStringLiteral("apple"), QStringLiteral("cherry"), QStringLiteral("banana"), QStringLiteral("durian")});
    QString outp = runScript(script(luksJob(img, Engine::Cryptsetup, Attack::Wordlist)));
    report(foundPassphrase(outp) == QStringLiteral("banana"),
           QStringLiteral("recover-live: cryptsetup finds the passphrase in a word list"), outp.right(120));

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
