# ──────────────────────────────────────────────
# Unit tests for the Web Push decryption of the background service
# (RFC 8291 test vector, key generation). No network, no D-Bus.
#
# Build:  cd daemon/tests && qmake5 webpush.pro && make
# Run:    ./tst_webpush
# ──────────────────────────────────────────────

QT       += testlib
QT       -= gui

CONFIG   += testcase console c++11 link_pkgconfig
CONFIG   -= app_bundle
PKGCONFIG += openssl

TARGET    = tst_webpush
TEMPLATE  = app

QMAKE_CXXFLAGS += -Wno-deprecated-declarations

INCLUDEPATH += ../src

SOURCES  += tst_webpush.cpp \
            ../src/webpushcrypto.cpp

HEADERS  += ../src/webpushcrypto.h
