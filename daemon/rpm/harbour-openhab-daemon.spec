# Background service of the openHAB app. Not for the Jolla Store (Harbour
# forbids services outside the app sandbox): OpenRepos / Chum / GitHub.
#
# Prototype: binary and D-Bus activation file only. The systemd user unit
# and the install from the app come later.

Name:       harbour-openhab-daemon

Summary:    Background service of the openHAB app (UnifiedPush)
Version:    0.6
Release:    1
License:    EPL-2.0
URL:        www.openhab.org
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
UnifiedPush distributor (Foghorn) and shows them, also while the openHAB app
is closed.

%prep
%setup -q -n %{name}-%{version}

%build
%qmake5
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

%files
%defattr(-,root,root,-)
%{_bindir}/%{name}
%{_datadir}/dbus-1/services/org.unifiedpush.Connector.harbour-openhab.service
