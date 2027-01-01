/* SPDX-License-Identifier: MIT */
/* SM8750 (NX789J) USB30/eUSB2/QMP PHY, GCC, TCSR and RPMh VRM wake helper. */
#ifndef QCOM_SM8750_PHY_H
#define QCOM_SM8750_PHY_H

#include <stdint.h>

#define QUD_SM8750_GCC_BASE         0x00100000ULL
#define QUD_SM8750_GCC_BYTES        0x00060000u
#define QUD_SM8750_EUD_BASE         0x088e1000ULL
#define QUD_SM8750_EUD_BYTES        0x00002000u
#define QUD_SM8750_HS_PHY_BASE      0x088e3000ULL
#define QUD_SM8750_HS_PHY_BYTES     0x00001000u
#define QUD_SM8750_SS_PHY_BASE      0x088e8000ULL
#define QUD_SM8750_SS_PHY_BYTES     0x00003000u
#define QUD_SM8750_DWC3_BASE        0x0a600000ULL
#define QUD_SM8750_QSCRATCH_BASE    0x0a6f8800ULL
#define QUD_SM8750_QSCRATCH_BYTES   0x00001000u
#define QUD_SM8750_TLMM_GPIO61_BASE 0x0f13d000ULL
#define QUD_SM8750_TLMM_GPIO61_BYTES 0x00001000u
#define QUD_SM8750_TCSR_CC_BASE     0x0f200000ULL
#define QUD_SM8750_TCSR_CC_BYTES    0x00008000u
#define QUD_SM8750_RSC_DRV2_BASE    0x16520000ULL
#define QUD_SM8750_RSC_DRV2_BYTES   0x00010000u
#define QUD_SM8750_CMD_DB_BASE      0x81c60000ULL
#define QUD_SM8750_CMD_DB_BYTES     0x00020000u

/* SM8850/canoe TCSRCC USB reference-clock gate (separate from the SM8750 TCSR block). */
#define QUD_SM8850_TCSRCC_BASE      0x01fd5044ULL
#define QUD_SM8850_TCSRCC_MMIO_PHYS 0x01fd5000ULL
#define QUD_SM8850_TCSRCC_MMIO_BYTES 0x00001000u
#define QUD_SM8850_TCSRCC_USB2_CLKREF_OFF 0x18u
#define QUD_SM8850_TCSRCC_USB3_CLKREF_OFF 0x08u

/* SM8850/canoe RPMh: apps_rsc DRV2 (0x18920000) and the command database. */
#define QUD_SM8850_RSC_DRV2_BASE     0x18920000ULL
#define QUD_SM8850_RSC_DRV2_BYTES    0x00010000u
#define QUD_SM8850_CMD_DB_BASE       0x81c60000ULL
#define QUD_SM8850_CMD_DB_BYTES      0x00020000u

/* SM8850 TLMM GPIO60 (the USB3 port-select/torien pin). */
#define QUD_SM8850_TLMM_GPIO60_BASE  0x0f13c000ULL
#define QUD_SM8850_TLMM_GPIO60_BYTES 0x00001000u

typedef struct {
    int  (*read32)(void *cookie, uint64_t address, uint32_t *value);
    int  (*write32)(void *cookie, uint64_t address, uint32_t value);
    void *cookie;
    void (*delay_us)(void *cookie, uint32_t usec);
} QCOM_SM8750_PHY_PLATFORM;

typedef enum {
    QSM8750_PHY_OK = 0,
    QSM8750_PHY_ERR_ARG = 1,
    QSM8750_PHY_ERR_NOT_HALTED = 2,
    QSM8750_PHY_ERR_CMD_DB = 3,
    QSM8750_PHY_ERR_RPMH = 4,
    QSM8750_PHY_ERR_GDSC = 5,
    QSM8750_PHY_ERR_CLOCK = 6,
    QSM8750_PHY_ERR_QMP_TIMEOUT = 7,
    QSM8750_PHY_ERR_IO = 8
} QCOM_SM8750_PHY_RESULT;

typedef struct {
    uint32_t stage;
    int32_t  suberror;
    uint32_t last_readback;
    uint32_t init_gusb2;
    uint32_t init_pipe;
    uint32_t init_hs_por;
    uint32_t init_ss_pcs;
    uint32_t init_pipe_cbcr;
    uint32_t final_ss_pcs;
    uint32_t final_pipe_cbcr;
    uint32_t lane_reverse;
    uint32_t typec_ctrl;
    uint32_t phy_mode_ctrl;
    uint32_t vdda_phy_addr;
    uint32_t vdda_pll_addr;
    uint32_t init_gcc_aux;
    uint32_t init_gcc_com_aux;
    uint32_t pipe_cbcr_after_enable;
    uint32_t rsc_id;
    uint32_t gpio60_cfg;
    uint32_t gpio60_io;
    uint32_t pll_ready_status;
    uint32_t pll_cmn_status;
    uint32_t pipe_mux;
} QCOM_SM8750_PHY_DIAG;

/**
 * Power on SM8750 USB PHY VRM rails, GCC/TCSR clocks and resets, initialize the
 * M31 eUSB2 HS PHY and QMP USB3/DP combo PHY, and clear controller PHY suspend
 * bits while DWC3 is halted.
 */
QCOM_SM8750_PHY_RESULT QcomSm8750UsbPhyWake(const QCOM_SM8750_PHY_PLATFORM *platform,
                                            QCOM_SM8750_PHY_DIAG *diag);

/* SM8850/canoe: wake only the QMP USB3 PHY. The eUSB2 HS PHY and its rails are inherited. */
QCOM_SM8750_PHY_RESULT QcomSm8850UsbSsPhyInit(const QCOM_SM8750_PHY_PLATFORM *platform,
                                            QCOM_SM8750_PHY_DIAG *diag);

/**
 * Return 1 when QcomSm8750UsbPhyWake() completed with both QMP SuperSpeed PCS
 * and GCC PIPE clock locked (safe for opt-in USB 3.x SuperSpeed), or 0 when
 * the caller must remain on USB 2.0 High-Speed fallback.
 */
int QcomSm8750UsbSsReady(const QCOM_SM8750_PHY_DIAG *diag);

#endif /* QCOM_SM8750_PHY_H */
