// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#include "passrecoverdialog.h"

#include "applog.h"
#include "dialogs.h"
#include "hostprocess.h"
#include "rescuestick.h"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QStackedWidget>
#include <QVBoxLayout>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

using namespace passrecover;

namespace {

QStringList asRoot(const QString &script)
{
#ifdef Q_OS_WIN
    Q_UNUSED(script)
    return {};
#else
    // Reading the drive needs root. DiskAnvil Live has passwordless sudo; on a PC the admin
    // password goes through pkexec. Already root (or Live's root): run it straight.
    const QStringList inner{QStringLiteral("bash"), QStringLiteral("-c"), script};
    if (rescue::runningInRescue())
        return QStringList{QStringLiteral("sudo"), QStringLiteral("-n")} + inner;
    if (::geteuid() != 0)
        return host::command(QStringList{QStringLiteral("pkexec")} + inner);
    return host::command(inner);
#endif
}

QString engineName(Engine engine)
{
    switch (engine) {
    case Engine::Hashcat:
        return PassRecoverDialog::tr("Crack the header hash on the GPU — hashcat");
    case Engine::John:
        return PassRecoverDialog::tr("Crack the header hash — John the Ripper (CPU)");
    case Engine::Cryptsetup:
        return PassRecoverDialog::tr("Try each guess against the drive (any encryption)");
    }
    return QString();
}

QString attackName(Attack attack)
{
    switch (attack) {
    case Attack::Variants:
        return PassRecoverDialog::tr("Passphrases I half-remember");
    case Attack::Wordlist:
        return PassRecoverDialog::tr("A word list");
    case Attack::Mask:
        return PassRecoverDialog::tr("A pattern (mask / brute force)");
    }
    return QString();
}

} // namespace

bool PassRecoverDialog::possible(const QString &fsType)
{
#ifdef Q_OS_WIN
    Q_UNUSED(fsType)
    return false;
#else
    // Any encrypted format DiskAnvil knows. Reading the drive needs root, but the run escalates
    // itself (DiskAnvil Live's sudo, or pkexec on a PC), so a normal user can use it too.
    return detect(fsType) != Format::None;
#endif
}

