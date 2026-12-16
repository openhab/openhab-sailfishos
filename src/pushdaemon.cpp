#include "pushdaemon.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include "cloud/cloudconfig.h"

namespace {

const QString kBinary = QStringLiteral("/usr/bin/harbour-openhab-daemon");
// Filled by the app's spec when the CI built the service package.
const QString kBundleDir = QStringLiteral("/usr/share/harbour-openhab/daemon");
const QString kDBusServices = QStringLiteral("/usr/share/dbus-1/services");

} // namespace

PushDaemon::PushDaemon(const QString &dataDir, QObject *parent)
    : QObject(parent)
    , m_statusFile(dataDir + QLatin1Char('/') + QLatin1String(CloudConfig::kDaemonStatusFile))
{
    // The bundle is part of the installed app and cannot change while it runs.
    const QFileInfoList rpms = QDir(kBundleDir).entryInfoList(
                { QStringLiteral("harbour-openhab-daemon-*.rpm") }, QDir::Files, QDir::Name);
    if (!rpms.isEmpty()) {
        m_bundledPath = rpms.last().absoluteFilePath();
        // harbour-openhab-daemon-0.6-1.aarch64.rpm -> 0.6-1
        const QRegularExpressionMatch match =
                QRegularExpression(QStringLiteral("^harbour-openhab-daemon-(.+)\\.[^.]+\\.rpm$"))
                .match(rpms.last().fileName());
        m_bundledVersion = match.hasMatch() ? match.captured(1) : QString();
    }
    refresh();
}

void PushDaemon::refresh()
{
    // Sailjail hides /usr/bin and /usr/share/dbus-1 from the app: the status
    // file of the service (removed when it is uninstalled) is the main source.
    bool installed = QFile::exists(kBinary);
    bool distributor = !QDir(kDBusServices).entryList(
                { QStringLiteral("org.unifiedpush.Distributor.*.service") }, QDir::Files).isEmpty();

    QString state;
    QString detail;
    QString version;
    QFile file(m_statusFile);
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        installed = true;
        state = obj.value(QStringLiteral("state")).toString();
        detail = obj.value(QStringLiteral("detail")).toString();
        version = obj.value(QStringLiteral("version")).toString();
        distributor = distributor || obj.value(QStringLiteral("distributorInstalled")).toBool(true);
    } else if (!installed) {
        // Unknown without the service; its install hint names Foghorn already.
        distributor = true;
    }
    if (!installed) {
        state.clear();
        detail.clear();
        version.clear();
    } else if (state.isEmpty() || state == QLatin1String("stopped")) {
        state = QStringLiteral("notRunning");
    }

    if (installed != m_installed || distributor != m_distributor || state != m_state
            || detail != m_detail || version != m_version) {
        m_installed = installed;
        m_distributor = distributor;
        m_state = state;
        m_detail = detail;
        m_version = version;
        emit changed();
    }
}

bool PushDaemon::updateAvailable() const
{
    return m_installed && !m_version.isEmpty() && !m_bundledVersion.isEmpty()
            && compareVersions(m_bundledVersion, m_version) > 0;
}

QString PushDaemon::stageInstaller()
{
    if (m_bundledPath.isEmpty()) return QString();
    const QString downloads = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    const QString target = downloads + QLatin1Char('/') + QFileInfo(m_bundledPath).fileName();
    QDir().mkpath(downloads);
    QFile::remove(target);
    if (!QFile::copy(m_bundledPath, target)) {
        qWarning() << "[PushDaemon] cannot copy the service package to" << downloads;
        return QString();
    }
    qDebug() << "[PushDaemon] service package ready for the installer:" << target;
    return QUrl::fromLocalFile(target).toString();
}

int PushDaemon::compareVersions(const QString &a, const QString &b)
{
    const QRegularExpression separators(QStringLiteral("[^0-9A-Za-z]+"));
    const QStringList left = a.split(separators, QString::SkipEmptyParts);
    const QStringList right = b.split(separators, QString::SkipEmptyParts);
    for (int i = 0; i < qMax(left.size(), right.size()); ++i) {
        if (i >= left.size()) return -1;
        if (i >= right.size()) return 1;
        bool leftNumber = false;
        bool rightNumber = false;
        const qlonglong l = left.at(i).toLongLong(&leftNumber);
        const qlonglong r = right.at(i).toLongLong(&rightNumber);
        if (leftNumber && rightNumber) {
            if (l != r) return l < r ? -1 : 1;
        } else {
            const int c = QString::compare(left.at(i), right.at(i));
            if (c != 0) return c;
        }
    }
    return 0;
}
