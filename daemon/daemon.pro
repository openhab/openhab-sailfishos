# ──────────────────────────────────────────────
# harbour-openhab-daemon: background service of the openHAB app, outside the
# app's sandbox and not part of the Jolla Store package. For now the
# UnifiedPush connector for Foghorn.
#
# Build: cd daemon && sfdk build   (spec in daemon/rpm/)
# The CI builds it per architecture and bundles it into the app package.
# ──────────────────────────────────────────────

TARGET = harbour-openhab-daemon
TEMPLATE = app

QT += core network dbus qml
QT -= gui

CONFIG += console c++11 link_pkgconfig
CONFIG -= app_bundle
# OpenSSL: headers only, libcrypto is loaded at run time (webpushcrypto.cpp).
PKGCONFIG += nemonotifications-qt5 mlite5
LIBS += -ldl

# EC_KEY & co.: deprecated in OpenSSL 3, but the only API also in OpenSSL 1.1.
QMAKE_CXXFLAGS += -Wno-deprecated-declarations

# Version-release of the package, passed by the spec; shown in the app's
# settings and compared with the package bundled in the app.
isEmpty(DAEMON_VERSION): DAEMON_VERSION = 0.6-1
DEFINES += APP_VERSION=\\\"$$DAEMON_VERSION\\\"

# Shared with the app: settings model, history file, connection choice.
INCLUDEPATH += $$PWD/src $$PWD/../src

SOURCES += \
    src/main.cpp \
    src/daemonsettings.cpp \
    src/pushstate.cpp \
    src/unifiedpushservice.cpp \
    src/webpushcrypto.cpp \
    ../src/cloud/cloudmessage.cpp \
    ../src/cloud/notificationstore.cpp \
    ../src/cloud/connectionmanager.cpp \
    ../src/cloud/remoteauth.cpp

HEADERS += \
    src/daemonsettings.h \
    src/pushstate.h \
    src/unifiedpushservice.h \
    src/webpushcrypto.h \
    ../src/cloud/cloudconfig.h \
    ../src/cloud/cloudmessage.h \
    ../src/cloud/notificationstore.h \
    ../src/cloud/connectionmanager.h \
    ../src/cloud/remoteauth.h

target.path = /usr/bin

# Lets Foghorn start the service (through systemd) when a push arrives and
# it is not running.
dbus_service.files = org.unifiedpush.Connector.harbour-openhab.service
dbus_service.path = /usr/share/dbus-1/services

# Runs the service in every user session.
systemd_unit.files = harbour-openhab-daemon.service
systemd_unit.path = /usr/lib/systemd/user

INSTALLS += target dbus_service systemd_unit

DISTFILES += \
    rpm/harbour-openhab-daemon.spec \
    org.unifiedpush.Connector.harbour-openhab.service \
    harbour-openhab-daemon.service \
    tests/webpush.pro
