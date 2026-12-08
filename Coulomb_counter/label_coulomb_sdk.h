/**
 * @file label_coulomb_sdk.h
 * @brief Solution A — Independent Boost DCDC Coulomb Counter wrapper using
 *        Silicon Labs SDK Layer 3 API (sl_coulomb_counter.h) for EFR32BG27C320F768.
 *
 * Completely independent of Solution B (label_coulomb.h/.c). Built strictly on
 * top of Simplicity SDK L3 (sl_coulomb_counter_*):
 *   - Non-blocking SDK calibration stepping in label_coulomb_sdk_process()
 *   - Boost Q_DVDD -> Q_batt conversion (VBAT 0.8-1.7 V -> DVDD 1.8 V, eta=91%)
 *   - Golden-order abrupt VBAT handling (read -> stop -> recalibrate -> start)
 *   - 64-bit nano-Coulomb accumulation & wear-safe NVM3 persistence via label_nvm
 *
 * Note: Because this wrapper delegates to SiSDK 2025.12.2 L3 driver
 * (sl_coulomb_counter.c / sl_coulomb_counter_hal_dcdc.c), it inherits the L3
 * driver's silicon behavior (stop() required before recalibration, EMxOF
 * counter-full interrupt, and no Non-POR residual recovery). Compare against
 * Solution B (label_coulomb) on your Boost bench to observe the differences.
 *
 * External supply sensing is decoupled; push updates via
 * label_coulomb_sdk_update_vbat_mv(). All public functions are main-context only.
 */
#ifndef LABEL_COULOMB_SDK_H
#define LABEL_COULOMB_SDK_H

#include <stdbool.h>
#include <stdint.h>
#include "sl_status.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Default Boost 1.5 V / 400 mAh battery parameters (Datasheet Table 4.4). */
#define LABEL_COULOMB_SDK_DEFAULT_CAPACITY_UAH   400000UL
#define LABEL_COULOMB_SDK_DEFAULT_VBAT_MV        1500U
#define LABEL_COULOMB_SDK_DEFAULT_DVDD_MV        1800U
#define LABEL_COULOMB_SDK_DEFAULT_VBAT_DELTA_MV  40U
#define LABEL_COULOMB_SDK_DEFAULT_EFF_PERMILLE   910U
#define LABEL_COULOMB_SDK_DEFAULT_NVM_DELTA_UAH  1000UL /* 1.0 mAh = 3.6 C */

/** Configuration passed to label_coulomb_sdk_init() (NULL selects Boost defaults). */
typedef struct {
  uint32_t battery_capacity_uah; /**< Nominal battery capacity in uAh (default 400000). */
  uint32_t nvm_save_delta_uah;   /**< Unsaved battery delta (uAh) to trigger NVM3 write. */
  uint16_t initial_vbat_mv;      /**< Initial Boost VBAT voltage in mV (700..2000). */
  uint16_t dvdd_mv;              /**< Regulated Boost DVDD voltage in mV (default 1800). */
  uint16_t vbat_recal_delta_mv;  /**< |delta VBAT| threshold (mV) for auto-recalibration. */
  uint16_t efficiency_permille;  /**< Boost DC-DC efficiency in permille (default 910). */
  bool     auto_recalibrate;     /**< true: read -> stop -> recalibrate on VBAT delta. */
} label_coulomb_sdk_config_t;

#define LABEL_COULOMB_SDK_CONFIG_BOOST_DEFAULT { \
    LABEL_COULOMB_SDK_DEFAULT_CAPACITY_UAH,      \
    LABEL_COULOMB_SDK_DEFAULT_NVM_DELTA_UAH,     \
    LABEL_COULOMB_SDK_DEFAULT_VBAT_MV,           \
    LABEL_COULOMB_SDK_DEFAULT_DVDD_MV,           \
    LABEL_COULOMB_SDK_DEFAULT_VBAT_DELTA_MV,     \
    LABEL_COULOMB_SDK_DEFAULT_EFF_PERMILLE,      \
    true                                         \
}

/** Runtime control commands for label_coulomb_sdk_control(). */
typedef enum {
  LABEL_COULOMB_SDK_CTRL_RESET_BATTERY = 0, /**< Reset lifetime charge to full capacity. */
  LABEL_COULOMB_SDK_CTRL_AUTO_RECAL_ON,     /**< Enable automatic VBAT-delta recalibration. */
  LABEL_COULOMB_SDK_CTRL_AUTO_RECAL_OFF     /**< Disable automatic recalibration (stale demo). */
} label_coulomb_sdk_ctrl_cmd_t;