PassRecoverDialog::PassRecoverDialog(const QString &device, const QString &fsType, const QString &title, QWidget *parent)
    : QDialog(parent)
    , m_device(device)
    , m_format(detect(fsType))
    , m_own(new QCheckBox(tr("This drive is mine, or I have the owner's permission, and I'm allowed to recover its passphrase.")))
    , m_engine(new QComboBox)
    , m_attack(new QComboBox)
    , m_note(new QLabel)
    , m_inputs(new QStackedWidget)
    , m_seeds(new QPlainTextEdit)
    , m_wordlist(new QLineEdit)
    , m_useCommon(new QCheckBox(tr("Use the built-in list of the most common passphrases")))
    , m_browse(new QPushButton(tr("Choose…")))
    , m_mask(new QLineEdit)
    , m_output(new QPlainTextEdit)
    , m_status(new QLabel)
    , m_result(new QLineEdit)
    , m_copy(new QPushButton(tr("Copy")))
    , m_start(new QPushButton(tr("Try to Recover")))
    , m_stop(new QPushButton(tr("Stop")))
    , m_showHash(new QPushButton(tr("Show Hash…")))
    , m_unlock(new QPushButton(tr("Unlock Now")))
    , m_close(new QPushButton(tr("Close")))
{
    setWindowTitle(tr("Recover a Forgotten Passphrase"));

    m_output->setReadOnly(true);
    m_output->setObjectName(QStringLiteral("output"));
    m_status->setWordWrap(true);
    m_status->setObjectName(QStringLiteral("status"));
    m_note->setWordWrap(true);
    m_note->setObjectName(QStringLiteral("note"));
    m_result->setReadOnly(true);
    m_result->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    m_seeds->setPlaceholderText(tr("One guess per line — old passwords, names, dates. DiskAnvil also tries near-misses of each: "
                                   "capitals, a digit or a symbol on the end, the usual letter-for-symbol swaps."));
    m_wordlist->setPlaceholderText(tr("Path to a word-list file"));
    m_mask->setPlaceholderText(tr("e.g. ?d?d?d?d for a 4-digit PIN, or ?l?l?l?l?l?l for six lowercase letters"));

    // Variants page.
    auto *variantsPage = new QWidget;
    auto *variantsLayout = new QVBoxLayout(variantsPage);
    variantsLayout->setContentsMargins(0, 0, 0, 0);
    variantsLayout->addWidget(m_seeds);

    // Word-list page.
    auto *wordlistPage = new QWidget;
    auto *wordlistLayout = new QVBoxLayout(wordlistPage);
    wordlistLayout->setContentsMargins(0, 0, 0, 0);
    auto *pickRow = new QHBoxLayout;
    pickRow->addWidget(m_wordlist, 1);
    pickRow->addWidget(m_browse);
    wordlistLayout->addLayout(pickRow);
    wordlistLayout->addWidget(m_useCommon);
    wordlistLayout->addStretch();

    // Mask page.
    auto *maskPage = new QWidget;
    auto *maskLayout = new QVBoxLayout(maskPage);
    maskLayout->setContentsMargins(0, 0, 0, 0);
    maskLayout->addWidget(m_mask);
    maskLayout->addStretch();

    m_inputs->addWidget(variantsPage); // index matches Attack order below
    m_inputs->addWidget(wordlistPage);
    m_inputs->addWidget(maskPage);

    auto *form = new QFormLayout;
    form->addRow(tr("Format:"), new QLabel(formatName(m_format)));
    form->addRow(tr("How to try:"), m_engine);
    form->addRow(tr("What to try:"), m_attack);

    m_resultBox = new QFrame;
    m_resultBox->setObjectName(QStringLiteral("resultBox"));
    auto *resultRow = new QHBoxLayout(m_resultBox);
    auto *foundLabel = new QLabel(tr("Found passphrase:"));
    foundLabel->setObjectName(QStringLiteral("foundLabel"));
    resultRow->addWidget(foundLabel);
    resultRow->addWidget(m_result, 1);
    resultRow->addWidget(m_copy);

    m_stop->setEnabled(false);
    m_resultBox->setVisible(false);
    m_unlock->setVisible(false);
    m_start->setObjectName(QStringLiteral("primary"));
    m_unlock->setObjectName(QStringLiteral("primary"));

    m_showHash->setToolTip(tr("Pull the drive's hash out so you can crack it on a faster machine, or with your own tools"));
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_start);
    buttons->addWidget(m_stop);
    buttons->addWidget(m_showHash);
    buttons->addStretch();
    buttons->addWidget(m_unlock);
    buttons->addWidget(m_close);

    // A banner across the top, so the tool reads as its own distinct, careful thing.
    auto *banner = new QFrame;
    banner->setObjectName(QStringLiteral("banner"));
    auto *bannerLayout = new QHBoxLayout(banner);
    auto *glyph = new QLabel(QStringLiteral("🔓"));
    glyph->setObjectName(QStringLiteral("glyph"));
    auto *bannerText = new QLabel(tr("<b>Recover a Forgotten Passphrase</b><br>"
                                     "<span style='opacity:0.85'>%1 · reads the drive only · stays on this computer</span>")
                                      .arg(formatName(m_format)));
    bannerText->setTextFormat(Qt::RichText);
    bannerLayout->addWidget(glyph);
    bannerLayout->addWidget(bannerText, 1);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(banner);
    layout->addWidget(wrappingLabel(tr("<b>%1</b><br>If you've forgotten the passphrase to your own encrypted drive, DiskAnvil "
                                       "can try to find it. It only reads the drive, never writes to it, and nothing leaves this "
                                       "computer. It can't break a strong passphrase — it only helps when the real one is close to "
                                       "something you still remember, is a common one, or is short.")
                                        .arg(title.toHtmlEscaped())));
    layout->addWidget(m_own);
    layout->addLayout(form);
    layout->addWidget(m_note);
    layout->addWidget(m_inputs);
    layout->addWidget(m_output, 1);
    layout->addWidget(m_resultBox);
    layout->addWidget(m_status);
    layout->addLayout(buttons);
    resize(720, 600);

    // A self-contained "security console" look, scoped to this dialog's own widgets so it sits
    // on top of whatever theme is in use without disturbing the rest of the app.
    setStyleSheet(QStringLiteral(
        "#banner { background:#0d1117; border-radius:8px; }"
        "#banner QLabel { color:#e6edf3; }"
        "#glyph { font-size:26px; padding:2px 10px 2px 4px; }"
        "#output { background:#0d1117; color:#3fb950; border:1px solid #30363d; border-radius:6px;"
        " selection-background-color:#1f6feb; }"
        "#note { color:palette(mid); }"
        "#resultBox { background:rgba(63,185,80,0.12); border:1px solid #3fb950; border-radius:6px; padding:6px; }"
        "#foundLabel { font-weight:bold; }"
        "#primary { font-weight:bold; }"));
    m_output->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));

    // Everything but the gate and Close stays off until the person confirms the drive is theirs.
    auto gate = [this] {
        const bool on = m_own->isChecked();
        m_engine->setEnabled(on);
        m_attack->setEnabled(on);
        m_inputs->setEnabled(on);
        m_start->setEnabled(on && !m_process);
        m_showHash->setEnabled(on && !m_process);
    };
    connect(m_own, &QCheckBox::toggled, this, gate);

    connect(m_engine, &QComboBox::currentIndexChanged, this, [this] {
        rebuildAttacks();
        updateInputs();
    });
    connect(m_attack, &QComboBox::currentIndexChanged, this, &PassRecoverDialog::updateInputs);
    connect(m_useCommon, &QCheckBox::toggled, this, [this](bool on) {
        m_wordlist->setDisabled(on);
        m_browse->setDisabled(on);
    });
    connect(m_browse, &QPushButton::clicked, this, [this] {
        const QString file = QFileDialog::getOpenFileName(this, tr("Choose a Word List"), QDir::homePath());
        if (!file.isEmpty())
            m_wordlist->setText(file);
    });
    connect(m_copy, &QPushButton::clicked, this, [this] { QGuiApplication::clipboard()->setText(m_result->text()); });
    connect(m_start, &QPushButton::clicked, this, &PassRecoverDialog::start);
    connect(m_stop, &QPushButton::clicked, this, &PassRecoverDialog::stop);
    connect(m_showHash, &QPushButton::clicked, this, &PassRecoverDialog::showHash);
    connect(m_unlock, &QPushButton::clicked, this, [this] {
        m_passphrase = m_result->text();
        accept();
    });
    connect(m_close, &QPushButton::clicked, this, &PassRecoverDialog::reject);

    rebuildEngines();
    gate();
}

