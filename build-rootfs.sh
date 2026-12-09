#!/bin/sh
# Builds out/alpine.img, the ext3 image of our own Linux system for the Kindle:
# the Alpine armv7 minirootfs, the packages in PKGS with their dependencies,
# our overlay in src/rootfs, and the home screen and apps. Stages the
# userstore files in kindle/linux/.
set -e
cd "$(dirname "$0")"
A=downloads/alpine
S=out/rootfs-stage
IMG=out/alpine.img
SIZE="${SIZE:-1G}"
# Homebrew keeps e2fsprogs out of PATH. TZ_NAME sets the default time zone,
# which a "timezone" file on the Kindle overrides at boot.
e2() { for d in /opt/homebrew/opt/e2fsprogs/sbin /usr/local/opt/e2fsprogs/sbin /usr/sbin /sbin; do [ -x "$d/$1" ] && { echo "$d/$1"; return; }; done; echo "$1"; }
# Alpine keeps debugfs in a different directory from mke2fs.
MKE2FS=$(e2 mke2fs) DEBUGFS=$(e2 debugfs) E2FSCK=$(e2 e2fsck)
TZ_NAME="${TZ_NAME:-UTC}"
MIRROR=https://dl-cdn.alpinelinux.org/alpine/v3.24
# mupdf-tools renders PDF and EPUB pages for Books, and python3 runs the code
# Quill writes in the terminal.
PKGS="dropbear dropbear-scp dropbear-dbclient busybox-extras wpa_supplicant tzdata curl mupdf-tools python3 python3-pyc"

./build-ui.sh
./build-llm.sh >/dev/null

rm -rf "$S" "$IMG"
mkdir -p "$S"
tar -xpzf "$A"/alpine-minirootfs-3.24.2-armv7.tar.gz -C "$S"

# Unpack the packages directly so everything works on first boot. own-init
# registers them with apk from /root/pkgs the first time it runs.
mkdir -p "$S/root/pkgs"
for rp in $(python3 tools/apkdeps.py downloads/APKINDEX.main,downloads/APKINDEX.community $PKGS); do
    p=${rp#*/}
    if [ ! -f "$A/$p.apk" ]; then
        curl -sf --retry 3 -o "$A/$p.apk.part" "$MIRROR/${rp%%/*}/armv7/$p.apk"
        mv "$A/$p.apk.part" "$A/$p.apk"
    fi
    cp "$A/$p.apk" "$S/root/pkgs/"
    tar -xpzf "$A/$p.apk" -C "$S" --exclude '.SIGN*' --exclude '.PKGINFO' --exclude '.pre-*' --exclude '.post-*' --exclude '.trigger'
done

cp -R src/rootfs/. "$S/" # "dir/." copies the contents with both BSD and GNU cp
# Keep excluded optional apps out of the shipped image even if old sources
# remain in the repository.
rm -f "$S/usr/local/bin/dashboard-fetch"
mkdir -p "$S/root/.ssh" "$S/etc/dropbear" "$S/usr/share/fonts/inkwell"
# Your own SSH key (made by ./ssh.sh) and a fixed host key, so rebuilding the
# image doesn't trip SSH's host key check. Release images set NO_KEYS=1 and
# ship neither: each Kindle makes its own host key and reads authorized_keys
# from the userstore.
if [ -z "$NO_KEYS" ]; then
    [ -f keys/kindle_ed25519.pub ] && cp keys/kindle_ed25519.pub "$S/root/.ssh/authorized_keys" && chmod 600 "$S/root/.ssh/authorized_keys"
    [ -f keys/dropbear_ed25519_host_key ] && cp keys/dropbear_ed25519_host_key "$S/etc/dropbear/" && chmod 600 "$S/etc/dropbear/dropbear_ed25519_host_key"
fi
chmod 700 "$S/root" "$S/root/.ssh"
chmod 1777 "$S/tmp"
for font in fonts/Caveat-Medium.ttf fonts/Cormorant-*.ttf fonts/Inter-*.ttf fonts/JetBrainsMono-Regular.ttf; do
    cp "$font" "$S/usr/share/fonts/inkwell/"
done
for p in home splash wifi bluetooth settings notes sketch browser term books sshapp quill quill-code inkllm tap; do cp out/$p "$S/usr/local/bin/"; done
if [ ! -x downloads/bt/khp-release/kindle-hid-passthrough ] || [ ! -f downloads/bt/khp-release/dist/main.bin ]; then
    echo "Bluetooth runtime missing: run tools/get-bt.sh first" >&2
    exit 1
fi
KHP="$S/usr/local/lib/kindle-hid-passthrough"
mkdir -p "$KHP"
cp downloads/bt/khp-release/kindle-hid-passthrough "$KHP/"
cp downloads/bt/khp-release/libsyscall_wrapper.so "$KHP/"
cp -R downloads/bt/khp-release/dist "$KHP/"
cp downloads/bt/khp-release/LICENSE "$KHP/" 2>/dev/null || cp downloads/bt/khp-release/LICENSE.txt "$KHP/"
cp src/rootfs/usr/local/lib/modules/uhid.ko "$KHP/dist/kindle_hid_passthrough/modules/uhid-4.1.15-lab126-441761-rex.ko"
chmod 755 "$KHP/kindle-hid-passthrough"
cat > "$KHP/config.ini" <<'EOF'
[paths]
cache_dir = /mnt/base-us/linux/bt/cache
devices_config = /mnt/base-us/linux/bt/devices.conf

[connection]
reconnect_delay = 5
hci_reset_timeout = 10
connect_timeout = 30
transport_timeout = 30

[protocol]
type = classic

[media_remote]
enabled = false

[logging]
log_file = /mnt/base-us/linux/bt/bt-hid.log
EOF
chmod 755 "$S/usr/local/bin/bt-hid"
cp "$S/usr/share/zoneinfo/$TZ_NAME" "$S/etc/localtime"
echo "$TZ_NAME" > "$S/etc/timezone"
ln -sf /usr/local/bin/kindle "$S/usr/bin/kindle"
ln -sf /usr/local/bin/tap "$S/usr/bin/tap"
ln -sf /usr/bin/dbclient "$S/usr/bin/ssh" # Dropbear's client, under the name people type
ln -sf /bin/busybox-extras "$S/usr/sbin/udhcpd" # applet links come from an apk trigger we skip

"$MKE2FS" -q -F -t ext3 -L alpine -E root_owner=0:0 -d "$S" "$IMG" "$SIZE"

# mke2fs copies the Mac's uid and gid, so hand every file to root.
(cd "$S" && find . -mindepth 1 | sed 's|^\.||') | while IFS= read -r f; do
    printf 'sif "%s" uid 0\nsif "%s" gid 0\n' "$f" "$f"
done > out/chown.debugfs
"$DEBUGFS" -w -f out/chown.debugfs "$IMG" >/dev/null 2>&1
# 1 means e2fsck tidied something (expected after debugfs), 4 and up that the
# image is still damaged, which must not ship.
rc=0
"$E2FSCK" -fy "$IMG" >/dev/null || rc=$?
if [ $rc -ge 4 ]; then echo "e2fsck found errors it could not fix in $IMG (exit $rc)" >&2; exit 1; fi

mkdir -p kindle/linux
cp src/linux/boot.sh src/linux/ownlinux.conf kindle/linux/
ls -l "$IMG"
