// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

// Optional Components: the pure logic — the catalogue, package-name lookups per manager, the
// install command each manager builds, and the installed-or-not check.

#include "testkit.h"

#include "../src/tools/components.h"

using namespace components;

namespace {

Feature make(const QStringList &tools)
{
    Feature f;
    f.id = QStringLiteral("x");
    f.name = QStringLiteral("X");
    f.tools = tools;
    return f;
}

void catalogueTests()
{
    const QVector<Feature> features = all();
    report(!features.isEmpty(), QStringLiteral("components: the catalogue isn't empty"));

    bool everyoneComplete = true;
    bool recoveryPresent = false;
    for (const Feature &f : features) {
        if (f.id.isEmpty() || f.name.isEmpty() || f.needs.isEmpty() || f.tools.isEmpty() || f.pacman.isEmpty())
            everyoneComplete = false;
        if (f.id == QLatin1String("recovery"))
            recoveryPresent = f.tools.contains(QStringLiteral("hashcat")) && f.tools.contains(QStringLiteral("john"));
    }
    report(everyoneComplete, QStringLiteral("components: every feature has an id, name, need, tool and pacman package"));
    report(recoveryPresent, QStringLiteral("components: passphrase recovery lists hashcat and john"));
}

void packageTests()
{
    Feature f;
    f.pacman = {QStringLiteral("wimlib")};
    f.apt = {QStringLiteral("wimtools")};
    f.dnf = {QStringLiteral("wimlib-utils")};
    f.zypper = {QStringLiteral("wimlib")};
    report(packagesFor(f, Manager::Pacman) == QStringList{QStringLiteral("wimlib")}
               && packagesFor(f, Manager::Apt) == QStringList{QStringLiteral("wimtools")}
               && packagesFor(f, Manager::Dnf) == QStringList{QStringLiteral("wimlib-utils")},
           QStringLiteral("components: package names differ by manager"));
    report(packagesFor(f, Manager::None).isEmpty(), QStringLiteral("components: no packages without a manager"));

    Feature archOnly;
    archOnly.pacman = {QStringLiteral("pacman-contrib")};
    report(packagesFor(archOnly, Manager::Apt).isEmpty(),
           QStringLiteral("components: an Arch-only feature offers nothing on apt"));
}

void commandTests()
{
    const QStringList pkgs = {QStringLiteral("hashcat"), QStringLiteral("john")};
    report(installCommand(pkgs, Manager::Pacman)
               == (QStringList{QStringLiteral("pacman"), QStringLiteral("-S"), QStringLiteral("--needed"), QStringLiteral("--noconfirm")} + pkgs),
           QStringLiteral("components: pacman install is -S --needed --noconfirm"));
    report(installCommand(pkgs, Manager::Apt)
               == (QStringList{QStringLiteral("apt-get"), QStringLiteral("install"), QStringLiteral("-y")} + pkgs),
           QStringLiteral("components: apt install is apt-get install -y"));
    report(installCommand(pkgs, Manager::Dnf)
               == (QStringList{QStringLiteral("dnf"), QStringLiteral("install"), QStringLiteral("-y")} + pkgs),
           QStringLiteral("components: dnf install is dnf install -y"));
    report(installCommand(pkgs, Manager::Zypper)
               == (QStringList{QStringLiteral("zypper"), QStringLiteral("--non-interactive"), QStringLiteral("install")} + pkgs),
           QStringLiteral("components: zypper install is non-interactive"));
    report(installCommand({}, Manager::Pacman).isEmpty(), QStringLiteral("components: no packages means no command"));
    report(installCommand(pkgs, Manager::None).isEmpty(), QStringLiteral("components: no manager means no command"));

    // Remove never cascades, so the system can't be broken by removing a shared package.
    report(removeCommand(pkgs, Manager::Pacman)
               == (QStringList{QStringLiteral("pacman"), QStringLiteral("-R"), QStringLiteral("--noconfirm")} + pkgs),
           QStringLiteral("components: pacman remove is a plain -R (no cascade)"));
    report(!removeCommand(pkgs, Manager::Pacman).contains(QStringLiteral("-Rs"))
               && !removeCommand(pkgs, Manager::Pacman).contains(QStringLiteral("-Rsc")),
           QStringLiteral("components: pacman remove doesn't cascade dependencies"));
    report(removeCommand(pkgs, Manager::Apt) == (QStringList{QStringLiteral("apt-get"), QStringLiteral("remove"), QStringLiteral("-y")} + pkgs),
           QStringLiteral("components: apt remove is apt-get remove -y"));
    report(removeCommand({}, Manager::Pacman).isEmpty() && removeCommand(pkgs, Manager::None).isEmpty(),
           QStringLiteral("components: no packages or no manager means no remove command"));
}

void statusTests()
{
    // A tool that's always there on a Unix, and one that never is.
    report(installed(make({QStringLiteral("sh")})), QStringLiteral("components: a present tool reads as installed"));
    report(!installed(make({QStringLiteral("diskanvil-no-such-tool-xyz")})),
           QStringLiteral("components: a missing tool reads as not installed"));
    report(!installed(make({})), QStringLiteral("components: a feature with no tools isn't 'installed'"));

    // detectManager and managerName agree: None has no name, anything else does.
    const Manager m = detectManager();
    report((m == Manager::None) == managerName(m).isEmpty(),
           QStringLiteral("components: the detected manager's name matches whether one was found"));
}

} // namespace

void componentsTests()
{
    catalogueTests();
    packageTests();
    commandTests();
    statusTests();
}