/** Read-only diagnostic and telemetry snapshot (SDK L3 Boost wrapper). */
typedef struct {
  bool     initialized;
  bool     running;
  bool     cal_valid;
  bool     cal_in_progress;
  bool     auto_recalibrate;
  uint16_t vbat_mv;             /**< Current reported Boost VBAT voltage (mV). */
  uint16_t cal_vbat_mv;         /**< VBAT at last completed SDK calibration (mV). */
  uint32_t cal_count;           /**< Completed SDK calibration cycles. */
  uint32_t cal_error_count;     /**< Failed SDK calibration cycles. */
  uint32_t nvm_write_count;     /**< NVM3 writes performed since boot. */
  uint64_t total_dvdd_nc;       /**< Lifetime metered DVDD charge (nC). */
  uint64_t total_batt_nc;       /**< Lifetime converted battery charge (nC). */
  uint64_t sdk_em0_dvdd_nc;     /**< SDK EM0/1 session charge since boot (nC). */
  uint64_t sdk_em2_dvdd_nc;     /**< SDK EM2/3 session charge since boot (nC). */
  uint32_t remaining_uah;       /**< Remaining battery capacity estimate (uAh). */
  uint16_t soc_permille;        /**< Remaining SoC in permille (0..1000 = 0.0%..100.0%). */
} label_coulomb_sdk_status_t;

/**
 * @brief Initialize Silicon Labs SDK L3 sl_coulomb_counter driver, load persisted
 *        NVM3 battery totals, and start non-blocking initial calibration.
 *
 * Call once in app_init() AFTER label_power_manager_init() and label_nvm_init().
 * Do NOT initialize both label_coulomb and label_coulomb_sdk simultaneously on
 * the same DCDC hardware.
 *
 * @param[in] config Optional Boost configuration; NULL selects defaults.
 * @retval SL_STATUS_OK                  Initialized and calibration started.
 * @retval SL_STATUS_ALREADY_INITIALIZED Already initialized.
 * @retval SL_STATUS_INVALID_PARAMETER   Invalid bounds in config.
 */
sl_status_t label_coulomb_sdk_init(const label_coulomb_sdk_config_t *config);

/**
 * @brief Non-blocking service tick for app_process_action().
 *
 * Steps sl_coulomb_counter_calibrate() without calling blocking
 * sl_coulomb_counter_calibrate_wait(), and services counter-full interrupts.
 */
void label_coulomb_sdk_process(void);

/**
 * @brief Notify the SDK L3 module of a new external Boost VBAT voltage (mV).
 *
 * When auto_recalibrate is enabled and |vbat_mv - cal_vbat_mv| >= delta:
 *   1. Calls sl_coulomb_counter_read() to bank old pulses at OLD VBAT.
 *   2. Calls sl_coulomb_counter_stop().
 *   3. Updates vbat_mv and starts non-blocking SDK recalibration.
 *
 * @param[in] vbat_mv Boost VBAT voltage in millivolts (700..2000).
 * @retval SL_STATUS_OK                Updated.
 * @retval SL_STATUS_NOT_INITIALIZED   Not initialized.
 * @retval SL_STATUS_INVALID_PARAMETER Voltage out of Boost range.
 */
sl_status_t label_coulomb_sdk_update_vbat_mv(uint16_t vbat_mv);

/**
 * @brief Bank current counts, stop counting, and start a fresh non-blocking
 *        SDK L3 calibration cycle across all configured DCDC outputs.
 *
 * @retval SL_STATUS_OK              Calibration started.
 * @retval SL_STATUS_NOT_INITIALIZED Not initialized.
 * @retval SL_STATUS_BUSY            Calibration already in progress.
 */
sl_status_t label_coulomb_sdk_request_calibration(void);

/**
 * @brief Call sl_coulomb_counter_read(), accumulate incremental DVDD and Boost
 *        battery-side charge into 64-bit nC totals, and persist to NVM3 on
 *        force_nvm_flush or >= nvm_save_delta_uah.
 *
 * @param[in] force_nvm_flush Force an immediate NVM3 write.
 * @retval SL_STATUS_OK              Sampled and accumulated.
 * @retval SL_STATUS_NOT_INITIALIZED Not initialized.
 * @retval SL_STATUS_NOT_READY       Calibration not complete or currently active.
 */
sl_status_t label_coulomb_sdk_sample(bool force_nvm_flush);

/**
 * @brief Obtain a diagnostic and charge snapshot from the SDK L3 wrapper.
 *
 * @param[out] out_status Destination snapshot struct.
 * @retval SL_STATUS_OK              Snapshot populated.
 * @retval SL_STATUS_NULL_POINTER    out_status is NULL.
 * @retval SL_STATUS_NOT_INITIALIZED Not initialized.
 */
sl_status_t label_coulomb_sdk_get_status(label_coulomb_sdk_status_t *out_status);

/**
 * @brief Execute a runtime control command (reset battery or toggle auto-recal).
 *
 * @param[in] cmd Control command selector.
 * @retval SL_STATUS_OK                Command applied.
 * @retval SL_STATUS_NOT_INITIALIZED   Not initialized.
 * @retval SL_STATUS_INVALID_PARAMETER Invalid command.
 */
sl_status_t label_coulomb_sdk_control(label_coulomb_sdk_ctrl_cmd_t cmd);

#ifdef __cplusplus
}
#endif

#endif /* LABEL_COULOMB_SDK_H */
