# ──────────────────────────────────────────────
# C++ unit tests for the openHAB Cloud notifications:
# CloudMessage (parser, deduplication), NotificationStore (history file)
# and NotificationPoller (against an HTTP server on 127.0.0.1, no internet).
#
# Build:  cd tests/unittest && qmake5 cloudnotifications.pro && make
# Run:    ./tst_cloudnotifications
# ──────────────────────────────────────────────

QT       += testlib network
QT       -= gui

CONFIG   += testcase console c++11
CONFIG   -= app_bundle

TARGET    = tst_cloudnotifications
TEMPLATE  = app

INCLUDEPATH += ../../src

SOURCES  += tst_cloudnotifications.cpp \
            ../../src/cloud/cloudmessage.cpp \
            ../../src/cloud/notificationstore.cpp \
            ../../src/cloud/notificationpoller.cpp \
            ../../src/cloud/notificationhistorymodel.cpp

HEADERS  += ../../src/cloud/cloudconfig.h \
            ../../src/cloud/cloudmessage.h \
            ../../src/cloud/notificationstore.h \
            ../../src/cloud/notificationpoller.h \
            ../../src/cloud/notificationhistorymodel.h
