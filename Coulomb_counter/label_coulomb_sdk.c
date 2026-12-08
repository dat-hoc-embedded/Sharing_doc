/**
 * @file label_coulomb_sdk.c
 * @brief Solution A — Independent Boost DCDC Coulomb Counter built on Silicon
 *        Labs SDK Layer 3 API (sl_coulomb_counter.h) for EFR32BG27C320F768.
 *
 * Zero shared state or code dependencies with Solution B (label_coulomb.c).
 */
#include "label_coulomb_sdk.h"

#include <stddef.h>
#include <string.h>

#include "app.h"
#include "app_config.h"
#include "label_nvm.h"
#include "power_manager.h"
#include "sl_core.h"

#if defined(LABEL_COULOMB_SDK_HOST_TEST)
#include "sl_coulomb_counter_stub.h"
#else
#include "em_device.h"
#include "sl_coulomb_counter.h"
#endif

/* -------------------------------------------------------------------------- */
/* Constants (Boost EFR32BG27C320F768)                                        */
/* -------------------------------------------------------------------------- */

#define SDK_CC_NC_PER_UAH          3600000ULL /* 1 uAh = 3.6 mC = 3,600,000 nC */
#define SDK_CC_BOOST_VBAT_MIN_MV   700U
#define SDK_CC_BOOST_VBAT_MAX_MV   2000U
#define SDK_CC_DVDD_MIN_MV         1600U
#define SDK_CC_DVDD_MAX_MV         2000U
#define SDK_CC_EFF_MIN_PERMILLE    500U
#define SDK_CC_EFF_MAX_PERMILLE    1000U

/* -------------------------------------------------------------------------- */
/* Non-blocking SDK L3 calibration wrapper FSM                                */
/* -------------------------------------------------------------------------- */

typedef enum {
  SDK_CAL_IDLE = 0,
  SDK_CAL_STEP_READY,     /* Call sl_coulomb_counter_calibrate() immediately */
  SDK_CAL_WAIT_DONE_FLAG  /* Poll SL_COULOMB_COUNTER_INT_CALIBRATION_DONE    */
} sdk_cal_state_t;

/* -------------------------------------------------------------------------- */
/* Module-private state (single static context, zero dynamic allocation)      */
/* -------------------------------------------------------------------------- */

static struct {
  bool                       initialized;
  bool                       running;
  bool                       cal_valid;
  bool                       em1_held;
  volatile bool              irq_full_pending;

  label_coulomb_sdk_config_t cfg;
  sdk_cal_state_t            cal_state;

  uint16_t                   vbat_mv;
  uint16_t                   cal_vbat_mv;

  /* Incremental tracking over SDK L3 cumulative float charge (Coulombs) */
  float                      last_sdk_total_c;
  uint64_t                   total_dvdd_nc;
  uint64_t                   total_batt_nc;
  uint64_t                   last_saved_batt_nc;
  uint8_t                    active_profile;

  /* Diagnostics */
  uint32_t                   cal_count;
  uint32_t                   cal_error_count;
  uint32_t                   nvm_write_count;
} s_sdk_ctx;

/* -------------------------------------------------------------------------- */
/* Optional IRQ handler (only compiled when Solution A is the active backend) */
/* -------------------------------------------------------------------------- */

#if defined(LABEL_COULOMB_SDK_HOST_TEST)

void label_coulomb_sdk_host_trigger_full_irq(void)
{
  s_sdk_ctx.irq_full_pending = true;
}

void label_coulomb_sdk_host_reset_for_test(void)
{
  memset(&s_sdk_ctx, 0, sizeof(s_sdk_ctx));
}

#elif defined(LABEL_COULOMB_USE_SDK_L3) && (LABEL_COULOMB_USE_SDK_L3 == 1)

void DCDC_IRQHandler(void)
{
  bool is_set = false;
  if ((sl_coulomb_counter_int_is_set(SL_COULOMB_COUNTER_INT_COUNTER_FULL, &is_set)
       == SL_STATUS_OK)
      && is_set) {
    (void)sl_coulomb_counter_int_clear(SL_COULOMB_COUNTER_INT_COUNTER_FULL);
    s_sdk_ctx.irq_full_pending = true;
    app_proceed();
  }
}