PassRecoverDialog::~PassRecoverDialog()
{
    if (m_process) {
        m_process->kill();
        m_process->waitForFinished(2000);
    }
    QFile::remove(QLatin1String(kWords));
    QFile::remove(QLatin1String(kHash));
    QFile::remove(QLatin1String(kPot));
}

void PassRecoverDialog::reject()
{
    stop();
    QDialog::reject();
}

Engine PassRecoverDialog::currentEngine() const
{
    return Engine(m_engine->currentData().toInt());
}

Attack PassRecoverDialog::currentAttack() const
{
    return Attack(m_attack->currentData().toInt());
}

void PassRecoverDialog::rebuildEngines()
{
    m_engine->clear();
    // The order sets the default. For BitLocker and VeraCrypt the header hash extracts cleanly,
    // so hash-cracking leads. For LUKS the common extractors can't handle modern ciphers and GPU
    // cracking of Argon2 is hopeless, so trying each guess against the drive leads instead.
    const QVector<Engine> order = m_format == Format::Luks
        ? QVector<Engine>{Engine::Cryptsetup, Engine::Hashcat, Engine::John}
        : QVector<Engine>{Engine::Hashcat, Engine::John, Engine::Cryptsetup};
    for (Engine e : order) {
        if (supported(m_format, e))
            m_engine->addItem(engineName(e), int(e));
    }
    rebuildAttacks();
    updateInputs();
}

