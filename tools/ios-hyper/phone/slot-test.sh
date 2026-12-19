#!/bin/bash
# tools/ios-hyper/phone/slot-test.sh: the scripts that run on the phone (setup, switch, service, restart-to-ios), as they
# are, on a pretend phone whose partitions are files in a temporary folder: once with HyperOS in slot a, once in slot b with
# an empty slot a (GitHub issue 14). After each: what is in the menu's slot, that HyperOS's slot was not touched, which
# slot was made active, and the refusals. No phone needed; nothing is written anywhere else.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
bad=0
export T IOS_HYPER_PHONE_ROOT=$T/phone
BN=$T/phone/dev/block/by-name
COPIED="imagefv modem modemfirmware dsp bluetooth pdp_cdb vendor_boot init_boot dtbo recovery vbmeta"
CORE="xbl abl tz hyp uefi aop devcfg"

mkdir "$T/bin"
stub() { printf '#!/bin/sh\n%s\n' "$2" > "$T/bin/$1"; chmod +x "$T/bin/$1"; }
stub id 'echo 0'
stub sleep ''
stub svc 'echo "svc $*" >> "$T/log"'
stub reboot 'echo "reboot" >> "$T/log"'
stub blockdev 'stat -c %s "$2"'
# shellcheck disable=SC2016
stub getprop '. "$T/props"; case $1 in ro.product.device) echo popsicle ;; ro.boot.slot_suffix) echo "$slot" ;; sys.boot_completed) echo 1 ;; esac'
# (the boot control service: transaction 9 makes a slot active, 1 says which is)
# shellcheck disable=SC2016
stub service 'case $3 in 9) echo "$5" > "$T/active"; echo "Result: Parcel(00000000    '"'....'"')" ;; 1) echo "Result: Parcel(00000000 0000000$(cat "$T/active")   '"'........'"')" ;; esac'
PATH=$T/bin:$PATH

# an image as ios-hyper-build.sh's: "ANDROID!", the packed kernel with the loader's partition names at 4 KB, the bundle at 8 MB
image() { # FILE NAMES
	{ printf 'ANDROID!'; head -c 4088 /dev/zero; { head -c 5000 /dev/urandom; printf 'autoboot\0%s\0' "$2"; } | gzip -c; } > "$1"
	printf 'IOSHBOOT' | dd of="$1" bs=1M seek=8 conv=notrunc 2> /dev/null
	head -c 300000 /dev/urandom >> "$1"
	truncate -s 96M "$1"
}
image "$T/new.img" boot_b,boot_a
image "$T/old.img" boot_b

