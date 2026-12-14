// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Optional Components (components.h): a list of the features that need another program, each
// showing whether its tool is there, with the missing ones installable together through the
// system's package manager.

#include <QDialog>

#include "components.h"

#include <QVector>

class QLabel;
class QPlainTextEdit;
class QProcess;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

class ComponentsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ComponentsDialog(QWidget *parent = nullptr);
    ~ComponentsDialog() override;

    // Whether this makes sense here: Linux, not in a Flatpak that can't reach the host.
    static bool possible();

protected:
    void reject() override;

private:
    void fill();
    void refreshStatuses();
    void updateInstallButton();
    void install();

    QVector<components::Feature> m_features;
    components::Manager m_manager;

    QLabel *m_header;
    QTreeWidget *m_list;
    QPlainTextEdit *m_output;
    QLabel *m_status;
    QPushButton *m_install;
    QPushButton *m_close;
    QProcess *m_process = nullptr;
};
