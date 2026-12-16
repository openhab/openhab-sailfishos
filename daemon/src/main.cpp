#include <QCommandLineParser>
#include <QCoreApplication>
#include <QDebug>
#include <QSocketNotifier>
#include <QTimer>

#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

#include "daemonsettings.h"
#include "unifiedpushservice.h"

namespace {

int signalPipe[2] = { -1, -1 };

void onSignal(int)
{
    const char c = 1;
    if (::write(signalPipe[1], &c, 1) < 0) {}
}

// SIGTERM (systemd stop) and SIGINT end the event loop normally, so the
// service can tell the app it stopped.
void quitOnSignals(QCoreApplication *app)
{
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, signalPipe) != 0) return;
    QSocketNotifier *notifier = new QSocketNotifier(signalPipe[0], QSocketNotifier::Read, app);
    QObject::connect(notifier, &QSocketNotifier::activated, app, &QCoreApplication::quit);
    struct sigaction action = {};
    action.sa_handler = onSignal;
    sigemptyset(&action.sa_mask);
    action.sa_flags = SA_RESTART;
    sigaction(SIGTERM, &action, nullptr);
    sigaction(SIGINT, &action, nullptr);
}

} // namespace

/**
 * harbour-openhab-daemon: background service of the openHAB app, outside
 * the app's sandbox. For now the UnifiedPush connector only.
 *
 *   harbour-openhab-daemon               run (systemd user unit; also started
 *                                        by D-Bus activation for a push)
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
    quitOnSignals(&app);
    if (!service.start()) return 1;
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &service, &UnifiedPushService::stop);
    return app.exec();
}
