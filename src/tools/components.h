// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Optional Components (Linux): some of what DiskAnvil can do leans on another program that
// isn't always there — qemu to try starting a drive, hashcat and john to recover a passphrase,
// wimlib to split a Windows install, and so on. Rather than make people hunt down package names
// from an error message, this gathers those features in one place: each shows whether the tool
// it needs is installed, and the ones that aren't can be installed together through the system's
// own package manager.

#include <QString>
#include <QStringList>
#include <QVector>

namespace components {

// The package managers DiskAnvil knows how to drive. None: no known manager (or inside a
// Flatpak with no host access) — then the package names are shown to install by hand.
enum class Manager { None, Pacman, Apt, Dnf, Zypper };

struct Feature {
    QString id;
    QString name;        // what the feature is called in DiskAnvil
    QString needs;       // one line: what the tool is for
    QStringList tools;   // the programs it needs, by name on PATH
    QStringList pacman;  // the packages that carry those tools, per manager
    QStringList apt;     // empty means DiskAnvil has no package name for this manager
    QStringList dnf;
    QStringList zypper;
};

// The catalogue, in the order it's shown.
QVector<Feature> all();

// The system's package manager, found by which tool is on PATH.
Manager detectManager();
QString managerName(Manager manager);

// Whether every program a feature needs is already there.
bool installed(const Feature &feature);
// The packages a feature needs on a given manager; empty when DiskAnvil has none for it.
QStringList packagesFor(const Feature &feature, Manager manager);

// The package manager's own install command (argv, no privilege wrapper) for a set of packages,
// non-interactive; empty when there's nothing to install or no manager. The caller runs it as
// root (DiskAnvil Live's sudo, or pkexec on a PC).
QStringList installCommand(const QStringList &packages, Manager manager);

// The remove command, likewise. It never cascades: if another package still needs one of these,
// the package manager refuses rather than break the system, and says so.
QStringList removeCommand(const QStringList &packages, Manager manager);

} // namespace components
