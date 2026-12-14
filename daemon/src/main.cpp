#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDebug>
#include <QTimer>

#include "daemonsettings.h"
#include "unifiedpushservice.h"

/**
 * harbour-openhab-daemon: background service of the openHAB app, outside
 * the app's sandbox. For now the UnifiedPush connector only.
 *
 *   harbour-openhab-daemon               run (also started by D-Bus activation
 *                                        when the distributor has a push)
 *   harbour-openhab-daemon --unregister  remove the registration at the
 *                                        distributor and the add-on, then exit
 */
int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    app.setOrganizationName(QStringLiteral("org.openhab"));
    app.setApplicationName(QStringLiteral("harbour-openhab-daemon"));
    app.setApplicationVersion(QStringLiteral(APP_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("openHAB background service (UnifiedPush)"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption unregister(QStringLiteral("unregister"),
                                        QStringLiteral("Remove the push registration and exit."));
    parser.addOption(unregister);
    parser.process(app);

    DaemonSettings settings;
    UnifiedPushService service(&settings);

    if (parser.isSet(unregister)) {
        QObject::connect(&service, &UnifiedPushService::finished, &app, &QCoreApplication::quit);
        QTimer::singleShot(0, &service, &UnifiedPushService::unregisterAll);
        return app.exec();
    }

    qDebug() << "[Main] harbour-openhab-daemon" << APP_VERSION;
    if (!service.start()) return 1;
    return app.exec();
}
