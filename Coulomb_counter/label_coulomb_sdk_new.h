/**
 * @file label_coulomb_sdk.h
 * @brief Solution A — Independent Boost DCDC Coulomb Counter wrapper using
 *        Silicon Labs SDK Layer 3 API (sl_coulomb_counter.h) for EFR32BG27C320F768.
 *
 * Completely independent of Solution B (label_coulomb.h/.c). Built strictly on
 * top of Simplicity SDK L3 (sl_coulomb_counter_*):
 *   - Non-blocking SDK calibration stepping in label_coulomb_sdk_process()
 *   - Bounded wait timeout and safe start() fallback on calibration error
 *   - Fixed-VBAT Boost Q_DVDD -> Q_batt conversion (VBAT 1.5 V -> DVDD 1.8 V, eta=91%)
 *   - 64-bit nano-Coulomb accumulation with proactive-only NVM3 saves
 *     (NVM3 is written ONLY when caller calls label_coulomb_sdk_sample(true)
 *      or LABEL_COULOMB_SDK_CTRL_RESET_BATTERY)
 *
 * All public functions are main-context only.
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
#define LABEL_COULOMB_SDK_DEFAULT_EFF_PERMILLE   910U

/** Configuration passed to label_coulomb_sdk_init() (NULL selects Boost defaults). */
typedef struct {
  uint32_t battery_capacity_uah; /**< Nominal battery capacity in uAh (default 400000). */
  uint16_t vbat_mv;              /**< Fixed nominal Boost VBAT voltage in mV (700..2000). */
  uint16_t dvdd_mv;              /**< Regulated Boost DVDD voltage in mV (default 1800). */
  uint16_t efficiency_permille;  /**< Boost DC-DC efficiency in permille (default 910). */
} label_coulomb_sdk_config_t;

#define LABEL_COULOMB_SDK_CONFIG_BOOST_DEFAULT { \
    LABEL_COULOMB_SDK_DEFAULT_CAPACITY_UAH,      \
    LABEL_COULOMB_SDK_DEFAULT_VBAT_MV,           \
    LABEL_COULOMB_SDK_DEFAULT_DVDD_MV,           \
    LABEL_COULOMB_SDK_DEFAULT_EFF_PERMILLE       \
}

/** Runtime control commands for label_coulomb_sdk_control(). */
typedef enum {
  LABEL_COULOMB_SDK_CTRL_RESET_BATTERY = 0 /**< Reset lifetime charge to full capacity and persist. */
} label_coulomb_sdk_ctrl_cmd_t;

/** Read-only diagnostic and telemetry snapshot (SDK L3 Boost wrapper). */
typedef struct {
  bool     initialized;
  bool     running;
  bool     cal_valid;
  bool     cal_in_progress;
  uint16_t vbat_mv;             /**< Configured nominal Boost VBAT voltage (mV). */
  uint32_t cal_count;           /**< Completed SDK calibration cycles. */
  uint32_t cal_error_count;     /**< Failed or timed-out SDK calibration cycles. */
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
 * sl_coulomb_counter_calibrate_wait(), enforces wait timeout, and services
 * counter-full interrupts (banking to RAM only; NVM3 is saved proactively).
 */
void label_coulomb_sdk_process(void);

/**
 * @brief Bank current counts to RAM, stop counting, and start a fresh non-blocking
 *        SDK L3 calibration cycle across all configured DCDC outputs.
 *
 * @retval SL_STATUS_OK              Calibration started.
 * @retval SL_STATUS_NOT_INITIALIZED Not initialized.
 * @retval SL_STATUS_BUSY            Calibration already in progress.
 */
sl_status_t label_coulomb_sdk_request_calibration(void);

/**
 * @brief Call sl_coulomb_counter_read(), accumulate incremental DVDD and Boost
 *        battery-side charge into 64-bit nC totals, and proactively persist to
 *        NVM3 ONLY when force_nvm_flush is true.
 *
 * @param[in] force_nvm_flush true: save updated battery totals to NVM3;
 *                            false: accumulate into RAM only (zero Flash writes).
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
 * @brief Execute a runtime control command (reset battery totals and persist).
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
