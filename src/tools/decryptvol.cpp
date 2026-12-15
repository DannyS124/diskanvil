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
