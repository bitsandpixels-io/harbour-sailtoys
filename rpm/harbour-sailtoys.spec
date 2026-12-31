Name:       harbour-sailtoys
Summary:    SailToys — quality-of-life manager and toys for Sailfish OS
Version:    0.2.0
Release:    1
License:    MIT
URL:        https://github.com/ltuz/harbour-sailtoys
Source0:    %{name}-%{version}.tar.bz2

Requires:   sailfishsilica-qt5 >= 0.10.9
Requires:   sailfishshare-components
Requires:   sailfish-components-pickers-qt5
Requires:   nemo-qml-plugin-dbus-qt5

BuildRequires:  pkgconfig(sailfishapp) >= 1.0.2
BuildRequires:  pkgconfig(Qt5Core)
BuildRequires:  pkgconfig(Qt5DBus)
BuildRequires:  pkgconfig(Qt5Gui)
BuildRequires:  pkgconfig(Qt5Qml)
BuildRequires:  pkgconfig(Qt5Quick)
BuildRequires:  cmake
BuildRequires:  desktop-file-utils

%description
SailToys is a native Sailfish OS Silica manager and collection of background
toys, including systemd --user service management and the SnapShare photo
watcher and floating image share proxy.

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

%post
/usr/bin/sailfish-share-update-cache >/dev/null 2>&1 || :

%postun
/usr/bin/sailfish-share-update-cache >/dev/null 2>&1 || :

%files
%defattr(-,root,root,-)
%{_bindir}/%{name}
%{_bindir}/%{name}-snapshare-daemon
%{_libdir}/qt5/qml/harbour/sailtoys/snapshare
%{_datadir}/%{name}
%{_datadir}/%{name}-snapshare
%{_datadir}/applications/%{name}.desktop
%{_datadir}/applications/%{name}-snapshare-share.desktop
%{_datadir}/icons/hicolor/*/apps/%{name}.png
%{_datadir}/icons/hicolor/*/apps/%{name}-snapshare.png
%{_userunitdir}/%{name}-snapshare-daemon.service

%changelog
* Thu Dec 31 2026 Lukasz Tuz <lukasz@bitsandpixels.io> - 0.2.0-1
- Release 0.2.0

* Wed Dec 30 2026 Lukasz Tuz <lukasz@bitsandpixels.io> - 0.1.0-1
- Initial SailToys release with systemd --user service grid, detail controls, and journal viewer
