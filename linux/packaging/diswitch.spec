Name:           diswitch
Version:        1.2.0
Release:        1%{?dist}
Summary:        Switch monitor inputs from the system tray
License:        MIT
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake
BuildRequires:  desktop-file-utils
BuildRequires:  gcc-c++
BuildRequires:  kf6-kglobalaccel-devel
BuildRequires:  make
BuildRequires:  qt6-qtbase-devel
BuildRequires:  qt6-qttools-devel
Requires:       ddcutil
Recommends:     qt6-qtwayland

%description
DiSwitch is a Qt system tray utility that switches monitor inputs through
DDC/CI. Toggle between two inputs with a global shortcut in KDE Plasma.

%prep
%autosetup

%build
%global _vpath_srcdir linux
%cmake -DDISWITCH_BUILD_TESTS=ON
%cmake_build

%install
install -Dm755 %{_vpath_builddir}/diswitch %{buildroot}%{_bindir}/diswitch
sed 's|@DISWITCH_BIN@|%{_bindir}/diswitch|g' linux/packaging/diswitch.desktop.in > diswitch.desktop
desktop-file-validate diswitch.desktop
install -Dm644 diswitch.desktop %{buildroot}%{_datadir}/applications/diswitch.desktop
install -Dm644 linux/packaging/diswitch.svg %{buildroot}%{_datadir}/icons/hicolor/scalable/apps/diswitch.svg

%check
%ctest

%files
%license LICENSE LICENSES THIRD_PARTY.md
%doc README.md
%{_bindir}/diswitch
%{_datadir}/applications/diswitch.desktop
%{_datadir}/icons/hicolor/scalable/apps/diswitch.svg

%changelog
* Wed Dec 30 2026 DiSwitch contributors - 1.2.0-1
- Package the two-input release with its MIT license.