#endif

/* -------------------------------------------------------------------------- */
/* Static helpers                                                             */
/* -------------------------------------------------------------------------- */

static bool valid_boost_vbat(uint16_t vbat_mv)
{
  return (vbat_mv >= SDK_CC_BOOST_VBAT_MIN_MV) && (vbat_mv <= SDK_CC_BOOST_VBAT_MAX_MV);
}

static bool valid_config(const label_coulomb_sdk_config_t *cfg)
{
  if (cfg == NULL) {
    return false;
  }
  if ((cfg->battery_capacity_uah == 0UL) || (cfg->nvm_save_delta_uah == 0UL)) {
    return false;
  }
  if (!valid_boost_vbat(cfg->initial_vbat_mv)) {
    return false;
  }
  if ((cfg->dvdd_mv < SDK_CC_DVDD_MIN_MV) || (cfg->dvdd_mv > SDK_CC_DVDD_MAX_MV)) {
    return false;
  }
  if ((cfg->efficiency_permille < SDK_CC_EFF_MIN_PERMILLE)
      || (cfg->efficiency_permille > SDK_CC_EFF_MAX_PERMILLE)) {
    return false;
  }
  return true;
}

static uint16_t abs_diff_u16(uint16_t a, uint16_t b)
{
  return (a >= b) ? (uint16_t)(a - b) : (uint16_t)(b - a);
}

static uint64_t dvdd_nc_to_batt_nc(uint64_t dvdd_nc,
                                   uint16_t vbat_mv,
                                   uint16_t dvdd_mv,
                                   uint16_t eff_permille)
{
  if ((dvdd_nc == 0ULL) || (vbat_mv == 0U) || (eff_permille == 0U)) {
    return 0ULL;
  }
  uint64_t den = (uint64_t)vbat_mv * (uint64_t)eff_permille;
  if (dvdd_nc <= 1000000000000ULL) {
    uint64_t num = dvdd_nc * (uint64_t)dvdd_mv * 1000ULL;
    return (num + (den / 2ULL)) / den;
  }
  double batt_d = ((double)dvdd_nc * (double)dvdd_mv * 1000.0) / (double)den;
  return (uint64_t)(batt_d + 0.5);
}

static uint32_t calc_remaining_uah(uint64_t total_batt_nc, uint32_t capacity_uah)
{
  uint64_t used_uah = (total_batt_nc + (SDK_CC_NC_PER_UAH / 2ULL)) / SDK_CC_NC_PER_UAH;
  if (used_uah >= (uint64_t)capacity_uah) {
    return 0UL;
  }
  return capacity_uah - (uint32_t)used_uah;
}

static uint16_t calc_soc_permille(uint32_t remaining_uah, uint32_t capacity_uah)
{
  if (capacity_uah == 0UL) {
    return 0U;
  }
  uint64_t pm = ((uint64_t)remaining_uah * 1000ULL) / (uint64_t)capacity_uah;
  return (pm > 1000ULL) ? 1000U : (uint16_t)pm;
}

static void release_em1_if_held(void)
{
  if (s_sdk_ctx.em1_held) {
    (void)label_power_manager_release_em1();
    s_sdk_ctx.em1_held = false;
  }
}

