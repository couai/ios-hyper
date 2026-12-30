/* SPDX-License-Identifier: MIT */
/*
 * camera_sm8850_tele_ois.h: the registers HyperOS writes to start the rear telephoto's BU24631 (stabiliser and focus,
 * 7-bit I2C address 0x3c), as recorded on 2026-12-29 while it opened the telephoto. All are 16-bit addresses.
 *
 * Two things the chip needs are not here:
 *  - its firmware, which is the vendor's: tools/mk-tele-ois-fw.py makes tele_ois_fw.h from the phone's own
 *    /odm/firmware/popsicle_ofilm_s5kgn8_bu24631_tele_i_ois.* (kernel/build.sh puts an empty one where there is none);
 *  - its calibration, which is each camera's own: read out of the module's EEPROM (tele_cal_read()).
 */
#ifndef CAMERA_SM8850_TELE_OIS_H
#define CAMERA_SM8850_TELE_OIS_H

struct tele_ois_reg {
	uint16_t addr;
	uint8_t val;
};

static const struct tele_ois_reg tele_ois_power[] = {
	{ 0x7010, 0x00 },
};

static const struct tele_ois_reg tele_ois_fwinit[] = {
	{ 0x6017, 0x04 },
	{ 0x6018, 0xaa },
	{ 0x6019, 0x2a },
	{ 0xf010, 0x00 },
};

static const struct tele_ois_reg tele_ois_calib[] = {
	{ 0xf006, 0x00 },
};

static const struct tele_ois_reg tele_ois_post[] = {
	{ 0x6020, 0x04 },
	{ 0x6170, 0x00 },
	{ 0x6020, 0x01 },
	{ 0x617d, 0x01 },
	{ 0x6021, 0xeb },
	{ 0x616e, 0x36 },
	{ 0x61f6, 0x7f },
	{ 0x6121, 0x08 },
	{ 0x60aa, 0x08 },
	{ 0x617a, 0x01 },
};

static const struct tele_ois_reg tele_ois_tail[] = {
	{ 0x6023, 0x40 },
};

#endif /* CAMERA_SM8850_TELE_OIS_H */
