/**
 * @file heater_ctrl.h
 * @brief Induction heater PLL control (PIO PWM + phase timer, PI loop on core1).
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* --- Pins (Pico 2 W) --- */
#define HEATER_PIN_HS    2 /**< HS gate (LS gate = HS + 1) */
#define HEATER_PIN_LS    3
#define HEATER_PIN_PHASE 4 /**< comparator output (phase_sense) */

typedef enum
{
    HEATER_IDLE = 0,
    HEATER_SWEEP,    /**< frequency descends from f_max until phase lock */
    HEATER_RUN,      /**< PI loop holds theta = theta_set */
    HEATER_STOPPING, /**< ramp f up to f_max, then outputs off */
    HEATER_FAULT,
    HEATER_OPEN,  /**< open loop: fixed f + duty from cfg, phase only displayed */
    HEATER_NOLOAD /**< short probe bursts until a rod (low-Q load) is detected */
} heater_state_t;

/** Runtime configuration (editable from web). */
typedef struct
{
    float f_min_hz;        /**< lower frequency limit [Hz] */
    float f_max_hz;        /**< start/upper frequency [Hz] */
    float theta_set;       /**< current lag setpoint [deg], higher = less power */
    float theta_min;       /**< capacitive-mode guard [deg] */
    float delay_ns;        /**< comparator + divider delay compensation [ns] */
    float ref_deg;         /**< sensed-signal phase vs. bridge current: 0 = current transformer,
                                90 = voltage across series capacitor */
    float dead_ns;         /**< dead time [ns] */
    float kp;              /**< P gain [Hz/deg] */
    float ki;              /**< I gain [Hz/deg per ms] */
    float sweep_rate;      /**< relative f step per ms during sweep */
    bool invert;           /**< comparator polarity inverted (+180 deg) */
    float open_f_hz;       /**< open-loop frequency [Hz] */
    float open_duty;       /**< open-loop HS duty 0.05..0.95 (share of HS in the gate on-time) */
    float load_trip_hz;    /**< RUN: fault "load removed" when f falls this much below its slow
                                average [Hz]; 0 = off */
    float power_pct;       /**< RUN power by pulse-density modulation: on-share of a 20 ms window [%] */
    float probe_fstart_hz; /**< load probe: burst starts here and sweeps down to the theta_set lock [Hz] */
    float probe_fth_hz;    /**< rod present when the lock frequency is above this [Hz] (2 probes in a row) */
    float probe_fhys_hz;   /**< RUN trips below probe_fth_hz - probe_fhys_hz [Hz] (hysteresis) */
} heater_cfg_t;

/** Status snapshot (written by core1). */
typedef struct
{
    heater_state_t state;
    float f_hz;          /**< actual output frequency [Hz] */
    float theta_deg;     /**< current lag behind bridge voltage [deg] */
    float phi_raw_deg;   /**< raw measured V_C phase [deg] (uncompensated) */
    float f_lock_hz;     /**< frequency where sweep locked */
    uint32_t samples;    /**< phase samples in last 1 ms tick */
    uint32_t cap_events; /**< capacitive-mode corrections since start */
    float duty;          /**< actual HS duty (0.5 in PLL modes) */
    bool comp_high;      /**< comparator output level right now */
    float power_pct;     /**< actual PDM setting [%] */
    float probe_f_hz;    /**< last probe: lock frequency [Hz] (0 = no lock) */
    float probe_theta;   /**< last probe: theta at the end of the burst [deg] */
    bool load;           /**< last probe result: rod detected */
    char fault[40];
} heater_status_t;

void heater_init(void);
void heater_core1_entry(void);
void heater_cmd_start(void);
void heater_cmd_stop(void);
void heater_cmd_open(void);
void heater_cmd_reset(void);
void heater_kick(void);
heater_cfg_t *heater_cfg(void);
void heater_get_status(heater_status_t *out);
const char *heater_state_name(heater_state_t s);
