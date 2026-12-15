// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#include "decryptdialog.h"

#include "decryptvol.h"
#include "hostprocess.h"
#include "rescuestick.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

namespace {
// Same escalation the recovery feature uses: Live has passwordless sudo; a PC goes through pkexec.
QStringList asRoot(const QString &script)
{
#ifdef Q_OS_WIN
    Q_UNUSED(script)
    return {};
#else
    const QStringList inner{QStringLiteral("bash"), QStringLiteral("-c"), script};
    if (::geteuid() == 0)
        return host::command(inner);
    if (rescue::runningInRescue())
        return QStringList{QStringLiteral("sudo"), QStringLiteral("-n")} + inner;
    return host::command(QStringList{QStringLiteral("pkexec")} + inner);
#endif
}
} // namespace

bool DecryptDialog::possible(const QString &fsType)
{
#ifdef Q_OS_WIN
    return decryptvol::possibleBitLocker(fsType); // BitLocker, via Windows' own manage-bde -off
#else
    return decryptvol::possible(fsType);
#endif
}

DecryptDialog::DecryptDialog(const QString &device, const QString &fsType, const QString &title, QWidget *parent)
    : QDialog(parent), m_device(device)
{
    Q_UNUSED(fsType)
    setWindowTitle(tr("Remove Encryption"));
    auto *layout = new QVBoxLayout(this);

    auto *heading = new QLabel(tr("Remove encryption from %1").arg(title), this);
    QFont f = heading->font();
    f.setBold(true);
    heading->setFont(f);
    layout->addWidget(heading);

#ifdef Q_OS_WIN
    auto *blurb = new QLabel(
        tr("This turns off BitLocker and keeps your files, using Windows' own decryption. It is only "
           "for a drive that is yours and that you no longer want encrypted.\n\n"
           "• The drive must be unlocked (it has a drive letter).\n"
           "• It rewrites the whole drive, so it can take a long time; it runs in the background and "
           "you can keep using the drive.\n"
           "• Do not unplug the drive or power off while it runs."),
        this);
#else
    auto *blurb = new QLabel(
        tr("This turns the drive back into a plain, unencrypted drive and keeps your files. It is "
           "only for a drive that is yours and that you no longer want encrypted.\n\n"
           "• It rewrites the whole drive, so it can take a long time.\n"
           "• Do not unplug the drive or close the lid while it runs.\n"
           "• Back up anything important first — if it is interrupted the drive can be left "
           "half-converted."),
        this);
#endif
    blurb->setWordWrap(true);
    layout->addWidget(blurb);

    m_confirm = new QCheckBox(tr("This drive is mine, I have a backup, and I understand it can't be undone."), this);
    layout->addWidget(m_confirm);

    m_passRow = new QLabel(tr("Current passphrase:"), this);
    layout->addWidget(m_passRow);
    m_pass = new QLineEdit(this);
    m_pass->setEchoMode(QLineEdit::Password);
    layout->addWidget(m_pass);
#ifdef Q_OS_WIN
    // BitLocker's decrypt needs no passphrase - the drive is already unlocked.
    m_passRow->setVisible(false);
    m_pass->setVisible(false);
#endif

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, 100);
    m_progress->setValue(0);
    m_progress->setVisible(false);
    layout->addWidget(m_progress);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    m_log = new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setVisible(false);
    m_log->setMaximumHeight(120);
    layout->addWidget(m_log);

    auto *buttons = new QDialogButtonBox(this);
    m_start = buttons->addButton(tr("Remove Encryption"), QDialogButtonBox::AcceptRole);
    m_close = buttons->addButton(QDialogButtonBox::Close);
    layout->addWidget(buttons);

    m_start->setEnabled(false);
    connect(m_confirm, &QCheckBox::toggled, this, [this](bool on) { m_start->setEnabled(on && !m_process); });
    connect(m_start, &QPushButton::clicked, this, &DecryptDialog::start);
    connect(m_close, &QPushButton::clicked, this, &DecryptDialog::reject);
}

DecryptDialog::~DecryptDialog()
{
    if (m_poll)
        m_poll->stop(); // stop polling; on Windows the decryption keeps running in the background
    if (m_process) {
        // Don't block, and don't kill it: a half-done decrypt is the worst outcome. Detach and let
        // it run to the end; it reports to no one once the dialog is gone, which is fine.
        QProcess *p = m_process;
        m_process = nullptr;
        p->setParent(nullptr);
        p->disconnect();
        QObject::connect(p, &QProcess::finished, p, &QObject::deleteLater);
    }
}

void DecryptDialog::reject()
{
    QDialog::reject();
}

