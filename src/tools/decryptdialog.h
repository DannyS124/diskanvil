// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Remove Encryption (decryptvol.h): turn a LUKS drive that is the person's own back into a plain,
// unencrypted drive, keeping the data. The person confirms they have a backup, enters the current
// passphrase, and DiskAnvil runs cryptsetup's in-place decrypt, showing progress. It can take a
// long time and must not be interrupted.

#include <QDialog>

#include <QString>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProcess;
class QProgressBar;
class QPushButton;
class QTimer;

class DecryptDialog : public QDialog
{
    Q_OBJECT
public:
    DecryptDialog(const QString &device, const QString &fsType, const QString &title, QWidget *parent = nullptr);
    ~DecryptDialog() override;

    // Whether DiskAnvil can remove this encryption here: a LUKS drive, and the rights to rewrite it
    // (DiskAnvil Live, or a PC where the run can escalate). Not on Windows (use "Turn off BitLocker").
    static bool possible(const QString &fsType);

protected:
    void reject() override;

private:
    void start();
#ifdef Q_OS_WIN
    void startWin();  // BitLocker via manage-bde -off, then poll -status for progress
    void pollWin();
#endif

    QString m_device;

    QCheckBox *m_confirm;
    QLabel *m_passRow = nullptr;
    QLineEdit *m_pass = nullptr;
    QProgressBar *m_progress;
    QLabel *m_status;
    QPlainTextEdit *m_log;
    QPushButton *m_start;
    QPushButton *m_close;
    QProcess *m_process = nullptr;
    QTimer *m_poll = nullptr;
};
