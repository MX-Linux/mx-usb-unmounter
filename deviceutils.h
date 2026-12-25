#pragma once

// Pure, side-effect-free helpers extracted from MainWindow so they can be unit
// tested without spawning subprocesses or constructing the UI.

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QString>
#include <QStringList>

namespace devutils
{

// Payload stored in each list item's Qt::UserRole, built in listDevices() as
// "type;partitionDevice;mountDevice;model".
struct DeviceData {
    bool valid = false;
    QString type;
    QString partitionDevice;
    QString mountDevice;
    QString model;
};

// Parse the ';'-separated item payload. Returns valid == false for empty input
// or fewer than the four expected fields.
inline DeviceData parseDeviceData(const QString &itemData)
{
    DeviceData data;
    const QStringList parts = itemData.split(';');
    if (parts.size() < 4) {
        return data;
    }
    data.valid = true;
    data.type = parts.at(0);
    data.partitionDevice = parts.at(1);
    data.mountDevice = parts.at(2);
    data.model = parts.at(3);
    return data;
}

inline QJsonObject deviceTree(const QString &disk, const QString &json) {
    const auto roots = QJsonDocument::fromJson(json.toUtf8()).object().value("blockdevices").toArray();
    if (roots.size() != 1 || disk.isEmpty()) {
        return {};
    }
    const auto root = roots.first().toObject();
    const QString type = root.value("type").toString();
    if (root.value("name").toString() != disk || (type != "disk" && type != "rom")) {
        return {};
    }

    return root;
}

enum class MountState { Unknown, Mounted, Unmounted };

// Check every descendant, including mapped volumes whose names need not
// contain the disk name. A missing mount list is not proof of safe removal.
inline MountState mountState(const QJsonObject &node) {
    const auto points = node.value("mountpoints");
    if (!points.isArray() || (node.contains("children") && !node.value("children").isArray())) {
        return MountState::Unknown;
    }
    const auto mounts = points.toArray();
    for (const auto &point : mounts) {
        if (!point.isNull()) {
            return point.toString().isEmpty() ? MountState::Unknown : MountState::Mounted;
        }
    }
    const auto children = node.value("children").toArray();
    for (const auto &child : children) {
        const auto state = mountState(child.toObject());
        if (state != MountState::Unmounted) {
            return state;
        }
    }
    return MountState::Unmounted;
}

// Use the kernel parent reported by lsblk, not a prefix match in /dev.
inline QStringList mountedVolumes(const QString &disk, const QString &json) {
    const auto root = deviceTree(disk, json);
    QStringList volumes;
    const auto addMounted = [&volumes](const QJsonObject &node) {
        const auto points = node.value("mountpoints").toArray();
        for (const auto &point : points) {
            if (point.toString().startsWith('/')) {
                volumes.append("/dev/" + node.value("name").toString());
                break;
            }
        }
    };
    addMounted(root);
    const auto children = root.value("children").toArray();
    for (const auto &child : children) {
        const auto part = child.toObject();
        if (part.value("type").toString() == "part" && part.value("pkname").toString() == disk) {
            addMounted(part);
        }
    }
    return volumes;
}

// Extract the "ID_PATH=..." line from `udevadm info --query=property` output,
// or an empty string if there is none.
inline QString idPathLine(const QString &udevOutput)
{
    return udevOutput.split('\n', Qt::SkipEmptyParts)
        .filter(QRegularExpression(QStringLiteral("^ID_PATH=")))
        .value(0);
}

// A drive is powered off after unmount unless its ID_PATH marks it as a
// card-reader-style device (SD/MMC/CF/MS/xD), which has nothing to spin down.
inline bool shouldPowerOff(const QString &idPath)
{
    static const QRegularExpression cardReader(
        QStringLiteral("compact_flash|CF|(?<!s)sd|sdhc|MMC|ms|sdxc|xD"),
        QRegularExpression::CaseInsensitiveOption);
    return !cardReader.match(idPath).hasMatch();
}

} // namespace devutils
