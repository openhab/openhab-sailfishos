#ifdef QT_QML_DEBUG
#include <QtQuick>
#endif

#include <sailfishapp.h>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickView>
#include "ssemanager.h"
#include "nfcmanager.h"
#include "cloud/connectionmanager.h"
#include "cloud/remoteauth.h"
#include "cloud/notificationstore.h"
#include "cloud/notificationpoller.h"
#include "cloud/notificationhistorymodel.h"
#include "notificationhints.h"
#include "pushdaemon.h"
#include <QDebug>
#include <QNetworkAccessManager>
#include <QStandardPaths>

int Q_DECL_EXPORT main(int argc, char *argv[])
{
    qRegisterMetaType<QNetworkAccessManager::NetworkAccessibility>("QNetworkAccessManager::NetworkAccessibility");
    qRegisterMetaType<QNetworkAccessManager::NetworkAccessibility>("NetworkAccessibility");
    QGuiApplication *app = SailfishApp::application(argc, argv);
    app->setApplicationVersion(APP_VERSION "-" APP_RELEASE);
    QQuickView* view = SailfishApp::createView();

    // Adds the remote credentials to QML's own requests (icons, charts,
    // images) -- must be set before the engine creates its first NAM.
    RemoteAuthNamFactory namFactory;
    view->engine()->setNetworkAccessManagerFactory(&namFactory);

    // Local or remote (openHAB Cloud): QML reads the active connection from
    // here. Configured from Settings.qml in harbour-openhab.qml.
    ConnectionManager connectionManagerInstance;
    view->rootContext()->setContextProperty("connection", &connectionManagerInstance);

    // Notifications from the openHAB Cloud, polled while the app runs.
    // The history lives in the app's data directory (the Sailjail one), one
    // file per cloud account. The store starts without an account (empty
    // history); NotificationPoller::configure() from harbour-openhab.qml sets
    // it from cloud address and username and switches it when they change,
    // historyChanged then reloads the model.
    const QString dataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    qDebug() << "[Main] notification history in" << dataDir;
    NotificationStore notificationStore(dataDir);
    NotificationPoller notificationPoller(&notificationStore);
    view->rootContext()->setContextProperty("cloudNotifications", &notificationPoller);
    NotificationHistoryModel notificationHistory(&notificationStore);
    QObject::connect(&notificationPoller, &NotificationPoller::historyChanged,
                     &notificationHistory, &NotificationHistoryModel::reload);
    view->rootContext()->setContextProperty("notificationHistory", &notificationHistory);
    NotificationHints notificationHints;
    view->rootContext()->setContextProperty("notificationHints", &notificationHints);
    // The optional background service for UnifiedPush (separate package).
    PushDaemon pushDaemon(dataDir);
    view->rootContext()->setContextProperty("pushDaemon", &pushDaemon);

    SSEManager sseManagerInstance;
    // Exposes the C++ instance as "sseManager" in QML
    view->rootContext()->setContextProperty("sseManager", &sseManagerInstance);

    // NFC (nfcd via the D-Bus system bus). Constructing it is harmless on
    // devices without NFC -- "available" simply stays false and the UI hides
    // the feature.
    NfcManager nfcManagerInstance;
    view->rootContext()->setContextProperty("nfcManager", &nfcManagerInstance);
    view->setSource(SailfishApp::pathToMainQml());
    view->show();

    return app->exec();
}