void DecryptDialog::start()
{
    if (!m_confirm->isChecked() || m_process)
        return;
#ifdef Q_OS_WIN
    startWin();
    return;
#else
    if (m_pass->text().isEmpty()) {
        m_status->setText(tr("Enter the drive's current passphrase first."));
        return;
    }

    m_start->setEnabled(false);
    m_confirm->setEnabled(false);
    m_pass->setEnabled(false);
    m_progress->setVisible(true);
    m_progress->setRange(0, 0); // busy until the first percentage arrives
    m_log->setVisible(true);
    m_log->clear();
    m_status->setText(tr("Removing encryption… this can take a long time. Don't interrupt it."));

    const QStringList command = asRoot(decryptvol::script(m_device));
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_process, &QProcess::readyRead, this, [this] {
        const QString text = QString::fromLocal8Bit(m_process->readAll());
        for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const int pct = decryptvol::progressPercent(line);
            if (pct >= 0) {
                if (m_progress->maximum() == 0)
                    m_progress->setRange(0, 100);
                m_progress->setValue(pct);
                m_status->setText(tr("Removing encryption… %1%").arg(pct));
            }
            m_log->appendPlainText(line.trimmed());
        }
    });
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        const QString all = m_log->toPlainText();
        m_process->deleteLater();
        m_process = nullptr;
        m_pass->clear();
        m_progress->setRange(0, 100);
        if (all.contains(QLatin1String(decryptvol::kDone)) && code == 0) {
            m_progress->setValue(100);
            m_status->setText(tr("Done — the drive is no longer encrypted. You can use it normally now."));
            m_start->setVisible(false);
            m_close->setText(tr("Close"));
        } else {
            QString why = tr("the drive was not changed");
            const int at = all.indexOf(QLatin1String(decryptvol::kError));
            if (at >= 0)
                why = all.mid(at + int(qstrlen(decryptvol::kError))).section(QLatin1Char('\n'), 0, 0).trimmed();
            m_progress->setVisible(false);
            m_status->setText(tr("Couldn't remove the encryption: %1").arg(why));
            m_confirm->setEnabled(true);
            m_pass->setEnabled(true);
            m_start->setEnabled(m_confirm->isChecked());
        }
    });

    m_process->start(command.constFirst(), command.mid(1));
    if (m_process->waitForStarted(5000)) {
        // Hand cryptsetup the passphrase the way an interactive prompt would receive it.
        m_process->write(m_pass->text().toUtf8() + '\n');
    }
#endif
}

#ifdef Q_OS_WIN
void DecryptDialog::startWin()
{
    m_start->setEnabled(false);
    m_confirm->setEnabled(false);
    m_progress->setVisible(true);
    m_progress->setRange(0, 0); // busy until the first status comes back
    m_log->setVisible(true);
    m_log->clear();
    m_status->setText(tr("Starting BitLocker decryption…"));

    // manage-bde -off starts the decryption and returns at once; it runs in the background. The app
    // runs with administrator rights (the recovery feature needs them), so no prompt appears here.
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
        const QString out = QString::fromLocal8Bit(m_process->readAll());
        if (!out.trimmed().isEmpty())
            m_log->appendPlainText(out.trimmed());
        m_process->deleteLater();
        m_process = nullptr;
        if (code != 0) {
            // manage-bde prints the reason (not administrator, drive locked, TPM, ...). Show it.
            QString why = out.trimmed();
            if (why.isEmpty())
                why = tr("manage-bde could not start (exit %1)").arg(code);
            m_progress->setVisible(false);
            m_status->setText(tr("Couldn't start decryption: %1").arg(why));
            m_confirm->setEnabled(true);
            m_start->setEnabled(m_confirm->isChecked());
            return;
        }
        m_status->setText(tr("Removing encryption… this runs in the background and can take a long time."));
        // Poll the status so the bar moves and we can tell when it is finished.
        if (!m_poll) {
            m_poll = new QTimer(this);
            m_poll->setInterval(3000);
            connect(m_poll, &QTimer::timeout, this, &DecryptDialog::pollWin);
        }
        m_poll->start();
        pollWin();
    });

    const QStringList off = decryptvol::winOffCommand(m_device);
    m_process->start(off.constFirst(), off.mid(1));
}

void DecryptDialog::pollWin()
{
    // One short-lived `manage-bde -status` read per tick; don't stack them if one is slow.
    if (m_process)
        return;
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::finished, this, [this](int, QProcess::ExitStatus) {
        const QString out = QString::fromLocal8Bit(m_process->readAll());
        m_process->deleteLater();
        m_process = nullptr;
        const int pct = decryptvol::winDecryptProgress(out);
        if (pct >= 0) {
            if (m_progress->maximum() == 0)
                m_progress->setRange(0, 100);
            m_progress->setValue(pct);
            m_status->setText(tr("Removing encryption… %1%").arg(pct));
        }
        if (decryptvol::winFullyDecrypted(out)) {
            if (m_poll)
                m_poll->stop();
            m_progress->setRange(0, 100);
            m_progress->setValue(100);
            m_status->setText(tr("Done — BitLocker is off and the drive is no longer encrypted."));
            m_start->setVisible(false);
            m_close->setText(tr("Close"));
        }
    });
    const QStringList st = decryptvol::winStatusCommand(m_device);
    m_process->start(st.constFirst(), st.mid(1));
}
#endif
