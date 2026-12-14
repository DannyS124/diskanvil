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
    , m_install(new QPushButton(tr("Install Selected")))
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
        m_header->setText(tr("These features each need another program. Tick the ones you want and DiskAnvil will install them "
                             "with %1. The ones already installed are ticked and greyed out.")
                              .arg(managerName(m_manager)));

    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_install);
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
            updateInstallButton();
    });
    connect(m_install, &QPushButton::clicked, this, &ComponentsDialog::install);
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

        if (have) {
            item->setText(1, tr("Installed"));
            item->setFlags(Qt::ItemIsEnabled);
            item->setCheckState(0, Qt::Checked);
        } else if (!packages.isEmpty()) {
            item->setText(1, tr("Not installed"));
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            item->setCheckState(0, Qt::Unchecked);
        } else {
            // No package name for this manager (or no manager): show what to get by hand.
            item->setText(1, tr("Install by hand"));
            item->setFlags(Qt::ItemIsEnabled);
        }
        item->setText(2, (packages.isEmpty() ? f.tools : packages).join(QStringLiteral(", ")));
    }
    updateInstallButton();
}

void ComponentsDialog::refreshStatuses()
{
    for (int row = 0; row < m_list->topLevelItemCount(); ++row) {
        QTreeWidgetItem *item = m_list->topLevelItem(row);
        const Feature &f = m_features.at(item->data(0, kFeatureRole).toInt());
        if (installed(f)) {
            item->setText(1, tr("Installed"));
            item->setFlags(Qt::ItemIsEnabled);
            item->setCheckState(0, Qt::Checked);
        }
    }
    updateInstallButton();
}

void ComponentsDialog::updateInstallButton()
{
    int toInstall = 0;
    for (int row = 0; row < m_list->topLevelItemCount(); ++row) {
        QTreeWidgetItem *item = m_list->topLevelItem(row);
        if ((item->flags() & Qt::ItemIsUserCheckable) && item->checkState(0) == Qt::Checked)
            ++toInstall;
    }
    m_install->setVisible(m_manager != Manager::None);
    m_install->setEnabled(toInstall > 0 && !m_process);
}

void ComponentsDialog::install()
{
    QStringList packages;
    for (int row = 0; row < m_list->topLevelItemCount(); ++row) {
        QTreeWidgetItem *item = m_list->topLevelItem(row);
        if (!(item->flags() & Qt::ItemIsUserCheckable) || item->checkState(0) != Qt::Checked)
            continue;
        const Feature &f = m_features.at(item->data(0, kFeatureRole).toInt());
        for (const QString &p : packagesFor(f, m_manager))
            if (!packages.contains(p))
                packages << p;
    }
    const QStringList command = installCommand(packages, m_manager);
    if (command.isEmpty())
        return;

    m_output->setVisible(true);
    m_output->clear();
    m_status->setText(tr("Installing: %1").arg(packages.join(QStringLiteral(", "))));
    m_install->setEnabled(false);
    m_list->setEnabled(false);

    const QStringList full = asRoot(command);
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
        qCInfo(lcOps) << "Optional Components: install finished, ok =" << ok;
        if (ok)
            m_status->setText(tr("Done. The features you installed are ready to use."));
        else
            m_status->setText(redText(tr("The install didn't finish. What the package manager said is above.")));
        refreshStatuses();
    });
    m_process->start(full.first(), full.mid(1));
    if (!m_process->waitForStarted(5000)) {
        m_status->setText(redText(tr("Couldn't start the package manager.")));
        m_process->deleteLater();
        m_process = nullptr;
        m_list->setEnabled(true);
        updateInstallButton();
    }
}