static void persist_battery_state(bool force_write)
{
  uint64_t delta_nc = (s_sdk_ctx.total_batt_nc >= s_sdk_ctx.last_saved_batt_nc)
                        ? (s_sdk_ctx.total_batt_nc - s_sdk_ctx.last_saved_batt_nc)
                        : 0ULL;
  uint64_t thr_nc = (uint64_t)s_sdk_ctx.cfg.nvm_save_delta_uah * SDK_CC_NC_PER_UAH;

  if (!force_write && (delta_nc < thr_nc)) {
    return;
  }

  uint32_t rem_uah = calc_remaining_uah(s_sdk_ctx.total_batt_nc,
                                        s_sdk_ctx.cfg.battery_capacity_uah);

  label_battery_state_t state;
  memset(&state, 0, sizeof(state));
  state.total_dvdd_nc = s_sdk_ctx.total_dvdd_nc;
  state.total_batt_nc = s_sdk_ctx.total_batt_nc;
  state.coulomb_estimate_uah = rem_uah;
  state.selected_remaining_uah = rem_uah;
  state.last_vbat_mv = s_sdk_ctx.vbat_mv;
  state.active_profile = s_sdk_ctx.active_profile;
  state.cal_valid = s_sdk_ctx.cal_valid ? 1U : 0U;

  bool written = false;
  if (label_nvm_save_state(LABEL_NVM_STATE_BATTERY, &state, sizeof(state), &written)
      == SL_STATUS_OK) {
    s_sdk_ctx.last_saved_batt_nc = s_sdk_ctx.total_batt_nc;
    if (written) {
      s_sdk_ctx.nvm_write_count++;
    }
  }
}

static sl_status_t read_and_bank_sdk(uint16_t vbat_mv_for_interval, bool force_nvm_flush)
{
  sl_coulomb_counter_output_mask_t need_cal = 0UL;
  sl_status_t st = sl_coulomb_counter_read(&need_cal);
  if (st != SL_STATUS_OK) {
    return st;
  }

  float cur_total_c = sl_coulomb_counter_get_total_charge();
  if (cur_total_c > s_sdk_ctx.last_sdk_total_c) {
    double delta_c = (double)cur_total_c - (double)s_sdk_ctx.last_sdk_total_c;
    s_sdk_ctx.last_sdk_total_c = cur_total_c;

    uint64_t delta_dvdd_nc = (uint64_t)(delta_c * 1e9 + 0.5);
    uint64_t delta_batt_nc = dvdd_nc_to_batt_nc(delta_dvdd_nc,
                                                vbat_mv_for_interval,
                                                s_sdk_ctx.cfg.dvdd_mv,
                                                s_sdk_ctx.cfg.efficiency_permille);
    s_sdk_ctx.total_dvdd_nc += delta_dvdd_nc;
    s_sdk_ctx.total_batt_nc += delta_batt_nc;
  }

  persist_battery_state(force_nvm_flush);
  return SL_STATUS_OK;
}

static sl_status_t begin_sdk_calibration(sl_coulomb_counter_output_mask_t mask)
{
  if (s_sdk_ctx.cal_state != SDK_CAL_IDLE) {
    return SL_STATUS_BUSY;
  }

  /* SDK L3 strictly requires counters to be stopped before calibrate_init(). */
  if (s_sdk_ctx.running) {
    sl_status_t stop_st = sl_coulomb_counter_stop();
    if (stop_st != SL_STATUS_OK) {
      return stop_st;
    }
    s_sdk_ctx.running = false;
  }

  if (!s_sdk_ctx.em1_held) {
    sl_status_t em_st = label_power_manager_acquire_em1();
    if (em_st != SL_STATUS_OK) {
      return em_st;
    }
    s_sdk_ctx.em1_held = true;
  }

  sl_coulomb_counter_calibration_status_t cal_st =
    sl_coulomb_counter_calibrate_init(mask);
  if (cal_st == SL_COULOMB_COUNTER_CALIBRATION_ERROR) {
    s_sdk_ctx.cal_error_count++;
    release_em1_if_held();
    return SL_STATUS_FAIL;
  }

  s_sdk_ctx.cal_state = SDK_CAL_STEP_READY;
  app_proceed();
  return SL_STATUS_OK;
}

