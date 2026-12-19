#!/system/bin/sh
# ios-hyper-service.sh (2026-12-12) -- installed by ios-hyper-setup.sh as /data/adb/service.d/ios-hyper.sh (KernelSU runs
# it at every HyperOS start). Once HyperOS has fully started (and marked its slot successful), it makes the menu's slot --
# the one HyperOS does not run from: b, or a when HyperOS runs from b -- active again, so the next power-on shows the menu.
# Picking HyperOS in the menu made that slot unbootable for that one start. Nothing is done if its boot partition does not
# hold the menu (the "IOSHBOOT" bundle at 8 MiB: after a HyperOS update it may hold a HyperOS, old or new) or the file
# /data/adb/ios-hyper.off exists (plain HyperOS starts until it is removed).
S=android.hardware.boot.IBootControl/default
R=${IOS_HYPER_PHONE_ROOT:-}    # (the host test only, slot-test.sh: the phone's paths under a directory of its own)
LOG=$R/data/adb/ios-hyper.log
(
	until [ "$(getprop sys.boot_completed)" = 1 ]; do sleep 5; done
	sleep 30
	[ -e $R/data/adb/ios-hyper.off ] && exit 0
	case $(getprop ro.boot.slot_suffix) in _a) M=b; N=1 ;; _b) M=a; N=0 ;; *) exit 0 ;; esac
	[ "$(dd if=$R/dev/block/by-name/boot_$M bs=1M skip=8 count=1 2>/dev/null | head -c 8)" = IOSHBOOT ] || exit 0
	service call $S 9 i32 $N > /dev/null
	echo "$(date) active slot set to $M: $(service call $S 1)" > $LOG
) &
