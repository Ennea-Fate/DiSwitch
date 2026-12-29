DiSwitch uses Qt under the GNU Lesser General Public License, version 3.
Qt is copyright The Qt Company Ltd. and other contributors.
DiSwitch's MIT license covers its own code and artwork. It does not replace
the licenses of the components below.

Qt and library replacement
--------------------------

Qt Core, Gui, Widgets and the Windows platform plugin are shared libraries.
Linux also uses Qt Network. See the accompanying GPL-3.0-only.txt and
LGPL-3.0-only.txt in Licenses (Windows) or the RPM license directory (Linux).
You may replace the libraries with compatible modified versions and reverse
engineer the application for debugging those modifications.

Windows: exit DiSwitch, back up its installation folder and replace the Qt
DLLs in that folder and platforms/qwindows.dll with an ABI-compatible build
for the same architecture and compiler. Restart DiSwitch. A writable private
copy of the installation directory also works. No signing key is needed.
The 1.2.0 Windows release uses Qt Base 6.12.1, MinGW x64. Obtain the matching
qtbase-everywhere-src-6.12.1.tar.xz alongside the installer from the same
release. The archive includes the sources and Qt build scripts. The installer
includes the SDK configuration and additional Qt third-party notices.

Linux: the distribution supplies the Qt and KGlobalAccel shared libraries.
Rebuild against an alternative Qt/KF6 prefix with CMAKE_PREFIX_PATH or use
compatible runtime libraries and plugins in a private environment.
KGlobalAccel uses LGPL-2.0-or-later and CC0-1.0; see the included texts.
ddcutil (GPL-2.0-or-later) runs as a separate program via its command-line
interface. The RPM depends on the system package. It does not redistribute
ddcutil, Qt or KDE binaries.

Windows runtime and installer
------------------------------

The Windows installer includes notices for the Rust standard library,
MinGW-w64 and winpthreads, GCC runtime (GPLv3 with GCC Runtime Library
Exception 3.1), and Inno Setup. The Rust component is built with rustc
without external crates. Consult the supplied component notices for
copyright, exceptions and individual license terms.

Inno Setup is copyright Jordan Russell and Martijn Laan. Its notices and
website references are retained. The installer is built with Inno Setup 6.
