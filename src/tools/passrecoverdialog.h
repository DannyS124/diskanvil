// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Recover a Forgotten Passphrase (passrecover.h): for someone locked out of their own
// encrypted drive. The person must first tick that the drive is theirs; then they pick an
// engine and an attack, and DiskAnvil tries candidate passphrases against the drive. If one
// works it is shown, and the drive can be unlocked straight away.

#include <QDialog>

#include "passrecover.h"

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QStackedWidget;

class PassRecoverDialog : public QDialog
{
    Q_OBJECT
public:
    // `device`: the locked block device; `fsType` its encrypted-format name.
    PassRecoverDialog(const QString &device, const QString &fsType, const QString &title, QWidget *parent = nullptr);
    ~PassRecoverDialog() override;

    // Whether DiskAnvil can do this here: an encrypted format it knows, and the rights to read
    // the drive (DiskAnvil Live, or run as root).
    static bool possible(const QString &fsType);

    // The passphrase that worked, once the dialog has been accepted via "Unlock Now".
    QString passphrase() const { return m_passphrase; }

protected:
    void reject() override;

private:
    void rebuildEngines();
    void rebuildAttacks();
    void updateInputs();
    void start();
    void stop();
    void showHash();
    void presentHash(const QString &hash);
    void onFound(const QString &pass);
    passrecover::Engine currentEngine() const;
    passrecover::Attack currentAttack() const;
    // Writes the candidate list the chosen attack needs to disk; false (with a message shown)
    // when there is nothing to try.
    bool prepareCandidates(passrecover::Job &job);

    QString m_device;
    passrecover::Format m_format;
    QString m_passphrase;

    QCheckBox *m_own;
    QComboBox *m_engine;
    QComboBox *m_attack;
    QLabel *m_note;
    QStackedWidget *m_inputs;
    QPlainTextEdit *m_seeds;   // Variants
    QLineEdit *m_wordlist;     // Wordlist
    QCheckBox *m_useCommon;    // Wordlist
    QPushButton *m_browse;     // Wordlist
    QLineEdit *m_mask;         // Mask
    QPlainTextEdit *m_output;
    QLabel *m_status;
    QFrame *m_resultBox;       // the found-passphrase row, hidden until there's one
    QLineEdit *m_result;       // the found passphrase
    QPushButton *m_copy;
    QPushButton *m_start;
    QPushButton *m_stop;
    QPushButton *m_showHash;
    QPushButton *m_unlock;
    QPushButton *m_close;
    QProcess *m_process = nullptr;
};