phone() { # HYPEROS MENU
	H=$1 M=$2
	rm -rf "$T/phone"; mkdir -p "$BN" "$T/phone/data/local/tmp" "$T/phone/data/adb/service.d"
	echo "slot=_$H" > "$T/props"; echo $([ "$H" = a ] && echo 0 || echo 1) > "$T/active"; : > "$T/log"
	for p in $CORE; do head -c 9000 /dev/urandom > "$BN/${p}_a"; cp "$BN/${p}_a" "$BN/${p}_b"; done
	for p in $COPIED; do head -c 70000 /dev/urandom > "$BN/${p}_$H"; head -c 70000 /dev/zero > "$BN/${p}_$M"; done
	{ printf 'ANDROID!'; head -c 9000000 /dev/urandom; } > "$BN/boot_$H"; truncate -s 96M "$BN/boot_$H" "$BN/boot_$M"
	sums > "$T/before"
}
# HyperOS's slot, whole
sums() { (cd "$BN" && sha256sum ./*_"$H"); }
ok() { echo "ok   $*"; }
fail() { echo "FAIL $*"; sed 's/^/     /' "$T/said"; bad=1; }
check() { local name=$1; shift; if "$@"; then ok "$name"; else fail "$name"; fi; }
run() { sh "$HERE/$1" "${@:2}" > "$T/said" 2>&1; }
refused() { # NAME WORDS SCRIPT...
	local name=$1 words=$2 sum; shift 2
	sum=$(cat "$BN"/* | sha256sum)
	if ! run "$@" && grep -q "$words" "$T/said" && [ "$sum" = "$(cat "$BN"/* | sha256sum)" ]; then ok "$name"; else fail "$name"; fi
}
untouched() { [ "$(sums)" = "$(cat "$T/before")" ]; }
copied() { local p; for p in $COPIED; do cmp -s "$BN/${p}_a" "$BN/${p}_b" || return 1; done; }
active() { [ "$(cat "$T/active")" = "$([ "$1" = a ] && echo 0 || echo 1)" ]; }
service_ran() { # the service works in the background: its log line, or a moment without one
	sh "$HERE/ios-hyper-service.sh" > "$T/said" 2>&1
	for _ in $(seq 40); do [ ! -s "$T/phone/data/adb/ios-hyper.log" ] || return 0; /bin/sleep 0.05; done
	return 1
}

for way in "a b" "b a"; do
	# shellcheck disable=SC2086
	phone $way
	echo "--- HyperOS in slot $H, slot $M empty"
	refused "switch before the setup" "does not hold the boot menu" ios-hyper-switch.sh --no-reboot
	check "the service does nothing without a menu" eval '! service_ran && active $H'
	run ios-hyper-setup.sh --check "$T/new.img"; check "--check passes" [ $? = 0 ]
	check "--check wrote nothing" eval 'untouched && [ "$(head -c 8 "$BN/boot_$M" | tr -d "\0")" = "" ]'
	run ios-hyper-setup.sh "$T/new.img" "$(sha256sum "$T/new.img" | cut -c1-64)"; check "the setup" [ $? = 0 ]
	check "the menu is in boot_$M" cmp -s "$T/new.img" "$BN/boot_$M"
	check "slot $M has HyperOS's firmware" copied
	check "HyperOS's slot is as it was" untouched
	check "still HyperOS's slot that starts" active "$H"
	check "slot $M's backup is the empty one" eval '[ "$(stat -c %s "$T/phone/data/local/tmp/ios-hyper-backup/modem_$M.img")" = 70000 ] && [ "$(tr -d "\0" < "$T/phone/data/local/tmp/ios-hyper-backup/modem_$M.img" | wc -c)" = 0 ]'
	run ios-hyper-switch.sh --no-reboot; check "switch: slot $M starts" eval '[ $? = 0 ] && active $M'
	echo $([ "$H" = a ] && echo 0 || echo 1) > "$T/active"
	check "the service makes the menu's slot active again" eval 'service_ran && active $M'
	echo $([ "$H" = a ] && echo 0 || echo 1) > "$T/active"; rm "$T/phone/data/adb/ios-hyper.log"
	run restart-to-ios.sh
	check "restart-to-ios: the wish in boot_$M, slot $M starts, a restart" eval \
		'[ "$(dd if="$BN/boot_$M" bs=1M skip=95 count=1 2> /dev/null | head -c 11)" = IOSHNEXTios ] && active $M && grep -q reboot "$T/log"'
	check "HyperOS's slot is still as it was" untouched
	# a HyperOS update puts a HyperOS where the menu was: the service leaves the slots alone
	cp "$BN/boot_$H" "$BN/boot_$M"; rm -f "$T/phone/data/adb/ios-hyper.log"
	echo $([ "$H" = a ] && echo 0 || echo 1) > "$T/active"
	check "the service leaves another HyperOS alone" eval '! service_ran && active $H'
	head -c 9000 /dev/urandom > "$BN/tz_$M"
	refused "other core firmware in slot $M" "slot $M's tz differs from slot $H's" ios-hyper-setup.sh "$T/new.img"
	cp "$BN/tz_$H" "$BN/tz_$M"; cp "$T/new.img" "$BN/boot_$H"
	refused "the menu in HyperOS's own slot" "holds the boot menu" ios-hyper-setup.sh "$T/new.img"
done
phone b a; refused "an old build into slot a" "only works in slot b" ios-hyper-setup.sh "$T/old.img"
phone a b; run ios-hyper-setup.sh "$T/old.img"; check "an old build into slot b, as before" eval '[ $? = 0 ] && cmp -s "$T/old.img" "$BN/boot_b"'
echo "slot=" > "$T/props"; refused "no slot said" "does not say which slot" ios-hyper-setup.sh "$T/new.img"
[ $bad = 0 ] && echo "slot-test.sh: all good"
exit $bad
