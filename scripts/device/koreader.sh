#!/bin/sh
# Run through the SDK runner over Oxygen's authenticated SSH connection.
set -eu
export LC_ALL=C
umask 022

fail() { echo "$*" >&2; exit 1; }
regular() { [ ! -L "$1" ] && [ -f "$1" ] && [ -s "$1" ]; }
reader=/mnt/us/koreader
upload=/mnt/us/gold/oxygen-koreader.zip
shortcut=/mnt/us/documents/KOReader.sh
icon=/mnt/us/documents/KOReader.svg

check_reader() {
    for name in koreader.sh reader.lua luajit git-rev; do
        regular "$1/$name" || fail "KOReader is missing $name."
    done
    # The desktop checks downloaded releases; check existing installations too.
    hexdump -v -n 40 -e '1/1 "%u "' "$1/luajit" | awk -v platform="$platform" '
        { for (i = 1; i <= NF; i++) b[++n] = $i }
        END { exit !(n == 40 && b[1] == 127 && b[2] == 69 && b[3] == 76 && b[4] == 70 &&
            b[5] == 1 && b[6] == 1 && b[19] == 40 && b[20] == 0 &&
            int(b[38] / 4) % 2 == (platform == "kindlehf")) }
    ' || fail 'This KOReader installation uses the wrong Kindle architecture.'
}

check_launcher() {
    if [ -e "$shortcut" ]; then
        regular "$shortcut" &&
            { grep -Fq '# Managed by Oxygen: KOReader launcher' "$shortcut" ||
              grep -Fq '# Managed by k2: KOReader launcher' "$shortcut"; } &&
            grep -Fq '/mnt/us/koreader/koreader.sh' "$shortcut" ||
            fail 'documents/KOReader.sh belongs to another launcher. Move it before retrying.'
    elif [ -e "$icon" ]; then
        fail 'documents/KOReader.svg exists without an Oxygen shortcut.'
    fi
}

publish_launcher() {
    [ ! -e "$shortcut" ] || return 0
    cat > "$temporary/KOReader.sh" <<'LAUNCHER'
#!/bin/sh
# Name: KOReader
# Author: KOReader contributors
# DontUseFBInk
# Managed by Oxygen: KOReader launcher
exec /usr/bin/env -i HOME=/var/local PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin LANG=en_US.UTF-8 DISPLAY=:0 /bin/sh /mnt/us/koreader/koreader.sh --asap
LAUNCHER
    cat > "$temporary/KOReader.svg" <<'ICON'
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 128 128"><rect width="128" height="128" fill="white"/><path d="M14 22h34l16 10 16-10h34v80H80l-16 10-16-10H14zM64 32v80" fill="none" stroke="black" stroke-width="6" stroke-linejoin="round"/></svg>
ICON
    chmod 755 "$temporary/KOReader.sh"
    mv "$temporary/KOReader.svg" "$icon"
    if ! mv "$temporary/KOReader.sh" "$shortcut"; then
        rm -f "$icon"
        fail 'Could not publish the KOReader shortcut.'
    fi
}

[ "$#" -ge 2 ] || fail 'Expected prepare, install or remove and a Kindle ABI.'
action=$1 platform=$2
if [ "$action" = status ]; then
    if regular "$reader/koreader.sh" && regular "$reader/reader.lua"; then echo installed; fi
    exit 0
fi
case "$action" in prepare|install|remove) ;; *) fail 'Unknown KOReader operation.' ;; esac
case "$platform" in kindle5|kindlepw2|kindlehf) ;; *) fail 'Unknown Kindle ABI.' ;; esac
for path in /mnt/us /mnt/us/documents /mnt/us/gold "$reader" "$shortcut" "$icon" "$upload" /mnt/us/.oxygen-koreader.lock; do
    [ ! -L "$path" ] || fail "Refusing symbolic link: $path"
done
# Oxygen runs one app operation at a time while its setup SSH session is open.
mkdir -p /mnt/us/documents /mnt/us/gold
temporary=$(mktemp -d /mnt/us/.oxygen-koreader-XXXXXX)
trap 'rm -rf "$temporary"' EXIT
trap 'exit 1' HUP INT TERM
check_launcher
if [ "$action" = remove ]; then
    if [ -e "$reader" ]; then
        [ -d "$reader" ] || fail 'The KOReader installation path is not a directory.'
        backup=/mnt/us/koreader-backup
        [ ! -e "$backup" ] && [ ! -L "$backup" ] || fail 'koreader-backup already exists. Move it before uninstalling again.'
        mv "$reader" "$backup"
    fi
    rm -f "$shortcut" "$icon"
    sync
    exit 0
fi
if [ -e "$reader" ]; then
    [ -d "$reader" ] || fail 'The KOReader installation path is not a directory.'
    check_reader "$reader"
    publish_launcher
    exit 0
fi
if [ "$action" = prepare ]; then
    [ ! -e "$upload" ] || [ -f "$upload" ] || fail 'KOReader transfer path is not a regular file.'
    rm -f "$upload"
    exit 3 # The desktop must upload the archive.
fi

[ "$#" = 5 ] || fail 'Expected release version, transfer digest and unpacked size.'
version=$3 digest=$4 unpacked=$5
regular "$upload" || fail 'The transferred KOReader archive is missing.'
case "$unpacked" in ''|*[!0-9]*) fail 'Invalid KOReader size.' ;; esac
[ "$unpacked" -ge 1 ] && [ "$unpacked" -le 536870912 ] || fail 'Invalid KOReader size.'
free_kb=$(df -k /mnt/us | awk 'END {print $(NF-2)}')
[ "$free_kb" -ge $((unpacked / 1024 + 16385)) ] || fail 'Not enough free Kindle storage to unpack KOReader.'
actual=$(openssl dgst -sha256 "$upload")
[ "${actual##* }" = "$digest" ] || fail 'The transferred KOReader archive is incomplete or damaged. Retry the transfer.'
(cd "$temporary" && unzip -q "$upload")
check_reader "$temporary/koreader"
[ "$(tr -d '\r\n' < "$temporary/koreader/git-rev")" = "$version" ] || fail 'KOReader version does not match the downloaded release.'
mv "$temporary/koreader" "$reader"
publish_launcher
rm -f "$upload"
sync
