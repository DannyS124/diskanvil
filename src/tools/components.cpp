// SPDX-FileCopyrightText: 2026 Danny S
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components.h"

#include "hostprocess.h"

namespace components {

QVector<Feature> all()
{
    QVector<Feature> features;

    // id, name, needs, tools, pacman, apt, dnf, zypper
    features.push_back({QStringLiteral("recovery"),
                        QStringLiteral("Recover a Forgotten Passphrase"),
                        QStringLiteral("Cracks an encrypted drive's own key slots to find a passphrase you've forgotten"),
                        {QStringLiteral("hashcat"), QStringLiteral("john")},
                        {QStringLiteral("hashcat"), QStringLiteral("john")},
                        {QStringLiteral("hashcat"), QStringLiteral("john")},
                        {QStringLiteral("hashcat"), QStringLiteral("john")},
                        {QStringLiteral("hashcat"), QStringLiteral("john")}});

    features.push_back({QStringLiteral("tryboot"),
                        QStringLiteral("Try Starting It"),
                        QStringLiteral("Boots a drive in a safe virtual machine to see if it starts, without touching your PC"),
                        {QStringLiteral("qemu-system-x86_64")},
                        {QStringLiteral("qemu-system-x86")},
                        {QStringLiteral("qemu-system-x86")},
                        {QStringLiteral("qemu-system-x86")},
                        {QStringLiteral("qemu-x86")}});

    features.push_back({QStringLiteral("winusb"),
                        QStringLiteral("Make a Windows USB"),
                        QStringLiteral("Splits a large install.wim so Windows installs from a FAT32 stick"),
                        {QStringLiteral("wimlib-imagex")},
                        {QStringLiteral("wimlib")},
                        {QStringLiteral("wimtools")},
                        {QStringLiteral("wimlib-utils")},
                        {QStringLiteral("wimlib")}});

    features.push_back({QStringLiteral("addons"),
                        QStringLiteral("Look-only add-ons"),
                        QStringLiteral("Runs add-ons in a sandbox made with bubblewrap"),
                        {QStringLiteral("bwrap")},
                        {QStringLiteral("bubblewrap")},
                        {QStringLiteral("bubblewrap")},
                        {QStringLiteral("bubblewrap")},
                        {QStringLiteral("bubblewrap")}});

    features.push_back({QStringLiteral("filmpreview"),
                        QStringLiteral("Save recovered films at another speed"),
                        QStringLiteral("Re-encodes a recovered video in Find Lost Files' viewer with ffmpeg"),
                        {QStringLiteral("ffmpeg")},
                        {QStringLiteral("ffmpeg")},
                        {QStringLiteral("ffmpeg")},
                        {QStringLiteral("ffmpeg")},
                        {QStringLiteral("ffmpeg")}});

    features.push_back({QStringLiteral("firmware"),
                        QStringLiteral("Disk Health's firmware check"),
                        QStringLiteral("Looks up firmware updates for your drives with fwupd"),
                        {QStringLiteral("fwupdmgr")},
                        {QStringLiteral("fwupd")},
                        {QStringLiteral("fwupd")},
                        {QStringLiteral("fwupd")},
                        {QStringLiteral("fwupd")}});

    features.push_back({QStringLiteral("remotehelp"),
                        QStringLiteral("Let Someone Help (the screen)"),
                        QStringLiteral("Shares this screen over the network with x11vnc so someone you trust can help"),
                        {QStringLiteral("x11vnc")},
                        {QStringLiteral("x11vnc")},
                        {QStringLiteral("x11vnc")},
                        {QStringLiteral("x11vnc")},
                        {QStringLiteral("x11vnc")}});

    features.push_back({QStringLiteral("netboot"),
                        QStringLiteral("Start Other PCs from This One"),
                        QStringLiteral("Hands out a network boot to other PCs with dnsmasq"),
                        {QStringLiteral("dnsmasq")},
                        {QStringLiteral("dnsmasq")},
                        {QStringLiteral("dnsmasq")},
                        {QStringLiteral("dnsmasq")},
                        {QStringLiteral("dnsmasq")}});

    // Arch's package cache cleaner: only Arch has it, so other managers get no package name.
    features.push_back({QStringLiteral("paccache"),
                        QStringLiteral("Optimize Drives' package-cache cleanup"),
                        QStringLiteral("Trims old downloaded packages with paccache (Arch only)"),
                        {QStringLiteral("paccache")},
                        {QStringLiteral("pacman-contrib")},
                        {},
                        {},
                        {}});

    return features;
}

Manager detectManager()
{
    // The order is only the search order; a system has one of these.
    if (host::programExists(QStringLiteral("pacman")))
        return Manager::Pacman;
    if (host::programExists(QStringLiteral("apt-get")))
        return Manager::Apt;
    if (host::programExists(QStringLiteral("dnf")))
        return Manager::Dnf;
    if (host::programExists(QStringLiteral("zypper")))
        return Manager::Zypper;
    return Manager::None;
}

QString managerName(Manager manager)
{
    switch (manager) {
    case Manager::Pacman:
        return QStringLiteral("pacman");
    case Manager::Apt:
        return QStringLiteral("apt");
    case Manager::Dnf:
        return QStringLiteral("dnf");
    case Manager::Zypper:
        return QStringLiteral("zypper");
    case Manager::None:
        break;
    }
    return QString();
}

bool installed(const Feature &feature)
{
    for (const QString &tool : feature.tools) {
        if (!host::programExists(tool))
            return false;
    }
    return !feature.tools.isEmpty();
}

QStringList packagesFor(const Feature &feature, Manager manager)
{
    switch (manager) {
    case Manager::Pacman:
        return feature.pacman;
    case Manager::Apt:
        return feature.apt;
    case Manager::Dnf:
        return feature.dnf;
    case Manager::Zypper:
        return feature.zypper;
    case Manager::None:
        break;
    }
    return {};
}

QStringList installCommand(const QStringList &packages, Manager manager)
{
    if (packages.isEmpty())
        return {};
    switch (manager) {
    case Manager::Pacman:
        return QStringList{QStringLiteral("pacman"), QStringLiteral("-S"), QStringLiteral("--needed"), QStringLiteral("--noconfirm")} + packages;
    case Manager::Apt:
        return QStringList{QStringLiteral("apt-get"), QStringLiteral("install"), QStringLiteral("-y")} + packages;
    case Manager::Dnf:
        return QStringList{QStringLiteral("dnf"), QStringLiteral("install"), QStringLiteral("-y")} + packages;
    case Manager::Zypper:
        return QStringList{QStringLiteral("zypper"), QStringLiteral("--non-interactive"), QStringLiteral("install")} + packages;
    case Manager::None:
        break;
    }
    return {};
}

QStringList removeCommand(const QStringList &packages, Manager manager)
{
    if (packages.isEmpty())
        return {};
    switch (manager) {
    case Manager::Pacman:
        // Plain -R: pacman refuses if anything still needs the package, rather than cascade.
        return QStringList{QStringLiteral("pacman"), QStringLiteral("-R"), QStringLiteral("--noconfirm")} + packages;
    case Manager::Apt:
        return QStringList{QStringLiteral("apt-get"), QStringLiteral("remove"), QStringLiteral("-y")} + packages;
    case Manager::Dnf:
        return QStringList{QStringLiteral("dnf"), QStringLiteral("remove"), QStringLiteral("-y")} + packages;
    case Manager::Zypper:
        return QStringList{QStringLiteral("zypper"), QStringLiteral("--non-interactive"), QStringLiteral("remove")} + packages;
    case Manager::None:
        break;
    }
    return {};
}

} // namespace components
