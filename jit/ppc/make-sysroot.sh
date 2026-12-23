#!/bin/sh
# Cross sysroot for FS-UAE main (PPC JIT work): the lane run's powerpcspe
# packages, resolved by apt (private root), unpacked with dpkg -x.
set -eu
W=/srv/data1/tabor-build/fsuae-jit
REPO=/srv/data1/tabor-lanes/t-games/runs/174a1b58-8975-4439-b1d9-1d69de90a399/extra
mkdir -p $W/apt/etc/apt/sources.list.d $W/apt/var/lib/apt/lists/partial $W/apt/var/cache/apt/archives/partial $W/apt/var/lib/dpkg $W/sysroot
: > $W/apt/var/lib/dpkg/status
mkdir -p $W/apt/etc/apt/apt.conf.d $W/apt/etc/apt/preferences.d
cat > $W/apt/etc/apt/sources.list <<SRC
deb [trusted=yes arch=powerpcspe,all] file:$REPO ./
deb [trusted=yes arch=all] https://snapshot.debian.org/archive/debian/20261102T220000Z trixie main
SRC
cat > $W/apt.conf <<CONF
Dir "$W/apt/";
Dir::State::status "$W/apt/var/lib/dpkg/status";
APT::Architecture "powerpcspe";
APT::Architectures { "powerpcspe"; };
APT::Install-Recommends "false";
Debug::NoLocking "true";
CONF
export APT_CONFIG=$W/apt.conf
apt-get -q update >/dev/null
apt-get -q -y --download-only install \
  libc6-dev libx11-dev libxext-dev libxrandr-dev libxi-dev libxcursor-dev libxfixes-dev \
  libxss-dev libxrender-dev libxkbcommon-dev libgl-dev libegl-dev libgles-dev libglx-dev \
  libopengl-dev libpulse-dev libasound2-dev zlib1g-dev libpng-dev libfreetype-dev \
  libdrm-dev libgbm-dev x11proto-dev libxau-dev libxcb1-dev libxdmcp-dev 2>&1 | tail -3
PKGS="libc6-dev libx11-dev libxext-dev libxrandr-dev libxi-dev libxcursor-dev libxfixes-dev libxss-dev libxrender-dev libxkbcommon-dev libgl-dev libegl-dev libgles-dev libglx-dev libopengl-dev libpulse-dev libasound2-dev zlib1g-dev libpng-dev libfreetype-dev libdrm-dev libgbm-dev x11proto-dev libxau-dev libxcb1-dev libxdmcp-dev libxtst-dev libpcap-dev"
mkdir -p $W/apt/etc/apt/trusted.gpg.d
n=0
apt-get -qq --print-uris -y install $PKGS | sed -n "s/^'\([^']*\)'.*/\1/p" > $W/uris.txt
while read uri; do
  case "$uri" in
    file:*) deb=${uri#file:} ;;
    *) deb=$W/apt/var/cache/apt/archives/$(basename "$uri") ;;
  esac
  deb=$(python3 -c 'import sys,urllib.parse;print(urllib.parse.unquote(sys.argv[1]))' "$deb")
  [ -f "$deb" ] || { echo "missing: $deb"; continue; }
  dpkg -x "$deb" $W/sysroot; n=$((n+1))
done < $W/uris.txt
echo "unpacked $n packages into $W/sysroot"
# absolute .so symlinks (libfoo.so -> /lib/...) must point inside the sysroot
find $W/sysroot -type l -lname '/*' | while read l; do t=$(readlink "$l"); ln -sfn "$W/sysroot$t" "$l"; done
ls $W/sysroot/usr/include | wc -l; ls $W/sysroot/usr/lib/powerpc-linux-gnuspe/*.so 2>/dev/null | wc -l
