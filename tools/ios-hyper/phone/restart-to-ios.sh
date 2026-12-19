#!/system/bin/sh
# restart-to-ios.sh (ios-hyper, 2026-12-12): restart from HyperOS straight into iOS, without the boot menu.
#
# Writes a one-time wish into the menu's partition (boot_b, or boot_a when HyperOS runs from slot b) at 95 MiB
# ("IOSHNEXTios" in a 4 KB block; its AVB hash
# covers only its first ~3 MB). The menu reads it, ERASES it, then starts iOS; a later restart shows the menu again.
# Then the menu's slot is made active (as the ios-hyper service does) and the phone restarts. Root (KernelSU) needed.
# Installed as /data/adb/ios-hyper/restart-to-ios.sh by ios-hyper-setup.sh.

R=${IOS_HYPER_PHONE_ROOT:-}    # (the host test only, slot-test.sh: the phone's paths under a directory of its own)
LOG=$R/data/adb/ios-hyper.log
say() { echo "$(date) restart-to-ios: $*" >> $LOG; echo "$*"; }

[ "$(id -u)" = 0 ] || { echo "needs root"; exit 1; }
case $(getprop ro.boot.slot_suffix) in
	_a) M=b; N=1 ;;
	_b) M=a; N=0 ;;
	*) say "HyperOS does not say which slot it runs from"; exit 1 ;;
esac
DEV=$R/dev/block/by-name/boot_$M
[ -e $DEV ] || { say "no boot_$M"; exit 1; }

# the image there must be ours (the IOSHBOOT bundle at 8 MiB), else there is no menu to read the wish
MAGIC=$(dd if=$DEV bs=1M skip=8 count=1 2>/dev/null | head -c 8)
[ "$MAGIC" = IOSHBOOT ] || { say "boot_$M holds no ios-hyper image: not restarting"; exit 1; }

TMP=$R/data/local/tmp/ios-hyper-next.bin
dd if=/dev/zero of=$TMP bs=4096 count=1 2>/dev/null
printf 'IOSHNEXTios' | dd of=$TMP conv=notrunc 2>/dev/null
dd if=$TMP of=$DEV bs=4096 seek=$((95 * 256)) count=1 conv=fsync 2>/dev/null
sync
BACK=$(dd if=$DEV bs=4096 skip=$((95 * 256)) count=1 2>/dev/null | head -c 11)
rm -f $TMP
[ "$BACK" = IOSHNEXTios ] || { say "the wish did not read back: not restarting"; exit 1; }

S=android.hardware.boot.IBootControl/default
service call $S 9 i32 $N > /dev/null 2>&1
SAID=$(service call $S 1 2>&1)         # (which one is active now: the same question as ios-hyper-switch.sh's)
case "$SAID" in
	*"00000000 0000000$N"*) ;;
	*) say "slot $M could not be made active ($SAID): not restarting"; exit 1 ;;
esac
say "iOS next (wish written, slot $M active): restarting"
sync
svc power reboot 2>/dev/null || reboot