static void step_sdk_calibration(void)
{
  if (s_sdk_ctx.cal_state == SDK_CAL_WAIT_DONE_FLAG) {
    bool done = false;
    sl_status_t st =
      sl_coulomb_counter_int_is_set(SL_COULOMB_COUNTER_INT_CALIBRATION_DONE, &done);
    if (st != SL_STATUS_OK) {
      s_sdk_ctx.cal_error_count++;
      s_sdk_ctx.cal_state = SDK_CAL_IDLE;
      release_em1_if_held();
      return;
    }
    if (!done) {
      app_proceed();
      return;
    }
    (void)sl_coulomb_counter_int_clear(SL_COULOMB_COUNTER_INT_CALIBRATION_DONE);
    s_sdk_ctx.cal_state = SDK_CAL_STEP_READY;
  }

  if (s_sdk_ctx.cal_state != SDK_CAL_STEP_READY) {
    return;
  }

  sl_coulomb_counter_calibration_status_t cal_st = sl_coulomb_counter_calibrate();
  switch (cal_st) {
    case SL_COULOMB_COUNTER_CALIBRATION_IN_PROGRESS:
      s_sdk_ctx.cal_state = SDK_CAL_WAIT_DONE_FLAG;
      app_proceed();
      return;

    case SL_COULOMB_COUNTER_CALIBRATION_PEAK_CURRENT_EM0:
    case SL_COULOMB_COUNTER_CALIBRATION_PEAK_CURRENT_EM2:
      /* On internal DCDC, HAL manages CCCALEM2 internally; step again next tick. */
      s_sdk_ctx.cal_state = SDK_CAL_STEP_READY;
      app_proceed();
      return;

    case SL_COULOMB_COUNTER_CALIBRATION_DONE:
      s_sdk_ctx.cal_state = SDK_CAL_IDLE;
      s_sdk_ctx.cal_valid = true;
      s_sdk_ctx.cal_vbat_mv = s_sdk_ctx.vbat_mv;
      s_sdk_ctx.cal_count++;
      s_sdk_ctx.last_sdk_total_c = sl_coulomb_counter_get_total_charge();
      release_em1_if_held();

      if (sl_coulomb_counter_start() == SL_STATUS_OK) {
        s_sdk_ctx.running = true;
      }
      persist_battery_state(true);
      return;

    case SL_COULOMB_COUNTER_CALIBRATION_ERROR:
    default:
      s_sdk_ctx.cal_error_count++;
      s_sdk_ctx.cal_state = SDK_CAL_IDLE;
      release_em1_if_held();
      return;
  }
}

/* -------------------------------------------------------------------------- */
/* Public Deep Module API (7 functions)                                       */
/* -------------------------------------------------------------------------- */

sl_status_t label_coulomb_sdk_init(const label_coulomb_sdk_config_t *config)
{
  const label_coulomb_sdk_config_t defaults = LABEL_COULOMB_SDK_CONFIG_BOOST_DEFAULT;
  if (config == NULL) {
    config = &defaults;
  }
  if (!valid_config(config)) {
    return SL_STATUS_INVALID_PARAMETER;
  }
  if (s_sdk_ctx.initialized) {
    return SL_STATUS_ALREADY_INITIALIZED;
  }

  memset(&s_sdk_ctx, 0, sizeof(s_sdk_ctx));
  s_sdk_ctx.cfg = *config;
  s_sdk_ctx.vbat_mv = config->initial_vbat_mv;
  s_sdk_ctx.cal_vbat_mv = config->initial_vbat_mv;

  /* 1. Restore lifetime Boost battery totals from NVM3. */
  label_battery_state_t saved;
  bool used_defaults = true;
  if ((label_nvm_load_state(LABEL_NVM_STATE_BATTERY, &saved, sizeof(saved), &used_defaults)
       == SL_STATUS_OK)
      && !used_defaults) {
    s_sdk_ctx.total_dvdd_nc = saved.total_dvdd_nc;
    s_sdk_ctx.total_batt_nc = saved.total_batt_nc;
    s_sdk_ctx.last_saved_batt_nc = saved.total_batt_nc;
    s_sdk_ctx.active_profile = saved.active_profile;
  }

  /* 2. Initialize Silicon Labs SDK Layer 3 driver. */
  sl_status_t st = sl_coulomb_counter_init();
  if (st != SL_STATUS_OK) {
    return st;
  }

  (void)sl_coulomb_counter_int_clear(SL_COULOMB_COUNTER_INT_COUNTER_FULL);
  (void)sl_coulomb_counter_int_enable(SL_COULOMB_COUNTER_INT_COUNTER_FULL);
#if !defined(LABEL_COULOMB_SDK_HOST_TEST) && defined(LABEL_COULOMB_USE_SDK_L3) && (LABEL_COULOMB_USE_SDK_L3 == 1)
  NVIC_ClearPendingIRQ(DCDC_IRQn);
  NVIC_EnableIRQ(DCDC_IRQn);
#endif

  s_sdk_ctx.initialized = true;

  /* 3. SDK L3 requires calibration before sl_coulomb_counter_start() can succeed. */
  sl_coulomb_counter_output_mask_t mask = sl_coulomb_counter_outputs_need_calibration();
  if (mask == 0UL) {
    mask = SL_COULOMB_COUNTER_OUTPUT_ALL;
  }
  return begin_sdk_calibration(mask);
}

