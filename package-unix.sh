#!/usr/bin/env bash
set -euo pipefail
ROOT=$(cd "$(dirname "$0")" && pwd)
VERSION=$(cat "$ROOT/VERSION.txt")
BIN=${1:?usage: package-unix.sh /path/to/zfm [amd64|arm64]}
ARCH=${2:-amd64}
MAKE_RPM=${3:-no}
case "$ARCH" in
  amd64) DEB_DIR="$ROOT/.tools/local-packages/ubuntu-deb-amd64"; DEB_ARCH=amd64 ;;
  arm64) DEB_DIR="$ROOT/.tools/local-packages/ubuntu-deb-arm64"; DEB_ARCH=arm64 ;;
  *) echo "architecture must be amd64 or arm64" >&2; exit 2 ;;
esac
test -x "$BIN"
mkdir -p "$DEB_DIR" "$ROOT/.tools/local-packages/rhel-rpm"

if command -v dpkg-deb >/dev/null 2>&1; then
  work=$(mktemp -d)
  trap 'rm -rf "$work"' EXIT
  install -Dm755 "$BIN" "$work/usr/bin/zfm"
  install -Dm644 "$ROOT/README.md" "$work/usr/share/doc/zpaq-fm/README.md"
  install -Dm644 "$ROOT/GUIDE.ru.txt" "$work/usr/share/doc/zpaq-fm/GUIDE.ru.txt"
  install -Dm644 "$ROOT/GUIDE.en.txt" "$work/usr/share/doc/zpaq-fm/GUIDE.en.txt"
  install -Dm644 "$ROOT/NOTICE.txt" "$work/usr/share/doc/zpaq-fm/NOTICE.txt"
  mkdir -p "$work/DEBIAN"
  cat > "$work/DEBIAN/control" <<EOF
Package: zpaq-fm
Version: $VERSION
Section: utils
Priority: optional
Architecture: $DEB_ARCH
Maintainer: nr084
Description: Z-PAQ File Manager (ZPAQ-fm)
EOF
  dpkg-deb --build "$work" "$DEB_DIR/zfm_${VERSION}_${DEB_ARCH}.deb"
else
  echo 'dpkg-deb is required for the Ubuntu package' >&2
  exit 2
fi

if [ "$MAKE_RPM" != "yes" ]; then exit 0; fi

if command -v rpmbuild >/dev/null 2>&1; then
  top=$(mktemp -d)
  trap 'rm -rf "$top"' EXIT
  mkdir -p "$top"/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
  install -Dm755 "$BIN" "$top/BUILD/zfm"
  cat > "$top/SPECS/zfm.spec" <<EOF
Name: zpaq-fm
Version: $VERSION
Release: 1
Summary: Z-PAQ File Manager (ZPAQ-fm)
License: BSD-2-Clause
BuildArch: $([ "$ARCH" = "arm64" ] && echo aarch64 || echo x86_64)
%description
Z-PAQ File Manager (ZPAQ-fm) manages files and ZPAQ archives.
%install
install -D -m 755 %{_builddir}/zfm %{buildroot}/usr/bin/zfm
%files
/usr/bin/zfm
EOF
  rpmbuild --define "_topdir $top" -bb "$top/SPECS/zfm.spec"
  cp "$top/RPMS/x86_64/"*.rpm "$ROOT/.tools/local-packages/rhel-rpm/zfm-${VERSION}-1.x86_64.rpm"
elif command -v pwsh >/dev/null 2>&1 && [ -f "$ROOT/.tools/make-rpm.ps1" ]; then
  pwsh -NoProfile -File "$ROOT/.tools/make-rpm.ps1" \
    -Binary "$ROOT/.tools/local-packages/rhel-rpm/zfm" \
    -Output "$ROOT/.tools/local-packages/rhel-rpm/zfm-${VERSION}-1.x86_64.rpm"
else
  echo 'rpmbuild or PowerShell make-rpm.ps1 is required for the RHEL package' >&2
  exit 2
fi
