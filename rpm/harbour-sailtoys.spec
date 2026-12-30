Name:       harbour-sailtoys
Summary:    SailToys — manager for systemd --user services on Sailfish OS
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
SailToys is a native Sailfish OS Silica manager for systemd --user services
(SailToys and other user daemons), supporting start, stop, restart,
enable/disable auto-start on login, and SplitMode=none journal log inspection.

%prep
%setup -q -n %{name}-%{version}

%build
%cmake -DBUILD_TESTING=OFF %{?_with_debug:-DCMAKE_BUILD_TYPE=Debug}
%make_build

%install
%make_install
%if 0%{!?__debug_package:1}
strip %{buildroot}%{_bindir}/%{name}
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

%changelog
* Wed Dec 30 2026 Lukasz Tuz <lukasz@bitsandpixels.io> - 0.1.0-1
- Initial SailToys release with systemd --user service grid, detail controls, and journal viewer
