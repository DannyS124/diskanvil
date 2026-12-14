// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#include "componentsdialog.h"

#include "applog.h"
#include "dialogs.h"
#include "hostprocess.h"
#include "rescuestick.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProcess>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

using namespace components;

namespace {

constexpr int kFeatureRole = Qt::UserRole + 1;
constexpr int kWasInstalledRole = Qt::UserRole + 2;

QStringList asRoot(const QStringList &command)
{
#ifdef Q_OS_WIN
    return command;
#else
    if (rescue::runningInRescue())
        return QStringList{QStringLiteral("sudo"), QStringLiteral("-n")} + command;
    if (::geteuid() != 0)
        return host::command(QStringList{QStringLiteral("pkexec")} + command);
    return host::command(command);
#endif
}

} // namespace

bool ComponentsDialog::possible()
{
#ifdef Q_OS_WIN
    return false;
#else
    return true;
#endif
}

ComponentsDialog::ComponentsDialog(QWidget *parent)
    : QDialog(parent)
    , m_features(all())
    , m_manager(detectManager())
    , m_header(new QLabel)
    , m_list(new QTreeWidget)
    , m_output(new QPlainTextEdit)
    , m_status(new QLabel)
    , m_apply(new QPushButton(tr("Apply Changes")))
    , m_close(new QPushButton(tr("Close")))
{
    setWindowTitle(tr("Optional Components"));

    m_header->setWordWrap(true);
    m_header->setObjectName(QStringLiteral("header"));
    m_status->setWordWrap(true);
    m_status->setObjectName(QStringLiteral("status"));
    m_output->setReadOnly(true);
    m_output->setObjectName(QStringLiteral("output"));
    m_output->setVisible(false);

    m_list->setColumnCount(3);
    m_list->setHeaderLabels({tr("Feature"), tr("Status"), tr("Package")});
    m_list->setRootIsDecorated(false);
    m_list->setAlternatingRowColors(true);
    m_list->header()->setStretchLastSection(false);
    m_list->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_list->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);

    if (m_manager == Manager::None)
        m_header->setText(tr("These features each need another program. DiskAnvil couldn't find a package manager it knows "
                             "(pacman, apt, dnf or zypper), so install the ones you want yourself — the program names are listed."));
    else
        m_header->setText(tr("These features each need another program. Tick what you want and untick what you don't, then "
                             "Apply Changes — DiskAnvil installs or removes them with %1. A tick means installed.")
                              .arg(managerName(m_manager)));

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_apply);
    buttons->addStretch();
    buttons->addWidget(m_close);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(m_header);
    layout->addWidget(m_list, 1);
    layout->addWidget(m_output, 1);
    layout->addWidget(m_status);
    layout->addLayout(buttons);
    resize(760, 520);

    connect(m_list, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *, int column) {
        if (column == 0)
            updateApplyButton();
    });
    connect(m_apply, &QPushButton::clicked, this, &ComponentsDialog::apply);
    connect(m_close, &QPushButton::clicked, this, &ComponentsDialog::reject);

    fill();
}

ComponentsDialog::~ComponentsDialog()
{
    if (m_process) {
        m_process->kill();
        m_process->waitForFinished(2000);
    }
}

void ComponentsDialog::reject()
{
    if (m_process)
        return; // don't close mid-install
    QDialog::reject();
}

void ComponentsDialog::fill()
{
    const QSignalBlocker block(m_list); // setCheckState would fire itemChanged
    m_list->clear();
    for (int i = 0; i < m_features.size(); ++i) {
        const Feature &f = m_features.at(i);
        auto *item = new QTreeWidgetItem(m_list);
        item->setData(0, kFeatureRole, i);
        item->setText(0, f.name);
        item->setToolTip(0, f.needs);
        item->setToolTip(1, f.needs);

        const bool have = installed(f);
        const QStringList packages = packagesFor(f, m_manager);
        item->setData(0, kWasInstalledRole, have);

        if (!packages.isEmpty()) {
            // Checkable both ways: a tick means "installed". Untick an installed one to remove it.
            item->setText(1, have ? tr("Installed") : tr("Not installed"));
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            item->setCheckState(0, have ? Qt::Checked : Qt::Unchecked);
        } else {
            // No package name for this manager (or no manager): it can't be changed from here.
            item->setText(1, have ? tr("Installed") : tr("Install by hand"));
            item->setFlags(Qt::ItemIsEnabled);
        }
        item->setText(2, (packages.isEmpty() ? f.tools : packages).join(QStringLiteral(", ")));
    }
    updateApplyButton();
}

