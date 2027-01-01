#!/bin/sh
# Builds two packages in build/: pingmonster (GTK) and pingmonster-cli (console, no GTK).
# Run through "make deb".
set -eu
VERSION=${VERSION:-$(sed -n 's/.*kVersion = "\(.*\)".*/\1/p' src/core/version.h)}
ARCH=$(dpkg --print-architecture)
WORK=build/deb
umask 022
rm -rf "$WORK"
mkdir -p "$WORK/debian"

# package NAME INSTALL-TARGET SUMMARY < DESCRIPTION
package() {
  root=$WORK/$1
  mkdir -p "$root/DEBIAN"
  make "$2" PREFIX=/usr DESTDIR="$root"
  strip --strip-unneeded "$root/usr/bin/$1"
  install -Dm644 README.md "$root/usr/share/doc/$1/README.md"
  install -Dm644 docs/users-guide.md "$root/usr/share/doc/$1/docs/users-guide.md"
  install -Dm644 -t "$root/usr/share/doc/$1/docs/images" docs/images/*.png
  install -Dm644 LICENSE "$root/usr/share/doc/$1/copyright"
  if [ "$1" = pingmonster-cli ]; then
    { printf '\n\nThis program contains FTXUI, https://github.com/ArthurSonzogni/FTXUI:\n\n'; cat src/third_party/ftxui/LICENSE; } >> "$root/usr/share/doc/$1/copyright"
  fi

  # Work out the library dependencies from the program itself.
  printf 'Source: pingmonster\n\nPackage: %s\nArchitecture: any\n' "$1" > "$WORK/debian/control"
  deps=$(cd "$WORK" && dpkg-shlibdeps -O "$1/usr/bin/$1" | sed -n 's/^shlibs:Depends=//p')
  [ -n "$deps" ]
  # Newer releases renamed the GTK packages with a t64 suffix; accept either name.
  deps=$(printf '%s' "$deps" | sed -E 's/(^|, )([a-z0-9.+-]+)t64( \([^)]*\))?/\1\2t64\3 | \2\3/g')
  {
    echo "Package: $1"
    echo "Version: $VERSION"
    echo "Architecture: $ARCH"
    echo "Maintainer: ${MAINTAINER:-PingMonster <pingmonster@localhost>}"
    echo "Installed-Size: $(du -sk "$root/usr" | cut -f1)"
    echo "Depends: $deps"
    echo "Recommends: iputils-ping"
    echo "Section: net"
    echo "Priority: optional"
    echo "Description: $3"
    cat
  } > "$root/DEBIAN/control"
  (cd "$root" && find usr -type f -exec md5sum {} + > DEBIAN/md5sums)
  dpkg-deb --root-owner-group --build "$root" "build/$1_${VERSION}_${ARCH}.deb"
}

package pingmonster install "Monitor which hosts on your network are online" <<EOF
 PingMonster pings a list of hosts, each at its own interval, and shows
 their state in colors you choose. Hosts can be grouped, paused, or kept
 always visible above a scrolling list.
EOF
package pingmonster-cli install-cli "Monitor which hosts are online, in a terminal" <<EOF
 The console version of PingMonster, with a full text interface and commands
 for scripts. It uses the same settings file and does not need a display.
EOF
