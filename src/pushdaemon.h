#ifndef PUSHDAEMON_H
#define PUSHDAEMON_H

#include <QObject>
#include <QString>

/**
 * The background service (harbour-openhab-daemon) as the settings page sees
 * it: installed or not, its state, and the package bundled inside the app
 * for installing or updating it.
 *
 * The service is a separate package outside the sandbox. It writes its state
 * into the app's data directory (CloudConfig::kDaemonStatusFile); the app
 * only reads files, it never talks to the service.
 */
class PushDaemon : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    Q_PROPERTY(QString version READ version NOTIFY changed)
    /** starting, off, noServer, noAddon, noDistributor, registering, active,
        unauthorized, error, notRunning; "" when not installed. */
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString detail READ detail NOTIFY changed)
    /** A UnifiedPush distributor (Foghorn) is installed. */
    Q_PROPERTY(bool distributorInstalled READ distributorInstalled NOTIFY changed)
    Q_PROPERTY(bool bundled READ bundled NOTIFY changed)
    Q_PROPERTY(QString bundledVersion READ bundledVersion NOTIFY changed)
    /** The bundled package is newer than the installed service. */
    Q_PROPERTY(bool updateAvailable READ updateAvailable NOTIFY changed)

public:
    explicit PushDaemon(const QString &dataDir, QObject *parent = nullptr);

    bool installed() const { return m_installed; }
    QString version() const { return m_version; }
    QString state() const { return m_state; }
    QString detail() const { return m_detail; }
    bool distributorInstalled() const { return m_distributor; }
    bool bundled() const { return !m_bundledPath.isEmpty(); }
    QString bundledVersion() const { return m_bundledVersion; }
    bool updateAvailable() const;

    /** Reads everything again; the settings page calls it while open. */
    Q_INVOKABLE void refresh();

    /**
     * Copies the bundled package to ~/Downloads, where the system installer
     * can read it, and returns its file:// URL for Qt.openUrlExternally.
     * Empty on failure.
     */
    Q_INVOKABLE QString stageInstaller();

    /** < 0, 0, > 0 like strcmp, numeric parts compared as numbers. */
    static int compareVersions(const QString &a, const QString &b);

signals:
    void changed();

private:
    QString m_statusFile;
    bool m_installed = false;
    QString m_version;
    QString m_state;
    QString m_detail;
    bool m_distributor = false;
    QString m_bundledPath;
    QString m_bundledVersion;
};

#endif // PUSHDAEMON_H