void PassRecoverDialog::rebuildAttacks()
{
    const Engine engine = currentEngine();
    const Attack was = m_attack->count() ? currentAttack() : Attack::Variants;
    m_attack->blockSignals(true);
    m_attack->clear();
    for (Attack a : {Attack::Variants, Attack::Wordlist, Attack::Mask}) {
        if (supports(engine, a))
            m_attack->addItem(attackName(a), int(a));
    }
    const int keep = m_attack->findData(int(was));
    m_attack->setCurrentIndex(keep >= 0 ? keep : 0);
    m_attack->blockSignals(false);
}

void PassRecoverDialog::updateInputs()
{
    const Attack attack = currentAttack();
    m_inputs->setCurrentIndex(int(attack));

    QString note;
    switch (currentEngine()) {
    case Engine::Hashcat:
        note = tr("Pulls the drive's key-slot hash out of its header and cracks that on the graphics card — far faster "
                  "than trying the drive itself, and the usual way to do this. Needs a GPU backend; if there's none, "
                  "pick John, or the last option. Modern LUKS2 (Argon2) is built to resist this — use the last option for it.");
        break;
    case Engine::John:
        note = tr("Pulls the drive's key-slot hash out of its header and cracks that on the processor, with word lists "
                  "or patterns. No GPU needed. Modern LUKS2 (Argon2) resists hash cracking — use the last option for it.");
        break;
    case Engine::Cryptsetup:
        note = tr("Tries each guess straight against the drive instead of cracking a hash. Works for every kind of "
                  "encryption, LUKS2's Argon2 included, but only as fast as the drive unlocks — a guess or two a second — "
                  "so keep the list short.");
        break;
    }
    if (attack == Attack::Mask && currentEngine() == Engine::Cryptsetup)
        note += tr(" Here a pattern can only be a numeric PIN, up to 9 digits.");
    m_note->setText(note);
}

bool PassRecoverDialog::prepareCandidates(passrecover::Job &job)
{
    auto writeWords = [](const QStringList &words) {
        QFile file{QLatin1String(kWords)};
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        // These are the person's own guesses — keep them to the owner only.
        file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        for (const QString &w : words) {
            file.write(w.toUtf8());
            file.write("\n");
        }
        return true;
    };
    auto fail = [this](const QString &message) {
        QMessageBox::warning(this, windowTitle(), message);
        return false;
    };

    switch (job.attack) {
    case Attack::Variants: {
        QStringList seeds;
        for (const QString &line : m_seeds->toPlainText().split(QLatin1Char('\n')))
            if (!line.trimmed().isEmpty())
                seeds << line;
        if (seeds.isEmpty())
            return fail(tr("Type at least one passphrase you think it might be."));
        const QStringList candidates = variants(seeds);
        if (candidates.isEmpty() || !writeWords(candidates))
            return fail(tr("Those guesses couldn't be prepared."));
        job.wordlistPath = QLatin1String(kWords);
        return true;
    }
    case Attack::Wordlist: {
        if (m_useCommon->isChecked() || m_wordlist->text().trimmed().isEmpty()) {
            if (!writeWords(commonList()))
                return fail(tr("The built-in list couldn't be prepared."));
            job.wordlistPath = QLatin1String(kWords);
            return true;
        }
        const QString path = m_wordlist->text().trimmed();
        if (!QFileInfo::exists(path))
            return fail(tr("That word-list file doesn't exist."));
        job.wordlistPath = path;
        return true;
    }
    case Attack::Mask: {
        const QString mask = m_mask->text().trimmed();
        if (mask.isEmpty())
            return fail(tr("Type a pattern to try."));
        if (job.engine == Engine::Cryptsetup) {
            const QStringList pins = digitMask(mask);
            if (pins.isEmpty())
                return fail(tr("On the first engine a pattern can only be a numeric PIN of up to 9 digits "
                               "(like ?d?d?d?d). For letters, pick John the Ripper or hashcat."));
            if (!writeWords(pins))
                return fail(tr("That pattern couldn't be prepared."));
            job.wordlistPath = QLatin1String(kWords);
        } else {
            job.mask = mask;
        }
        return true;
    }
    }
    return false;
}

