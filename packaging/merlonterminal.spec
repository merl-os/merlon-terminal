# Built with scripts/dev.sh rpm and checked with scripts/rpmtest.sh

Name:           merlonterminal
Version:        0.1.0
Release:        1%{?dist}
Summary:        Terminal for Plasma with its tabs in the title bar

License:        GPL-3.0-or-later
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake >= 3.22
BuildRequires:  desktop-file-utils
BuildRequires:  extra-cmake-modules
BuildRequires:  gcc-c++
BuildRequires:  gettext
BuildRequires:  ninja-build
BuildRequires:  python3
BuildRequires:  cmake(KF6ColorScheme)
BuildRequires:  cmake(KF6Config)
BuildRequires:  cmake(KF6CoreAddons)
BuildRequires:  cmake(KF6Crash)
BuildRequires:  cmake(KF6I18n)
BuildRequires:  cmake(KF6IconThemes)
BuildRequires:  cmake(KF6Parts)
BuildRequires:  cmake(KF6WidgetsAddons)
BuildRequires:  cmake(KF6WindowSystem)
BuildRequires:  cmake(Qt6Widgets)
# For the tests.
BuildRequires:  konsole-part

# It has the terminal itself, and nothing at build time tells that it is needed.
Requires:       konsole-part
# The colours and the font.
Recommends:     aerro-theme

%description
Terminal for KDE Plasma with its tabs in the title bar and panes side by side.
The terminal itself is that of Konsole, with its profiles and settings.

%prep
%autosetup

%build
%cmake -G Ninja
%cmake_build

%install
%cmake_install
%find_lang %{name}

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/%{name}.desktop
%ctest

%files -f %{name}.lang
%{_bindir}/%{name}
%{_datadir}/applications/%{name}.desktop
%dir %{_datadir}/licenses/%{name}
%license %{_datadir}/licenses/%{name}/LICENSE

%changelog
* Mon Dec 28 2026 MerlOS - 0.1.0-1
- First package