void label_coulomb_sdk_process(void)
{
  if (!s_sdk_ctx.initialized) {
    return;
  }

  bool full_irq = false;
  CORE_DECLARE_IRQ_STATE;
  CORE_ENTER_CRITICAL();
  if (s_sdk_ctx.irq_full_pending) {
    s_sdk_ctx.irq_full_pending = false;
    full_irq = true;
  }
  CORE_EXIT_CRITICAL();

  if (full_irq && s_sdk_ctx.running && s_sdk_ctx.cal_valid) {
    (void)read_and_bank_sdk(s_sdk_ctx.vbat_mv, false);
  }

  if (s_sdk_ctx.cal_state != SDK_CAL_IDLE) {
    step_sdk_calibration();
  }
}

sl_status_t label_coulomb_sdk_update_vbat_mv(uint16_t vbat_mv)
{
  if (!s_sdk_ctx.initialized) {
    return SL_STATUS_NOT_INITIALIZED;
  }
  if (!valid_boost_vbat(vbat_mv)) {
    return SL_STATUS_INVALID_PARAMETER;
  }

  uint16_t prev_vbat_mv = s_sdk_ctx.vbat_mv;
  uint16_t delta_from_cal = abs_diff_u16(vbat_mv, s_sdk_ctx.cal_vbat_mv);

  if (s_sdk_ctx.cfg.auto_recalibrate
      && (delta_from_cal >= s_sdk_ctx.cfg.vbat_recal_delta_mv)) {
    /* Golden Order with SDK L3:
     *   1. Read & bank old counts at OLD VBAT while still calibrated.
     *   2. Stop counters (SDK L3 prerequisite).
     *   3. Switch VBAT & start non-blocking SDK recalibration. */
    if (s_sdk_ctx.running && s_sdk_ctx.cal_valid) {
      (void)read_and_bank_sdk(prev_vbat_mv, false);
    }
    s_sdk_ctx.vbat_mv = vbat_mv;
    if (s_sdk_ctx.cal_state == SDK_CAL_IDLE) {
      return begin_sdk_calibration(SL_COULOMB_COUNTER_OUTPUT_ALL);
    }
    return SL_STATUS_OK;
  }

  s_sdk_ctx.vbat_mv = vbat_mv;
  return SL_STATUS_OK;
}

sl_status_t label_coulomb_sdk_request_calibration(void)
{
  if (!s_sdk_ctx.initialized) {
    return SL_STATUS_NOT_INITIALIZED;
  }
  if (s_sdk_ctx.cal_state != SDK_CAL_IDLE) {
    return SL_STATUS_BUSY;
  }

  if (s_sdk_ctx.running && s_sdk_ctx.cal_valid) {
    (void)read_and_bank_sdk(s_sdk_ctx.vbat_mv, false);
  }
  return begin_sdk_calibration(SL_COULOMB_COUNTER_OUTPUT_ALL);
}