void PassRecoverDialog::start()
{
    if (!m_own->isChecked())
        return;

    passrecover::Job job;
    job.format = m_format;
    job.device = m_device;
    job.engine = currentEngine();
    job.attack = currentAttack();
    if (!prepareCandidates(job))
        return;

    m_resultBox->setVisible(false);
    m_unlock->setVisible(false);
    m_output->clear();
    m_status->setText(tr("Trying…"));
    m_start->setEnabled(false);
    m_stop->setEnabled(true);
    m_showHash->setEnabled(false);
    m_engine->setEnabled(false);
    m_attack->setEnabled(false);
    m_inputs->setEnabled(false);

    const QStringList command = asRoot(script(job));
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    auto all = std::make_shared<QString>();
    connect(m_process, &QProcess::readyRead, this, [this, all] {
        const QString text = QString::fromLocal8Bit(m_process->readAll());
        *all += text;
        if (text.contains(QLatin1String(kTry))) {
            // Show the running count on the status line instead of flooding the log.
            const int skip = int(qstrlen(kTry));
            for (const QString &line : text.split(QLatin1Char('\n')))
                if (line.startsWith(QLatin1String(kTry)))
                    m_status->setText(tr("Trying… (%1 so far)").arg(line.mid(skip).trimmed()));
        }
        QString shown = text;
        // The found line is revealed on its own; don't echo the passphrase into the log.
        shown.remove(QRegularExpression(QStringLiteral("%1[^\n]*").arg(QLatin1String(kFound))));
        if (!shown.trimmed().isEmpty())
            m_output->appendPlainText(shown.trimmed());
    });
    connect(m_process, &QProcess::finished, this, [this, all] {
        *all += QString::fromLocal8Bit(m_process->readAll());
        m_process->deleteLater();
        m_process = nullptr;
        m_start->setEnabled(m_own->isChecked());
        m_stop->setEnabled(false);
        m_showHash->setEnabled(m_own->isChecked());
        m_engine->setEnabled(m_own->isChecked());
        m_attack->setEnabled(m_own->isChecked());
        m_inputs->setEnabled(m_own->isChecked());
        qCInfo(lcOps) << "Recover a passphrase: engine run finished";

        const QString pass = foundPassphrase(*all);
        if (!pass.isEmpty()) {
            onFound(pass);
        } else if (all->contains(QLatin1String(kError))) {
            const int at = all->indexOf(QLatin1String(kError));
            const QString message = all->mid(at + int(qstrlen(kError))).section(QLatin1Char('\n'), 0, 0).trimmed();
            m_status->setText(redText(tr("Couldn't run: %1").arg(message)));
        } else {
            m_status->setText(tr("No match — none of those worked. Try more guesses, a word list, or a pattern."));
        }
    });
    m_process->start(command.first(), command.mid(1));
}

void PassRecoverDialog::stop()
{
    if (!m_process)
        return;
    QProcess *p = m_process;
    m_process = nullptr;
    p->disconnect(this);
    p->kill();
    p->waitForFinished(2000);
    p->deleteLater();
    m_start->setEnabled(m_own->isChecked());
    m_stop->setEnabled(false);
    m_showHash->setEnabled(m_own->isChecked());
    m_engine->setEnabled(m_own->isChecked());
    m_attack->setEnabled(m_own->isChecked());
    m_inputs->setEnabled(m_own->isChecked());
    m_status->setText(tr("Stopped."));
}

