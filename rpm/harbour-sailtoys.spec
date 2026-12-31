Name:       harbour-sailtoys
Summary:    SailToys — modular quality-of-life manager and toys for Sailfish OS
Version:    0.1.0
Release:    1
License:    MIT
URL:        https://github.com/ltuz/harbour-sailtoys
Source0:    %{name}-%{version}.tar.bz2

Requires:   sailfishsilica-qt5 >= 0.10.9

BuildRequires:  pkgconfig(sailfishapp) >= 1.0.2
BuildRequires:  pkgconfig(Qt5Core)
BuildRequires:  pkgconfig(Qt5DBus)
BuildRequires:  pkgconfig(Qt5Gui)
BuildRequires:  pkgconfig(Qt5Qml)
BuildRequires:  pkgconfig(Qt5Quick)
BuildRequires:  cmake
BuildRequires:  desktop-file-utils

%description
SailToys is a native Sailfish OS Silica manager for SailToys systemd --user
services, supporting start, stop, restart, enable/disable auto-start on login,
opening toy UIs, and SplitMode=none journal log inspection.

%package snapshare
Summary:    SnapShare toy — photo capture watcher and one-tap share overlay
Requires:   sailfishsilica-qt5 >= 0.10.9
Requires:   sailfishshare-components
Requires:   sailfish-components-pickers-qt5
Requires:   nemo-qml-plugin-dbus-qt5

%description snapshare
Standalone SailToys module that watches ~/Pictures/Camera via inotify for
newly captured photos, surfaces a floating overlay thumbnail or notification,
and invokes Sailfish.Share in one tap without requiring SailToys.

%prep
%setup -q -n %{name}-%{version}

%build
%cmake -DBUILD_TESTING=OFF %{?_with_debug:-DCMAKE_BUILD_TYPE=Debug}
%make_build

%install
%make_install
%if 0%{!?__debug_package:1}
strip %{buildroot}%{_bindir}/%{name}
strip %{buildroot}%{_bindir}/%{name}-snapshare-daemon
strip --strip-unneeded %{buildroot}%{_libdir}/qt5/qml/harbour/sailtoys/snapshare/*.so
%endif

desktop-file-install --delete-original \
  --dir %{buildroot}%{_datadir}/applications \
  %{buildroot}%{_datadir}/applications/*.desktop

%files
%defattr(-,root,root,-)
%{_bindir}/%{name}
%{_datadir}/%{name}
%{_datadir}/applications/%{name}.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.png

%files snapshare
%defattr(-,root,root,-)
%{_bindir}/%{name}-snapshare-daemon
%{_libdir}/qt5/qml/harbour/sailtoys/snapshare
%{_datadir}/%{name}/toys/snapshare
%{_datadir}/%{name}-snapshare
%{_datadir}/icons/hicolor/*/apps/%{name}-snapshare.png
%{_userunitdir}/%{name}-snapshare-daemon.service

%changelog
* Wed Dec 30 2026 Lukasz Tuz <lukasz@bitsandpixels.io> - 0.1.0-1
- Initial SailToys release with systemd --user service grid, detail controls, and journal viewer