sl_status_t label_coulomb_sdk_sample(bool force_nvm_flush)
{
  if (!s_sdk_ctx.initialized) {
    return SL_STATUS_NOT_INITIALIZED;
  }
  if (!s_sdk_ctx.cal_valid || (s_sdk_ctx.cal_state != SDK_CAL_IDLE)) {
    return SL_STATUS_NOT_READY;
  }

  return read_and_bank_sdk(s_sdk_ctx.vbat_mv, force_nvm_flush);
}

sl_status_t label_coulomb_sdk_get_status(label_coulomb_sdk_status_t *out_status)
{
  if (out_status == NULL) {
    return SL_STATUS_NULL_POINTER;
  }
  if (!s_sdk_ctx.initialized) {
    return SL_STATUS_NOT_INITIALIZED;
  }

  float em0_c = sl_coulomb_counter_get_charge(SL_COULOMB_COUNTER_OUTPUT_DCDC_EM0);
  float em2_c = sl_coulomb_counter_get_charge(SL_COULOMB_COUNTER_OUTPUT_DCDC_EM2);
  uint32_t rem_uah = calc_remaining_uah(s_sdk_ctx.total_batt_nc,
                                        s_sdk_ctx.cfg.battery_capacity_uah);

  memset(out_status, 0, sizeof(*out_status));
  out_status->initialized = s_sdk_ctx.initialized;
  out_status->running = s_sdk_ctx.running;
  out_status->cal_valid = s_sdk_ctx.cal_valid;
  out_status->cal_in_progress = (s_sdk_ctx.cal_state != SDK_CAL_IDLE);
  out_status->auto_recalibrate = s_sdk_ctx.cfg.auto_recalibrate;
  out_status->vbat_mv = s_sdk_ctx.vbat_mv;
  out_status->cal_vbat_mv = s_sdk_ctx.cal_vbat_mv;
  out_status->cal_count = s_sdk_ctx.cal_count;
  out_status->cal_error_count = s_sdk_ctx.cal_error_count;
  out_status->nvm_write_count = s_sdk_ctx.nvm_write_count;
  out_status->total_dvdd_nc = s_sdk_ctx.total_dvdd_nc;
  out_status->total_batt_nc = s_sdk_ctx.total_batt_nc;
  out_status->sdk_em0_dvdd_nc = (em0_c > 0.0f) ? (uint64_t)((double)em0_c * 1e9 + 0.5) : 0ULL;
  out_status->sdk_em2_dvdd_nc = (em2_c > 0.0f) ? (uint64_t)((double)em2_c * 1e9 + 0.5) : 0ULL;
  out_status->remaining_uah = rem_uah;
  out_status->soc_permille = calc_soc_permille(rem_uah, s_sdk_ctx.cfg.battery_capacity_uah);
  return SL_STATUS_OK;
}

sl_status_t label_coulomb_sdk_control(label_coulomb_sdk_ctrl_cmd_t cmd)
{
  if (!s_sdk_ctx.initialized) {
    return SL_STATUS_NOT_INITIALIZED;
  }

  switch (cmd) {
    case LABEL_COULOMB_SDK_CTRL_RESET_BATTERY:
      if (s_sdk_ctx.running && s_sdk_ctx.cal_valid) {
        sl_coulomb_counter_output_mask_t dummy = 0UL;
        (void)sl_coulomb_counter_read(&dummy);
        s_sdk_ctx.last_sdk_total_c = sl_coulomb_counter_get_total_charge();
      }
      s_sdk_ctx.total_dvdd_nc = 0ULL;
      s_sdk_ctx.total_batt_nc = 0ULL;
      s_sdk_ctx.last_saved_batt_nc = 0ULL;
      s_sdk_ctx.active_profile = 0U;
      persist_battery_state(true);
      return SL_STATUS_OK;

    case LABEL_COULOMB_SDK_CTRL_AUTO_RECAL_ON:
      s_sdk_ctx.cfg.auto_recalibrate = true;
      return SL_STATUS_OK;

    case LABEL_COULOMB_SDK_CTRL_AUTO_RECAL_OFF:
      s_sdk_ctx.cfg.auto_recalibrate = false;
      return SL_STATUS_OK;

    default:
      return SL_STATUS_INVALID_PARAMETER;
  }
}
