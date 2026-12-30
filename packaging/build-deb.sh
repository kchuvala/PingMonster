#!/bin/sh
# Builds build/pingmonster_VERSION_ARCH.deb. Run through "make deb".
set -eu
VERSION=${VERSION:-1.3.0}
ARCH=$(dpkg --print-architecture)
WORK=build/deb
ROOT=$WORK/pingmonster
umask 022
rm -rf "$WORK"
mkdir -p "$ROOT/DEBIAN" "$WORK/debian"
make install PREFIX=/usr DESTDIR="$ROOT"
strip --strip-unneeded "$ROOT/usr/bin/pingmonster"
install -Dm644 README.md "$ROOT/usr/share/doc/pingmonster/README.md"
install -Dm644 LICENSE "$ROOT/usr/share/doc/pingmonster/copyright"

# Work out the library dependencies from the program itself.
printf 'Source: pingmonster\n\nPackage: pingmonster\nArchitecture: any\n' > "$WORK/debian/control"
DEPS=$(cd "$WORK" && dpkg-shlibdeps -O pingmonster/usr/bin/pingmonster | sed -n 's/^shlibs:Depends=//p')
[ -n "$DEPS" ]
# Newer releases renamed the GTK packages with a t64 suffix; accept either name.
DEPS=$(printf '%s' "$DEPS" | sed -E 's/(^|, )([a-z0-9.+-]+)t64( \([^)]*\))?/\1\2t64\3 | \2\3/g')

cat > "$ROOT/DEBIAN/control" <<EOF
Package: pingmonster
Version: $VERSION
Architecture: $ARCH
Maintainer: ${MAINTAINER:-PingMonster <pingmonster@localhost>}
Installed-Size: $(du -sk "$ROOT/usr" | cut -f1)
Depends: $DEPS
Recommends: iputils-ping
Section: net
Priority: optional
Description: Monitor which hosts on your network are online
 PingMonster pings a list of hosts, each at its own interval, and shows
 their state in colors you choose. Hosts can be grouped, paused, or kept
 always visible above a scrolling list.
EOF
(cd "$ROOT" && find usr -type f -exec md5sum {} + > DEBIAN/md5sums)
dpkg-deb --root-owner-group --build "$ROOT" "build/pingmonster_${VERSION}_${ARCH}.deb"
