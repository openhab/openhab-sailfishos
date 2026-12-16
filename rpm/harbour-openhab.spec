%define __requires_exclude ^libQt5Core.*$

# --- optional bundling of the background service ---------------------------
# The CI builds harbour-openhab-daemon (daemon/) for the same architecture
# into daemon-rpm/RPMS/ first; if it is there, it is bundled, and the settings
# page installs it from there. Local builds and OBS have none: the settings
# page then names the package instead. Both paths, because %%_sourcedir
# differs between build systems (mb2: <project>/rpm).
%define daemon_rpm_file %(ls -1 %{_sourcedir}/../daemon-rpm/RPMS/harbour-openhab-daemon-*.rpm %{_sourcedir}/daemon-rpm/RPMS/harbour-openhab-daemon-*.rpm 2>/dev/null | grep -v -e debuginfo -e debugsource | head -n1)

Name:       harbour-openhab

Summary:    openHAB client for Sailfish OS
Version:    0.6
Release:    1
License:    EPL-2.0
URL:        www.openhab.org
Source0:    %{name}-%{version}.tar.bz2
Requires:   sailfishsilica-qt5 >= 0.10.9
Requires:   nemo-qml-plugin-configuration-qt5
Requires:   sailfish-components-webview-qt5
# WebView.qml imports these; on devices the browser pulls them in, the emulator lacks them
Requires:   sailfish-components-webview-qt5-popups
Requires:   sailfish-components-webview-qt5-pickers
# NFC read/write feedback goes through the system notification area
Requires:   nemo-qml-plugin-notifications-qt5
# Tapping a notification calls the app over D-Bus
Requires:   nemo-qml-plugin-dbus-qt5
#Requires:   qt5-qtimageformats-plugin-webp - maybe required for displaying of item type "Image", but should be installed automatically.
#Requires:   qt5-qtmultimedia-plugin-mediaservice-gstmediaplayer #If a future implementation switches back to QtMultimedia's Video QML type, add this line
BuildRequires:  pkgconfig(sailfishapp) >= 1.0.2
BuildRequires:  pkgconfig(Qt5Core)
BuildRequires:  pkgconfig(Qt5Qml)
BuildRequires:  pkgconfig(Qt5Quick)
BuildRequires:  desktop-file-utils
BuildRequires:  pkgconfig(qt5embedwidget)
BuildRequires:  pkgconfig(Qt5Test)
BuildRequires:  pkgconfig(Qt5DBus)
BuildRequires:  pkgconfig(Qt5Network)
BuildRequires:  pkgconfig(nemonotifications-qt5)

%description
This native app brings your main-ui and sitemaps from openHAB directly to your Sailfish OS smartphone.

The documentation is available at www.openhab.org/docs/

%if 0%{?_chum}
Title: openHAB
Type: desktop-application
DeveloperName: openHAB-Foundation-e.V.
Categories:
 - Utility
 - Network
Custom:
  Repo: https://github.com/openhab/openhab-sailfishos
PackageIcon: https://github.com/openhab/openhab-sailfishos/raw/main/icons/172x172/harbour-openhab.png
Screenshots:
 - https://github.com/openhab/openhab-sailfishos/raw/main/docs/images/sitemap-1.png
 - https://github.com/openhab/openhab-sailfishos/raw/main/docs/images/sitemap-2.png
 - https://github.com/openhab/openhab-sailfishos/raw/main/docs/images/navigation-page.png
 - https://github.com/openhab/openhab-sailfishos/raw/main/docs/images/main-ui.png
 - https://github.com/openhab/openhab-sailfishos/raw/main/docs/images/settings-1.png
 - https://github.com/openhab/openhab-sailfishos/raw/main/docs/images/cover-with-coveractions.png
 - https://github.com/openhab/openhab-sailfishos/raw/main/docs/images/sitemap-nfc.png