void ComponentsDialog::refreshStatuses()
{
    const QSignalBlocker block(m_list);
    for (int row = 0; row < m_list->topLevelItemCount(); ++row) {
        QTreeWidgetItem *item = m_list->topLevelItem(row);
        const Feature &f = m_features.at(item->data(0, kFeatureRole).toInt());
        const bool have = installed(f);
        item->setData(0, kWasInstalledRole, have);
        if (item->flags() & Qt::ItemIsUserCheckable) {
            item->setText(1, have ? tr("Installed") : tr("Not installed"));
            item->setCheckState(0, have ? Qt::Checked : Qt::Unchecked);
        } else {
            item->setText(1, have ? tr("Installed") : tr("Install by hand"));
        }
    }
    updateApplyButton();
}

void ComponentsDialog::updateApplyButton()
{
    int changes = 0;
    for (int row = 0; row < m_list->topLevelItemCount(); ++row) {
        QTreeWidgetItem *item = m_list->topLevelItem(row);
        if (!(item->flags() & Qt::ItemIsUserCheckable))
            continue;
        const bool want = item->checkState(0) == Qt::Checked;
        const bool have = item->data(0, kWasInstalledRole).toBool();
        if (want != have)
            ++changes;
    }
    m_apply->setVisible(m_manager != Manager::None);
    m_apply->setEnabled(changes > 0 && !m_process);
}

void ComponentsDialog::apply()
{
    // Work out what the ticks ask for against what's there now.
    QStringList toInstall, toRemove;
    for (int row = 0; row < m_list->topLevelItemCount(); ++row) {
        QTreeWidgetItem *item = m_list->topLevelItem(row);
        if (!(item->flags() & Qt::ItemIsUserCheckable))
            continue;
        const bool want = item->checkState(0) == Qt::Checked;
        const bool have = item->data(0, kWasInstalledRole).toBool();
        if (want == have)
            continue;
        const Feature &f = m_features.at(item->data(0, kFeatureRole).toInt());
        QStringList &bucket = want ? toInstall : toRemove;
        for (const QString &p : packagesFor(f, m_manager))
            if (!bucket.contains(p))
                bucket << p;
    }
    const QStringList installCmd = installCommand(toInstall, m_manager);
    const QStringList removeCmd = removeCommand(toRemove, m_manager);
    if (installCmd.isEmpty() && removeCmd.isEmpty())
        return;

    if (!toRemove.isEmpty()) {
        const auto answer = QMessageBox::question(
            this, windowTitle(),
            tr("Remove these packages? Other programs might use them too; if so, %1 will refuse rather than break anything.\n\n%2")
                .arg(managerName(m_manager), toRemove.join(QStringLiteral(", "))));
        if (answer != QMessageBox::Yes)
            return;
    }

    // Both steps in one root run, so there's at most one password prompt. ';' not '&&' so a
    // refused removal doesn't cancel a wanted install (and the other way round).
    QStringList steps;
    auto quoteJoin = [](const QStringList &argv) {
        QStringList out;
        for (const QString &a : argv) {
            QString q = a;
            q.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
            out << QLatin1Char('\'') + q + QLatin1Char('\'');
        }
        return out.join(QLatin1Char(' '));
    };
    if (!installCmd.isEmpty())
        steps << quoteJoin(installCmd);
    if (!removeCmd.isEmpty())
        steps << quoteJoin(removeCmd);
    const QString script = steps.join(QStringLiteral("\n"));

    m_output->setVisible(true);
    m_output->clear();
    QStringList summary;
    if (!toInstall.isEmpty())
        summary << tr("installing %1").arg(toInstall.join(QStringLiteral(", ")));
    if (!toRemove.isEmpty())
        summary << tr("removing %1").arg(toRemove.join(QStringLiteral(", ")));
    m_status->setText(summary.join(QStringLiteral("; ")));
    m_apply->setEnabled(false);
    m_list->setEnabled(false);

    const QStringList full = asRoot({QStringLiteral("sh"), QStringLiteral("-c"), script});
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyRead, this, [this] {
        m_output->appendPlainText(QString::fromLocal8Bit(m_process->readAll()).trimmed());
    });
    connect(m_process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        m_output->appendPlainText(QString::fromLocal8Bit(m_process->readAll()).trimmed());
        const bool ok = status == QProcess::NormalExit && code == 0;
        m_process->deleteLater();
        m_process = nullptr;
        m_list->setEnabled(true);
        qCInfo(lcOps) << "Optional Components: apply finished, ok =" << ok;
        // What's really there now is the truth, whatever the package manager's exit code was.
        refreshStatuses();
        m_status->setText(ok ? tr("Done.")
                             : redText(tr("Not everything went through — what the package manager said is above.")));
    });
    m_process->start(full.first(), full.mid(1));
    if (!m_process->waitForStarted(5000)) {
        m_status->setText(redText(tr("Couldn't start the package manager.")));
        m_process->deleteLater();
        m_process = nullptr;
        m_list->setEnabled(true);
        updateApplyButton();
    }
}
