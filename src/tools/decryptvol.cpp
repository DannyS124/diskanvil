// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#include "decryptvol.h"

#include <QRegularExpression>

namespace decryptvol {

namespace {
// Single-quote a value for bash: wrap in '...', and write any ' as '\''.
QString shellQuote(const QString &s)
{
    QString out = s;
    out.replace(QLatin1String("'"), QLatin1String("'\\''"));
    return QLatin1Char('\'') + out + QLatin1Char('\'');
}
} // namespace

bool possible(const QString &fsType)
{
    const QString t = fsType.toLower();
    return t == QLatin1String("crypto_luks") || t.contains(QLatin1String("luks"));
}

bool possibleBitLocker(const QString &fsType)
{
    return fsType.compare(QLatin1String("BitLocker"), Qt::CaseInsensitive) == 0
           || fsType.toLower().contains(QLatin1String("bitlocker"));
}

QStringList winOffCommand(const QString &driveLetter)
{
    return {QStringLiteral("manage-bde"), QStringLiteral("-off"), driveLetter};
}

QStringList winStatusCommand(const QString &driveLetter)
{
    return {QStringLiteral("manage-bde"), QStringLiteral("-status"), driveLetter};
}

int winDecryptProgress(const QString &statusText)
{
    // manage-bde -status prints a line like "    Percentage Encrypted: 57.2%". As decryption runs
    // that figure falls from 100 to 0, so how far decrypted = 100 - it.
    static const QRegularExpression re(
        QStringLiteral("Percentage Encrypted:\\s*([0-9]+(?:\\.[0-9]+)?)\\s*%"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = re.match(statusText);
    if (!m.hasMatch())
        return -1;
    int done = 100 - int(m.captured(1).toDouble() + 0.5);
    return done < 0 ? 0 : done > 100 ? 100 : done;
}

bool winFullyDecrypted(const QString &statusText)
{
    // The "Conversion Status" line reads "Fully Decrypted" once it is finished.
    static const QRegularExpression re(
        QStringLiteral("Conversion Status:\\s*Fully Decrypted"), QRegularExpression::CaseInsensitiveOption);
    return re.match(statusText).hasMatch();
}

QString driveLetterOf(const QString &mountPoint)
{
    // A Windows mount point is like "D:\\" or "D:/"; manage-bde wants "D:".
    const QString t = mountPoint.trimmed();
    if (t.size() >= 2 && t.at(0).isLetter() && t.at(1) == QLatin1Char(':'))
        return t.left(2).toUpper();
    return {};
}

QString script(const QString &device)
{
    const QString dev = shellQuote(device);
    QString s;
    s += QLatin1String("set -e\n");
    s += QStringLiteral("DEV=%1\n").arg(dev);
    // Refuse anything that is not LUKS, so a wrong target can't be mangled.
    s += QStringLiteral("if ! cryptsetup isLuks \"$DEV\"; then echo %1 'not a LUKS drive'; exit 1; fi\n")
             .arg(QLatin1String(kError));
    // Refuse if the drive is unlocked/in use: reencrypt must have it to itself.
    s += QStringLiteral("if cryptsetup status \"$DEV\" >/dev/null 2>&1; then echo %1 'the drive is unlocked - lock it first'; exit 1; fi\n")
             .arg(QLatin1String(kError));
    // Remove the encryption in place, keeping the data. The passphrase is read from stdin.
    // --progress-frequency prints a line every second so the dialog can show how far along it is.
    s += QStringLiteral("if cryptsetup reencrypt --decrypt --batch-mode --progress-frequency 1 \"$DEV\"; then\n"
                        "  echo %1\n"
                        "else\n"
                        "  echo %2 'cryptsetup could not remove the encryption'\n"
                        "  exit 1\n"
                        "fi\n")
             .arg(QLatin1String(kDone), QLatin1String(kError));
    return s;
}

int progressPercent(const QString &line)
{
    // cryptsetup prints e.g. "Progress: 45.2%, ETA 00:12, ...".
    static const QRegularExpression re(QStringLiteral("([0-9]+(?:\\.[0-9]+)?)\\s*%"));
    const QRegularExpressionMatch m = re.match(line);
    if (!m.hasMatch())
        return -1;
    const int pct = int(m.captured(1).toDouble());
    return pct < 0 ? 0 : pct > 100 ? 100 : pct;
}

} // namespace decryptvol