Links:
  Homepage: https://www.openhab.org
  Help: https://forum.sailfishos.org/t/openhab-native-app-for-smart-home-automation
  Bugtracker: https://github.com/openhab/openhab-sailfishos/issues
%endif

%prep
%setup -q -n %{name}-%{version}

%build

%qmake5

%make_build

%install
%qmake5_install


# Bundle the background service package (see top of this spec).
%if "%{daemon_rpm_file}" != ""
install -d %{buildroot}%{_datadir}/%{name}/daemon
cp "%{daemon_rpm_file}" %{buildroot}%{_datadir}/%{name}/daemon/
%endif

desktop-file-install --delete-original         --dir %{buildroot}%{_datadir}/applications                %{buildroot}%{_datadir}/applications/*.desktop

%check
# ── Run automated tests (also executed by sfdk build) ──
# Works for: standard rpmbuild, sfdk in-tree, and sfdk shadow builds
export QT_QPA_PLATFORM=offscreen
export HOME=%{_builddir}

# ── Locate the source tree ──
# Priority: 1) extracted tarball  2) CWD  3) Makefile grep (shadow build)
SRCDIR=""
if [ -d "%{_builddir}/%{name}-%{version}/tests" ]; then
    SRCDIR="%{_builddir}/%{name}-%{version}"
elif [ -d tests ]; then
    SRCDIR="$(pwd)"
elif [ -f Makefile ]; then
    _pro=$(grep -m1 -oE '[^ ]+harbour-openhab\.pro' Makefile)
    if [ -n "$_pro" ]; then
        _dir=$(dirname "$_pro")
        # resolve to an absolute path (handles relative & absolute refs)
        SRCDIR=$(cd "$_dir" 2>/dev/null && pwd)
    fi
fi

if [ -z "$SRCDIR" ] || [ ! -d "$SRCDIR/tests" ]; then
    echo "ERROR: tests/ directory not found – failing build"
    echo "  CWD:       $(pwd)"
    echo "  _builddir: %{_builddir}"
    echo "  tried:     $SRCDIR"
    exit 1
fi

echo "── Source directory: $SRCDIR ──"

# Build & run tests in dedicated out-of-tree directories under %%{_builddir}
# so generated files (Makefiles, .o, binaries) never pollute the source tree.
# Using qmake directly (not %%qmake5 macro) with an explicit .pro path avoids
# the path-concatenation issue that the macro can cause in shadow builds.

# Resolve the REAL qmake binary, bypassing the mb2 wrapper.
# The mb2 wrapper (in ~/.mb2/wrappers/) prepends the project root to the CWD
# which breaks sub-project builds.  The wrapper itself calls /usr/bin/qmake.
QMAKE=""
for _qm in /usr/bin/qmake /usr/lib/qt5/bin/qmake; do
    if [ -x "$_qm" ]; then
        QMAKE="$_qm"
        break
    fi
done
if [ -z "$QMAKE" ]; then
    echo "ERROR: qmake not found at /usr/bin/qmake or /usr/lib/qt5/bin/qmake"
    exit 1
fi
echo "── Using qmake: $QMAKE ──"

# Cross-compilation check: the sfdk build engine is x86 – ARM binaries
# (aarch64, armv7hl) cannot be executed there.  We still *compile* the tests
# to verify the code builds, but only *run* them for the native i486 target.
_can_execute=1
case "%{_arch}" in
    i?86|x86_64) ;;
    *)
        _can_execute=0
        echo "── Cross-compiling for %{_arch} – tests will be compiled but not executed ──"
        ;;
esac

echo "── Building C++ unit tests (out-of-tree) ──"
UNITTEST_BUILDDIR="%{_builddir}/test-build-unittest"
# Wipe first: %%{_builddir} survives between SDK builds, so make would
# otherwise find a stale target up to date and skip the compile.
rm -rf "$UNITTEST_BUILDDIR"
mkdir -p "$UNITTEST_BUILDDIR"
cd "$UNITTEST_BUILDDIR"
"$QMAKE" "$SRCDIR/tests/unittest/unittest.pro"
make %{?_smp_mflags}
if [ "$_can_execute" -eq 1 ]; then
    echo "── Running tst_ssemanager ──"
    ./tst_ssemanager || exit 1
else
    echo "── Skipping tst_ssemanager execution (cross-compiled for %{_arch}) ──"
fi

echo "── Building NFC codec tests (out-of-tree) ──"
# Separate project on purpose: NfcCodec must build without QtNetwork and
# without a D-Bus connection, which is what makes it runnable here.
NFCTEST_BUILDDIR="%{_builddir}/test-build-nfccodec"
# Wipe first: %%{_builddir} survives between SDK builds, so make would
# otherwise find a stale target up to date and skip the compile.
rm -rf "$NFCTEST_BUILDDIR"
mkdir -p "$NFCTEST_BUILDDIR"
cd "$NFCTEST_BUILDDIR"
"$QMAKE" "$SRCDIR/tests/unittest/nfccodec.pro"
make %{?_smp_mflags}
if [ "$_can_execute" -eq 1 ]; then
    echo "── Running tst_nfccodec ──"
    ./tst_nfccodec || exit 1
else
    echo "── Skipping tst_nfccodec execution (cross-compiled for %{_arch}) ──"
fi

echo "── Building ConnectionManager tests (out-of-tree) ──"
# Local/remote selection against HTTP servers on 127.0.0.1 -- no internet
# access needed; skipped by the test itself if loopback HTTP is unusable.
CONNTEST_BUILDDIR="%{_builddir}/test-build-connectionmanager"
rm -rf "$CONNTEST_BUILDDIR"
mkdir -p "$CONNTEST_BUILDDIR"
cd "$CONNTEST_BUILDDIR"
"$QMAKE" "$SRCDIR/tests/unittest/connectionmanager.pro"
make %{?_smp_mflags}
if [ "$_can_execute" -eq 1 ]; then
    echo "── Running tst_connectionmanager ──"
    ./tst_connectionmanager || exit 1
else
    echo "── Skipping tst_connectionmanager execution (cross-compiled for %{_arch}) ──"
fi

echo "── Building cloud notification tests (out-of-tree) ──"
# Parser, history file and polling against an HTTP server on 127.0.0.1.
CLOUDTEST_BUILDDIR="%{_builddir}/test-build-cloudnotifications"
rm -rf "$CLOUDTEST_BUILDDIR"
mkdir -p "$CLOUDTEST_BUILDDIR"
cd "$CLOUDTEST_BUILDDIR"
"$QMAKE" "$SRCDIR/tests/unittest/cloudnotifications.pro"
make %{?_smp_mflags}
if [ "$_can_execute" -eq 1 ]; then
    echo "── Running tst_cloudnotifications ──"
    ./tst_cloudnotifications || exit 1
else
    echo "── Skipping tst_cloudnotifications execution (cross-compiled for %{_arch}) ──"
fi

echo "── Building QML / JS tests (out-of-tree) ──"
QMLTEST_BUILDDIR="%{_builddir}/test-build-qmltest"
# Wipe first: %%{_builddir} survives between SDK builds, so make would
# otherwise find a stale target up to date and skip the compile.
rm -rf "$QMLTEST_BUILDDIR"
mkdir -p "$QMLTEST_BUILDDIR"
cd "$QMLTEST_BUILDDIR"
"$QMAKE" "$SRCDIR/tests/qmltest/qmltest.pro"
make %{?_smp_mflags}
if [ "$_can_execute" -eq 1 ]; then
    echo "── Running tst_qml ──"
    ./tst_qml || exit 1
else
    echo "── Skipping tst_qml execution (cross-compiled for %{_arch}) ──"
fi

%files
%defattr(-,root,root,-)
%{_bindir}/%{name}
%{_datadir}/%{name}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.png


