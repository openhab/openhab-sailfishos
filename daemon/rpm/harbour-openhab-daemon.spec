# Background service of the openHAB app. Not for the Jolla Store (Harbour
# forbids services outside the app sandbox). Distribution:
#   * built per architecture by the CI and bundled inside the app package,
#     installed from the app's settings page
#   * attached to the GitHub releases for direct installation
#
# Needs a UnifiedPush distributor (Foghorn) at run time; not a package
# dependency, the app's settings page tells when it is missing.
# libcrypto is loaded at run time (OpenSSL 1.1 on Sailfish OS 4, 3 on 5), so
# one package serves both.

# --- version inheritance (single source of truth = app spec) ---------------
# Read from rpm/harbour-openhab.spec at parse time. %%_sourcedir is
# <project>/daemon/rpm for mb2 / sfdk. The fallback only shows that the app
# spec was not found.
%define app_spec %{_sourcedir}/../../rpm/harbour-openhab.spec
%define app_ver %(sed -n 's/^Version:[[:space:]]*//p' %{app_spec} 2>/dev/null | head -n1)
%define app_rel %(sed -n 's/^Release:[[:space:]]*//p' %{app_spec} 2>/dev/null | head -n1)
%if "%{app_ver}" == ""
%define app_ver 0
%endif
%if "%{app_rel}" == ""
%define app_rel 1
%endif

Name:       harbour-openhab-daemon

Summary:    Background service of the openHAB app (UnifiedPush)
Version:    %{app_ver}
Release:    %{app_rel}
License:    EPL-2.0
URL:        https://github.com/openhab/openhab-sailfishos
Source0:    %{name}-%{version}.tar.bz2

BuildRequires:  pkgconfig(Qt5Core)
BuildRequires:  pkgconfig(Qt5DBus)
BuildRequires:  pkgconfig(Qt5Network)
BuildRequires:  pkgconfig(Qt5Qml)
BuildRequires:  pkgconfig(Qt5Test)
BuildRequires:  pkgconfig(openssl)
BuildRequires:  pkgconfig(nemonotifications-qt5)
BuildRequires:  pkgconfig(mlite5)

%description
Receives push notifications from the openHAB add-on UnifiedPush through a
UnifiedPush distributor (Foghorn) and shows notifications in event-view, also while the openHAB app is closed.

%prep
%setup -q -n %{name}-%{version}

%build
%qmake5 DAEMON_VERSION=%{version}-%{release}
make %{?_smp_mflags}

%install
rm -rf %{buildroot}
%qmake5_install

%check
# RFC 8291 test vector and key generation; runs only where the build engine
# can execute the binaries (i486).
case "%{_arch}" in
    i?86|x86_64) _run=1 ;;
    *) _run=0 ;;
esac
TESTDIR="%{_builddir}/test-build-webpush"
rm -rf "$TESTDIR"
mkdir -p "$TESTDIR"
SRCDIR="$(pwd)"
if [ ! -f "$SRCDIR/tests/webpush.pro" ] && [ -f Makefile ]; then
    # Shadow build: the project file named in the Makefile.
    _pro=$(grep -m1 -oE '[^ ]+daemon\.pro' Makefile)
    SRCDIR=$(cd "$(dirname "$_pro")" && pwd)
fi
cd "$TESTDIR"
/usr/bin/qmake "$SRCDIR/tests/webpush.pro"
make %{?_smp_mflags}
if [ "$_run" -eq 1 ]; then
    ./tst_webpush || exit 1
fi

%post
# Start in every user session from now on.
systemctl --global enable harbour-openhab-daemon.service >/dev/null 2>&1 || :
systemctl-user daemon-reload >/dev/null 2>&1 || :
if [ "$1" -eq 1 ]; then
    # Foghorn reads the connectors it may start only when it starts.
    systemctl-user try-restart foghornd.service >/dev/null 2>&1 || :
fi
# Copies outside the unit (started by D-Bus before it existed, or by hand)
# would keep the bus name and the old binary.
pkill -TERM -f "^%{_bindir}/%{name}" >/dev/null 2>&1 || :
for _i in 1 2 3 4 5 6 7 8 9 10; do
    pgrep -f "^%{_bindir}/%{name}" >/dev/null 2>&1 || break
    sleep 0.5
done
pkill -KILL -f "^%{_bindir}/%{name}" >/dev/null 2>&1 || :
# Installed from the app: runs right away. Upgrade: the new binary takes over.
systemctl-user restart harbour-openhab-daemon.service >/dev/null 2>&1 || :

%preun
if [ "$1" -eq 0 ]; then
    systemctl-user stop harbour-openhab-daemon.service >/dev/null 2>&1 || :
    # Best effort: remove the registration at the distributor and the device
    # at the add-on, as the device user; else pushes keep coming.
    _uid=$(getent passwd 100000 | cut -d: -f3)
    _gid=$(getent passwd 100000 | cut -d: -f4)
    _home=$(getent passwd 100000 | cut -d: -f6)
    if [ -n "$_uid" ] && [ -S "/run/user/$_uid/dbus/user_bus_socket" ]; then
        systemd-run --wait --quiet --uid="$_uid" --gid="$_gid" -p RuntimeMaxSec=20 \
            --setenv=HOME="$_home" \
            --setenv=XDG_RUNTIME_DIR=/run/user/"$_uid" \
            --setenv=DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/"$_uid"/dbus/user_bus_socket \
            %{_bindir}/%{name} --unregister >/dev/null 2>&1 || :
    fi
    # The sandboxed app tells from this file that the service is installed.
    if [ -n "$_home" ]; then
        rm -f "$_home/.local/share/org.openhab/harbour-openhab/push-daemon.json" || :
    fi
    systemctl --global disable harbour-openhab-daemon.service >/dev/null 2>&1 || :
fi

%postun
if [ "$1" -eq 0 ]; then
    systemctl-user daemon-reload >/dev/null 2>&1 || :
fi

%files
%defattr(-,root,root,-)
%{_bindir}/%{name}
%{_datadir}/dbus-1/services/org.unifiedpush.Connector.harbour-openhab.service
%{_prefix}/lib/systemd/user/%{name}.service
