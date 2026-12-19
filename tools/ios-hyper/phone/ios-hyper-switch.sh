#!/system/bin/sh
# ios-hyper-switch.sh (2026-12-12) -- run as root on HyperOS: make the iOS boot menu's slot active, then restart.
# (the slot HyperOS does not run from: b, or a when HyperOS runs from b)
#   sh ios-hyper-switch.sh          switch and restart now
#   sh ios-hyper-switch.sh --no-reboot   switch only (the next restart shows the menu)
# Through Android's boot control service (setActiveBootSlot, as a system update switches slots). In the menu, HyperOS
# makes the bootloader return to HyperOS's slot by itself.
set -e
R=${IOS_HYPER_PHONE_ROOT:-}    # (the host test only, slot-test.sh: the phone's paths under a directory of its own)
S=android.hardware.boot.IBootControl/default
die() { echo "ios-hyper-switch: STOP: $*"; exit 1; }
[ "$(id -u)" = 0 ] || die "not root"
case $(getprop ro.boot.slot_suffix) in
	_a) M=b; N=1 ;;
	_b) M=a; N=0 ;;
	*) die "HyperOS does not say which slot it runs from" ;;
esac
[ "$(dd if=$R/dev/block/by-name/boot_$M bs=1M skip=8 count=1 2>/dev/null | head -c 8)" = IOSHBOOT ] ||
	die "boot_$M does not hold the boot menu (run ios-hyper-setup.sh first)"
service call $S 9 i32 $N > /dev/null
ACTIVE=$(service call $S 1 | sed -n 's/.*00000000 \(0000000[01]\).*/\1/p')
[ "$ACTIVE" = "0000000$N" ] || die "slot $M did not become active (getActiveBootSlot: $ACTIVE)"
echo "ios-hyper-switch: slot $M active"
[ "$1" = "--no-reboot" ] && exit 0
sync
reboot