void PassRecoverDialog::showHash()
{
    if (!m_own->isChecked() || m_process)
        return;

    m_resultBox->setVisible(false);
    m_unlock->setVisible(false);
    m_output->clear();
    m_status->setText(tr("Reading the hash from the drive…"));
    m_start->setEnabled(false);
    m_showHash->setEnabled(false);
    m_stop->setEnabled(true);

    const QStringList command = asRoot(passrecover::extractScript(m_format, m_device));
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    auto all = std::make_shared<QString>();
    connect(m_process, &QProcess::readyRead, this, [this, all] {
        // The hash can be very large (LUKS), so collect it rather than stream it to the log.
        *all += QString::fromLocal8Bit(m_process->readAll());
    });
    connect(m_process, &QProcess::finished, this, [this, all] {
        *all += QString::fromLocal8Bit(m_process->readAll());
        m_process->deleteLater();
        m_process = nullptr;
        m_start->setEnabled(m_own->isChecked());
        m_showHash->setEnabled(m_own->isChecked());
        m_stop->setEnabled(false);

        const QString hash = passrecover::extractedHash(*all);
        if (!hash.isEmpty()) {
            m_status->setText(tr("Pulled out the hash. You can copy or save it to crack elsewhere."));
            presentHash(hash);
            return;
        }

        // No hash came out. Explain why in a dialog the person can't miss, not a quiet status line.
        // The usual reason for LUKS is a modern LUKS2 drive, whose Argon2 header has no hash the
        // installed tools can crack — so there's nothing to export, and the drive engine is the way.
        QString why;
        if (all->contains(QLatin1String(kError))) {
            const int at = all->indexOf(QLatin1String(kError));
            why = all->mid(at + int(qstrlen(kError))).section(QLatin1Char('\n'), 0, 0).trimmed();
        }
        m_status->setText(redText(tr("No hash to show for this drive.")));

        QString body = tr("DiskAnvil couldn't pull a crackable hash out of this drive.");
        if (m_format == Format::Luks)
            body += tr("\n\nThat almost always means it's a modern LUKS2 drive. LUKS2 protects the key with "
                       "Argon2, which has no hash that hashcat or John can crack — so there is nothing to export. "
                       "This isn't a failure of DiskAnvil; it's how LUKS2 is built.\n\nUse the "
                       "“Try each guess against the drive” engine instead — it works on LUKS2.");
        else
            body += tr("\n\nThe installed extractor may be too old for this drive's encryption. "
                       "Try the “against the drive” engine instead.");
        if (!why.isEmpty())
            body += tr("\n\nTool said: %1").arg(why);
        QMessageBox::information(this, tr("No Hash to Show"), body);
    });
    m_process->start(command.first(), command.mid(1));
}

void PassRecoverDialog::presentHash(const QString &hash)
{
    QDialog dlg(this);
    dlg.setWindowTitle(tr("Drive Hash"));
    auto *layout = new QVBoxLayout(&dlg);

    auto *info = new QLabel(tr("<b>This is %1's key-slot hash.</b> It's enough to try passphrases offline, so keep it to "
                              "yourself. Crack it on a faster machine or with your own tools: %2")
                               .arg(formatName(m_format), crackingHint(m_format).toHtmlEscaped()));
    info->setWordWrap(true);
    layout->addWidget(info);

    auto *edit = new QPlainTextEdit;
    edit->setReadOnly(true);
    edit->setPlainText(hash);
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    edit->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    layout->addWidget(edit, 1);

    auto *row = new QHBoxLayout;
    auto *copy = new QPushButton(tr("Copy"));
    auto *save = new QPushButton(tr("Save to File…"));
    auto *close = new QPushButton(tr("Close"));
    row->addWidget(copy);
    row->addWidget(save);
    row->addStretch();
    row->addWidget(close);
    layout->addLayout(row);

    connect(copy, &QPushButton::clicked, &dlg, [this, hash] {
        QGuiApplication::clipboard()->setText(hash);
        m_status->setText(tr("Hash copied to the clipboard."));
    });
    connect(save, &QPushButton::clicked, &dlg, [this, hash, &dlg] {
        const QString path = QFileDialog::getSaveFileName(&dlg, tr("Save the Hash"),
                                                          QDir::homePath() + QStringLiteral("/drive.hash"));
        if (path.isEmpty())
            return;
        QFile file(path);
        if (file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            file.write(hash.toUtf8());
            file.write("\n");
            m_status->setText(tr("Hash saved to %1.").arg(path));
        } else {
            m_status->setText(redText(tr("Couldn't save the hash there.")));
        }
    });
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);

    dlg.resize(640, 380);
    dlg.exec();
}

void PassRecoverDialog::onFound(const QString &pass)
{
    m_result->setText(pass);
    m_resultBox->setVisible(true);
    m_unlock->setVisible(true);
    m_status->setText(tr("Found it. Copy it somewhere safe, then unlock the drive."));
}
