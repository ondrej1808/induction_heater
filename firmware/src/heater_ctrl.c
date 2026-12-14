/**
 * @file heater_ctrl.c
 * @brief PLL control of a series resonant tank driven by a half-bridge.
 *
 * Phase model: the bridge output current lags the bridge voltage by theta
 * (theta > 0 = inductive = ZVS). The comparator sees either the primary current
 * via a current transformer (ref_deg = 0, LCLR / parallel tank behind a 10:1
 * matching transformer) or V across a series capacitor (ref_deg = 90).
 * Measured phi = ref + theta + delay. We regulate theta via frequency.
 *
 * MISRA C:2012 deviations in this file: Rule 21.6 (printf of fault / load-removed
 * events to the console).
 */
#include "heater_ctrl.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "hardware/clocks.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/sync.h"
#include "heater.pio.h"
#include "pico/multicore.h"
#include "pico/time.h"

/* commands core0 -> core1 (bits of s_cmd) */
#define CMD_START (1u << 0u)
#define CMD_STOP  (1u << 1u)
#define CMD_RESET (1u << 2u)
#define CMD_OPEN  (1u << 3u)

/* protections and timing */
#define HEARTBEAT_TIMEOUT_MS 1000u       /**< stop if the core0 UI loop stalls */
#define HALF_RANGE_U32       0x80000000u /**< unsigned time differences >= this are "in the past" */
#define NO_SIGNAL_TICKS      20u         /**< ms without phase samples -> fault */
#define CAP_STREAK_FAULT     50u         /**< consecutive capacitive ticks -> fault */
#define CAP_JUMP             1.05f       /**< capacitive guard: f *= CAP_JUMP */
#define STOP_RAMP            1.01f       /**< soft stop: f *= STOP_RAMP per ms */
#define LOAD_SETTLE_MS       1000u       /**< RUN time before the load-removal reference is taken */
#define LOAD_REF_ALPHA       0.0005f     /**< per-ms IIR of the reference (~2 s) */
#define PDM_WINDOW_MS        20u         /**< pulse-density power window [ms] */
#define PERCENT              100.0f
#define PROBE_PERIOD_MS      250u   /**< NOLOAD: one probe burst every period */
#define PROBE_MAX_MS         40u    /**< probe burst limit (sweep + lock) [ms] */
#define PROBE_LOCK_MS        10u    /**< PI time after the sweep crossed theta_set [ms] */
#define PROBE_SKIP_MS        2u     /**< probe ms before this are tank ring-up, ignored */
#define PROBE_STEP_HZ        150.0f /**< probe sweep step per ms [Hz] */
#define PROBE_CONFIRM        2u     /**< consecutive probes above probe_fth for "rod in" */
#define DUTY_HALF            0.5f   /**< symmetric bridge */

/* phase computation */
#define PHI_WINDOW_DEG 120.0f /**< raw phase samples above this are spurious edges -> dropped */
#define DEG_PER_TURN   360.0f
#define DEG_HALF_TURN  180.0f
#define NS_TO_S        1e-9f
#define PT_CYC_PER_CNT 2.0f  /**< phase_timer: SM cycles per X decrement */
#define PT_CYC_OFFSET  3.0f  /**< phase_timer: fixed cycles between IRQ and the first decrement */
#define HS_CENTRE      0.5f  /**< reference = centre of the HS pulse ... */
#define QUARTER_PERIOD 0.25f /**< ... minus a quarter period (fundamental zero crossing) */

/* hb_pwm word and cycle counts (see heater.pio) */
#define PWM_DUTY_MIN   0.05f
#define PWM_DUTY_MAX   0.95f
#define PWM_DEAD_OVH   7    /**< dead time = D + 7 cycles */
#define PWM_EDGE_OVH   3    /**< HS / LS on-time = N + 3 cycles */
#define PWM_PERIOD_OVH 20   /**< period = NH + NL + 2 D + 20 cycles */
#define PWM_D_MAX      255  /**< 8-bit D field */
#define PWM_N_MAX      4095 /**< 12-bit NH / NL fields */
#define PWM_D_SHIFT    24u
#define PWM_NL_SHIFT   12u
#define PIO_WORD_BITS  32u
#define PIO_IRQ_HS_ON  4u /**< hb_pwm raises this IRQ when HS turns on */
#define GATE_PIN_MASK  ((1u << HEATER_PIN_HS) | (1u << HEATER_PIN_LS))

static PIO s_pio = pio0;
static uint s_sm_pwm;
static uint s_sm_ph;
static uint s_off_pwm;
static uint s_off_ph;

// clang-format off
static heater_cfg_t s_cfg = {
    .f_min_hz = 70000.0f,   /* DEMO1 ETD44 tank: f0 74.8 (rod) .. 77.4 kHz (empty) */
    .f_max_hz = 85000.0f,
    .theta_set = 40.0f,     /* first PLL lock 2026-12-13 at 40 deg (~29 deg real I-V lag) */
    .theta_min = 5.0f,
    .delay_ns = 580.0f,   /* LM393 + 100R/1nF RC, measured 2026-12-12: 0.58 us at +-60 mV shunt signal */
    .ref_deg = 0.0f,      /* current transformer on primary (LCLR + 10:1 matching transformer) */
    .dead_ns = 250.0f,
    .kp = 40.0f,
    .ki = 4.0f,
    .sweep_rate = 0.002f,
    .invert = false,
    .open_f_hz = 80000.0f,
    .open_duty = 0.5f,
    .load_trip_hz = 250.0f,  /* rod in/out shifts the 40 deg lock by 400-850 Hz (2026-12-13) */
    .power_pct = 100.0f,
    .probe_fstart_hz = 81000.0f, /* above both locks -> always lands on the upper branch */
    .probe_fth_hz = 78500.0f,    /* 40 deg lock 2026-12-13 @57 V: rod ~79.1 kHz, empty ~78.15 kHz (valid ~57 V only) */
    .probe_fhys_hz = 300.0f,
};
// clang-format on

static volatile uint32_t s_cmd;
static volatile uint32_t s_last_kick_ms;
static heater_status_t s_status;
static spin_lock_t *s_lock;

/** Core1 control state (lives on the core1 stack, passed to the step functions). */
typedef struct
{
    heater_cfg_t cfg;  /**< config copy for this tick */
    uint32_t cmd;      /**< commands fetched this tick */
    uint32_t now_ms;   /**< time at the start of the tick */
    heater_state_t st; /**< state machine */
    float f;           /**< bridge frequency sent this tick [Hz] */
    float f_int;       /**< PI integrator [Hz] */
    float f_lock;      /**< frequency at lock [Hz] */
    float f_ref;       /**< load-removal reference [Hz] */
    uint32_t run_ms;   /**< RUN time since the last (re)settle */
    uint32_t pdm_ms;   /**< position inside the PDM window */
    uint32_t pr_ms;    /**< position inside the probe period */
    bool out_on;       /**< PDM: bridge switching now */
    bool skip;         /**< PDM: drop the first ms after a restart */
    float pr_f;        /**< last probe result [Hz] (0 = no lock) */
    float pr_theta;    /**< theta at the end of the last probe */
    uint32_t pr_lock;  /**< ms of PI lock inside the probe (0 = still sweeping) */
    uint32_t pr_hits;  /**< consecutive probes above probe_fth */
    float last_power;  /**< power change -> re-settle the load reference */
    bool load;         /**< rod detected */
    float theta;       /**< corrected phase [deg] */
    float phi;         /**< raw phase [deg] */
    uint32_t period;   /**< PWM period [SM cycles] */
    uint32_t dead;     /**< dead time [SM cycles] */
    uint32_t hs;       /**< HS on-time [SM cycles] */
    uint32_t cap_events;
    uint32_t cap_streak;
    uint32_t nosig;   /**< consecutive active ms without samples */
    uint64_t sum;     /**< phase timer counts accumulated this ms */
    uint32_t n;       /**< accepted samples this ms */
    uint32_t samples; /**< accepted samples of the finished ms */
} ctl_t;

/**
 * @brief Return printable name of a heater state.
 * @param s state value
 * @return constant string ("?" for an invalid value)
 */
const char *heater_state_name(heater_state_t s)
{
    static const char *const n[] = {
        [HEATER_IDLE] = "IDLE",
        [HEATER_SWEEP] = "SWEEP",
        [HEATER_RUN] = "RUN",
        [HEATER_STOPPING] = "STOPPING",
        [HEATER_FAULT] = "FAULT",
        [HEATER_OPEN] = "OPEN",
        [HEATER_NOLOAD] = "NOLOAD",
    };
    const uint32_t i = (uint32_t)s;
    return (i < (uint32_t)(sizeof n / sizeof n[0])) ? n[i] : "?";
}

/**
 * @brief Access the live configuration (core0 writes single fields, core1 reads).
 * @return pointer to config struct
 */
heater_cfg_t *heater_cfg(void)
{
    return &s_cfg;
}

/**
 * @brief Post a command bit for core1 (spinlock: |= is not atomic between cores on RP2040).
 * @param bit CMD_* flag
 * @return nothing
 */
static void cmd_post(uint32_t bit)
{
    uint32_t irq = spin_lock_blocking(s_lock);
    s_cmd |= bit;
    spin_unlock(s_lock, irq);
}

/**
 * @brief True when the core0 heartbeat is older than HEARTBEAT_TIMEOUT_MS. core0 may kick after
 *        core1 sampled now_ms; that wraps to a huge unsigned difference and must not count as stale.
 * @param now_ms core1 time sampled at the start of the tick [ms]
 * @return true = stale
 */
static bool kick_stale(uint32_t now_ms)
{
    const uint32_t age = now_ms - s_last_kick_ms;
    return (age > HEARTBEAT_TIMEOUT_MS) && (age < HALF_RANGE_U32);
}

/** @brief Request start (rod probe, then lock). @return nothing */
void heater_cmd_start(void)
{
    heater_kick();
    cmd_post(CMD_START);
}
/** @brief Request soft stop. @return nothing */
void heater_cmd_stop(void)
{
    cmd_post(CMD_STOP);
}
/** @brief Request open-loop run (fixed open_f_hz / open_duty). @return nothing */
void heater_cmd_open(void)
{
    heater_kick();
    cmd_post(CMD_OPEN);
}
/** @brief Clear fault state. @return nothing */
void heater_cmd_reset(void)
{
    cmd_post(CMD_RESET);
}
/** @brief UI heartbeat (core0 main loop); outputs stop when it is missing for 1 s. @return nothing */
void heater_kick(void)
{
    s_last_kick_ms = to_ms_since_boot(get_absolute_time());
}

/**
 * @brief Copy the status snapshot (spinlock protected).
 * @param out destination
 * @return nothing
 */
void heater_get_status(heater_status_t *out)
{
    uint32_t irq = spin_lock_blocking(s_lock);
    *out = s_status;
    spin_unlock(s_lock, irq);
}

/**
 * @brief Force both gate outputs low via SIO (PIO SM stopped).
 * @return nothing
 */
static void outputs_off(void)
{
    for (uint pin = HEATER_PIN_HS; pin <= HEATER_PIN_LS; pin++)
    {
        gpio_put(pin, false);
        gpio_set_dir(pin, GPIO_OUT);
        gpio_set_function(pin, GPIO_FUNC_SIO);
    }
    pio_sm_set_enabled(s_pio, s_sm_pwm, false);
}

/**
 * @brief Limit an integer to a range.
 * @param v value, @param lo,hi limits
 * @return v limited to lo..hi
 */
static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
    int32_t r = v;
    if (r < lo)
    {
        r = lo;
    }
    else if (r > hi)
    {
        r = hi;
    }
    else
    {
        /* in range */
    }
    return r;
}

/**
 * @brief Encode PWM word for given frequency and duty.
 * @param f_hz requested frequency [Hz]
 * @param dead_ns dead time [ns]
 * @param duty HS share of the gate on-time (0.05..0.95, 0.5 = symmetric)
 * @param period_cycles out: actual period in SM cycles
 * @param dead_cycles out: actual dead time in SM cycles
 * @param hs_cycles out: actual HS on-time in SM cycles
 * @return TX word for hb_pwm ([31:24]=D, [23:12]=NL, [11:0]=NH)
 */
static uint32_t pwm_word(float f_hz, float dead_ns, float duty, uint32_t *period_cycles, uint32_t *dead_cycles,
                         uint32_t *hs_cycles)
{
    const float sys = (float)clock_get_hz(clk_sys);
    const float dty = fminf(fmaxf(duty, PWM_DUTY_MIN), PWM_DUTY_MAX);
    const int32_t d = clamp_i32((int32_t)lroundf((dead_ns * NS_TO_S) * sys) - PWM_DEAD_OVH, 0, PWM_D_MAX);
    const int32_t on = (int32_t)lroundf(sys / f_hz) - (2 * (d + PWM_DEAD_OVH));
    const int32_t h = (int32_t)lroundf(dty * (float)on);
    const int32_t nh = clamp_i32(h - PWM_EDGE_OVH, 0, PWM_N_MAX);
    const int32_t nl = clamp_i32((on - h) - PWM_EDGE_OVH, 0, PWM_N_MAX);
    *period_cycles = (uint32_t)nh + (uint32_t)nl + (2u * (uint32_t)d) + (uint32_t)PWM_PERIOD_OVH;
    *dead_cycles = (uint32_t)d + (uint32_t)PWM_DEAD_OVH;
    *hs_cycles = (uint32_t)nh + (uint32_t)PWM_EDGE_OVH;
    return ((uint32_t)d << PWM_D_SHIFT) | ((uint32_t)nl << PWM_NL_SHIFT) | (uint32_t)nh;
}

/**
 * @brief Restart hb_pwm with a fresh word and hand the gate pins to PIO.
 * @param word initial PWM word
 * @return nothing
 */
static void outputs_on(uint32_t word)
{
    pio_sm_set_enabled(s_pio, s_sm_pwm, false);
    pio_sm_clear_fifos(s_pio, s_sm_pwm);
    pio_sm_restart(s_pio, s_sm_pwm);
    pio_sm_exec(s_pio, s_sm_pwm, pio_encode_jmp(s_off_pwm));
    pio_sm_put(s_pio, s_sm_pwm, word);
    pio_sm_clear_fifos(s_pio, s_sm_ph);
    pio_gpio_init(s_pio, HEATER_PIN_HS);
    pio_gpio_init(s_pio, HEATER_PIN_LS);
    pio_sm_set_enabled(s_pio, s_sm_pwm, true);
}

/**
 * @brief Compute a PWM word for the current frequency and restart the bridge with it.
 * @param k control state (period/dead/hs updated), @param duty HS duty
 * @return nothing
 */
static void bridge_start(ctl_t *k, float duty)
{
    outputs_on(pwm_word(k->f, k->cfg.dead_ns, duty, &k->period, &k->dead, &k->hs));
}

/**
 * @brief Load PIO programs, configure pins; outputs stay off. Call on core0
 *        before core1 is launched.
 * @return nothing
 */
void heater_init(void)
{
    s_lock = spin_lock_instance(spin_lock_claim_unused(true));
    (void)memset(&s_status, 0, sizeof s_status);

    for (uint pin = HEATER_PIN_HS; pin <= HEATER_PIN_LS; pin++)
    {
        gpio_init(pin);
        gpio_pull_down(pin);
    }
    gpio_init(HEATER_PIN_PHASE);
    gpio_set_dir(HEATER_PIN_PHASE, GPIO_IN);
    gpio_disable_pulls(HEATER_PIN_PHASE);

    s_sm_pwm = (uint)pio_claim_unused_sm(s_pio, true);
    s_sm_ph = (uint)pio_claim_unused_sm(s_pio, true);
    s_off_pwm = pio_add_program(s_pio, &hb_pwm_program);
    s_off_ph = pio_add_program(s_pio, &phase_timer_program);

    pio_sm_config c = hb_pwm_program_get_default_config(s_off_pwm);
    sm_config_set_sideset_pins(&c, HEATER_PIN_HS);
    sm_config_set_out_shift(&c, true, false, PIO_WORD_BITS);
    sm_config_set_clkdiv(&c, 1.0f);
    pio_sm_set_pins_with_mask(s_pio, s_sm_pwm, 0u, GATE_PIN_MASK);
    pio_sm_set_pindirs_with_mask(s_pio, s_sm_pwm, GATE_PIN_MASK, GATE_PIN_MASK);
    pio_sm_init(s_pio, s_sm_pwm, s_off_pwm, &c);
    outputs_off();

    pio_sm_config t = phase_timer_program_get_default_config(s_off_ph);
    sm_config_set_jmp_pin(&t, HEATER_PIN_PHASE);
    sm_config_set_in_shift(&t, false, false, PIO_WORD_BITS);
    sm_config_set_fifo_join(&t, PIO_FIFO_JOIN_RX);
    sm_config_set_clkdiv(&t, 1.0f);
    pio_sm_init(s_pio, s_sm_ph, s_off_ph, &t);
    pio_interrupt_clear(s_pio, PIO_IRQ_HS_ON);
    pio_sm_set_enabled(s_pio, s_sm_ph, true);
}

/**
 * @brief Wrap angle to (-180, 180]. Uses fmodf, so it terminates for any input
 *        (the former while-loops never ended for very large values).
 * @param a angle [deg]
 * @return wrapped angle [deg] (NAN stays NAN)
 */
static float wrap180(float a)
{
    float r = fmodf(a, DEG_PER_TURN); /* (-360, 360) */
    if (r > DEG_HALF_TURN)
    {
        r -= DEG_PER_TURN;
    }
    else if (r <= -DEG_HALF_TURN)
    {
        r += DEG_PER_TURN;
    }
    else
    {
        /* already in range */
    }
    return r;
}

/**
 * @brief Raw phase of a phase_timer count relative to the bridge-voltage fundamental.
 *        Reference = rising zero crossing of the fundamental: centre of the HS pulse
 *        minus a quarter period (= +dead/2 at 50 % duty).
 * @param cnt elapsed SM count (mean or single sample), @param k control state (hs, period)
 * @return phase [deg]
 */
static float raw_phase(float cnt, const ctl_t *k)
{
    const float t = (((PT_CYC_PER_CNT * cnt) + PT_CYC_OFFSET) - (HS_CENTRE * (float)k->hs)) +
                    (QUARTER_PERIOD * (float)k->period);
    return (t / (float)k->period) * DEG_PER_TURN;
}

/**
 * @brief Enter fault: outputs off immediately, store reason.
 * @param st state variable to update
 * @param why fault text
 * @return nothing
 */
static void go_fault(heater_state_t *st, const char *why)
{
    outputs_off();
    *st = HEATER_FAULT;
    uint32_t irq = spin_lock_blocking(s_lock);
    (void)strncpy(s_status.fault, why, sizeof s_status.fault - 1u);
    s_status.fault[sizeof s_status.fault - 1u] = '\0';
    spin_unlock(s_lock, irq);
    (void)printf("FAULT: %s\n", why);
}

/**
 * @brief True when a command bit was received this tick.
 * @param k control state, @param bit CMD_* flag
 * @return true if set
 */
static bool has_cmd(const ctl_t *k, uint32_t bit)
{
    return ((k->cmd & bit) != 0u);
}

/**
 * @brief Drain the phase timer FIFO (one sample per PWM period), dropping spurious late edges:
 *        the shunt signal has strong 2nd/3rd harmonics -> a 2nd edge per period at ~150 deg.
 * @param k control state (sum, n updated)
 * @return nothing
 */
static void drain_samples(ctl_t *k)
{
    while (!pio_sm_is_rx_fifo_empty(s_pio, s_sm_ph))
    {
        const uint32_t c = ~pio_sm_get(s_pio, s_sm_ph);
        if (raw_phase((float)c, k) <= PHI_WINDOW_DEG)
        {
            k->sum += (uint64_t)c;
            k->n++;
        }
    }
}

/**
 * @brief Start of a 1 ms tick: config copy, commands, phase from the accumulated samples.
 * @param k control state
 * @return nothing
 */
static void tick_begin(ctl_t *k)
{
    k->cfg = s_cfg;
    uint32_t irq0 = spin_lock_blocking(s_lock); /* atomic fetch-and-clear (M0+ has no LDREX) */
    k->cmd = s_cmd;
    s_cmd = 0u;
    spin_unlock(s_lock, irq0);
    k->now_ms = to_ms_since_boot(get_absolute_time());
    k->samples = k->n;
    if (k->n > 0u)
    {
        const float mean = (float)k->sum / (float)k->n;
        k->phi = raw_phase(mean, k);
        const float comp = (k->phi - (((k->cfg.delay_ns * NS_TO_S) * k->f) * DEG_PER_TURN)) +
                           (k->cfg.invert ? DEG_HALF_TURN : 0.0f);
        k->theta = wrap180(comp - k->cfg.ref_deg);
    }
    k->sum = 0u;
    k->n = 0u;
}

/**
 * @brief STOP command, heartbeat and missing-signal supervision.
 * @param k control state
 * @return nothing
 */
static void supervise(ctl_t *k)
{
    const bool active = (k->st == HEATER_SWEEP) || ((k->st == HEATER_RUN) && k->out_on && !k->skip);
    const bool stop = has_cmd(k, CMD_STOP);
    if ((k->st == HEATER_RUN) && stop && !k->out_on)
    {
        k->st = HEATER_IDLE;
    }
    if (((k->st == HEATER_SWEEP) || (k->st == HEATER_RUN)) && stop)
    {
        k->st = HEATER_STOPPING;
    }
    if ((k->st == HEATER_NOLOAD) && stop)
    {
        outputs_off();
        k->st = HEATER_IDLE;
    }
    if ((k->st == HEATER_NOLOAD) && kick_stale(k->now_ms))
    {
        go_fault(&k->st, "UI heartbeat lost");
    }
    if ((k->st == HEATER_OPEN) && stop)
    {
        outputs_off();
        k->st = HEATER_IDLE;
    }
    if ((k->st == HEATER_OPEN) && kick_stale(k->now_ms))
    {
        go_fault(&k->st, "UI heartbeat lost");
    }
    if (((k->st == HEATER_SWEEP) || (k->st == HEATER_RUN)) && kick_stale(k->now_ms))
    {
        go_fault(&k->st, "UI heartbeat lost");
    }
    if (active && (k->samples == 0u))
    {
        k->nosig++;
        if (k->nosig > NO_SIGNAL_TICKS)
        {
            go_fault(&k->st, "no phase signal");
        }
    }
    else if (k->samples != 0u)
    {
        k->nosig = 0u; /* PDM off-time neither counts nor clears */
    }
    else
    {
        /* inactive without samples: keep the counter */
    }
}

/**
 * @brief IDLE: wait for START (rod probe) or OPEN (open loop).
 * @param k control state
 * @return nothing
 */
static void st_idle(ctl_t *k)
{
    if (has_cmd(k, CMD_START))
    {
        k->cap_events = 0u;
        k->cap_streak = 0u;
        k->nosig = 0u;
        k->f_lock = 0.0f;
        k->pr_ms = 0u;
        k->st = HEATER_NOLOAD; /* probe for the rod first */
    }
    else if (has_cmd(k, CMD_OPEN))
    {
        k->f = k->cfg.open_f_hz;
        k->cap_events = 0u;
        bridge_start(k, k->cfg.open_duty);
        k->st = HEATER_OPEN;
    }
    else
    {
        /* stay idle */
    }
}

/**
 * @brief OPEN: no regulation; only heartbeat protection, capacitive operation is just counted.
 * @param k control state
 * @return nothing
 */
static void st_open(ctl_t *k)
{
    k->f = k->cfg.open_f_hz;
    if ((k->samples != 0u) && (k->theta < k->cfg.theta_min))
    {
        k->cap_events++;
    }
}

/**
 * @brief End of a probe burst: store the result and go to RUN from the probe lock when the rod
 *        was seen in PROBE_CONFIRM consecutive probes.
 * @param k control state
 * @return true when RUN was entered
 */
static bool probe_finish(ctl_t *k)
{
    outputs_off();
    k->pr_f = (k->pr_lock >= PROBE_LOCK_MS) ? k->f_int : 0.0f;
    k->pr_theta = k->theta;
    k->pr_hits = (k->pr_f > k->cfg.probe_fth_hz) ? (k->pr_hits + 1u) : 0u;
    k->load = (k->pr_hits >= PROBE_CONFIRM);
    k->pr_ms = PROBE_MAX_MS + 1u;
    if (k->load)
    { /* continue from the probe lock: no sweep */
        k->pr_hits = 0u;
        k->f_lock = k->f_int;
        k->f = k->f_int;
        bridge_start(k, DUTY_HALF);
        k->run_ms = 0u;
        k->pdm_ms = 0u;
        k->out_on = true;
        k->skip = true;
        k->nosig = 0u;
        k->st = HEATER_RUN;
    }
    return k->load;
}

/**
 * @brief NOLOAD: probe burst every PROBE_PERIOD_MS - sweep down from probe_fstart to the theta_set
 *        crossing, PI-lock PROBE_LOCK_MS; the lock frequency tells rod (higher f) from empty coil.
 * @param k control state
 * @return nothing
 */
static void st_noload(ctl_t *k)
{
    bool started = false;
    if (k->pr_ms == 0u)
    {
        k->f_int = k->cfg.probe_fstart_hz;
        k->f = k->f_int;
        k->pr_lock = 0u;
        bridge_start(k, DUTY_HALF);
    }
    else if ((k->pr_ms < PROBE_MAX_MS) && (k->pr_lock < PROBE_LOCK_MS))
    {
        if ((k->pr_ms >= PROBE_SKIP_MS) && (k->samples != 0u))
        {
            const float e = k->theta - k->cfg.theta_set;
            if ((k->pr_lock == 0u) && (e <= 0.0f))
            {
                k->pr_lock = 1u;
            }
            if (k->pr_lock == 0u)
            {
                k->f_int -= PROBE_STEP_HZ;
            }
            else
            {
                k->pr_lock++;
                k->f_int -= k->cfg.ki * e;
            }
            if (k->f_int < k->cfg.f_min_hz)
            {
                k->f_int = k->cfg.f_min_hz;
            }
            k->f = k->f_int - ((k->pr_lock != 0u) ? (k->cfg.kp * e) : 0.0f);
        }
        pio_sm_put(s_pio, s_sm_pwm, pwm_word(k->f, k->cfg.dead_ns, DUTY_HALF, &k->period, &k->dead, &k->hs));
    }
    else if (k->pr_ms <= PROBE_MAX_MS)
    {
        started = probe_finish(k);
    }
    else
    {
        /* pause between probe bursts */
    }
    if (!started)
    {
        k->pr_ms++;
        if (k->pr_ms >= PROBE_PERIOD_MS)
        {
            k->pr_ms = 0u;
        }
    }
}

/**
 * @brief SWEEP: frequency descends until theta reaches theta_set, then RUN.
 * @param k control state
 * @return nothing
 */
static void st_sweep(ctl_t *k)
{
    if ((k->samples != 0u) && (k->theta <= k->cfg.theta_set))
    {
        k->f_lock = k->f;
        k->f_int = k->f;
        k->run_ms = 0u;
        k->pdm_ms = 0u;
        k->out_on = true;
        k->skip = false;
        k->st = HEATER_RUN;
    }
    else
    {
        k->f *= 1.0f - k->cfg.sweep_rate;
        if (k->f < k->cfg.f_min_hz)
        {
            go_fault(&k->st, "resonance not found");
        }
    }
}

/**
 * @brief RUN, valid ms: PI step and load-removal trip. The integrator follows the tank. At the
 *        40 deg lock the rod RAISES f (low-Q tank, flat phase curve, measured 2026-12-13), so pulling
 *        the rod out LOWERS f. Slow heating drift is tracked by the IIR reference.
 * @param k control state
 * @return nothing
 */
static void run_regulate(ctl_t *k)
{
    const float e = k->theta - k->cfg.theta_set; /* >0: too inductive -> lower f */
    k->f_int -= k->cfg.ki * e;
    if (k->f_int < k->cfg.f_min_hz)
    {
        k->f_int = k->cfg.f_min_hz;
    }
    if (k->f_int > k->cfg.f_max_hz)
    {
        k->f_int = k->cfg.f_max_hz;
    }
    k->f = k->f_int - (k->cfg.kp * e);
    if (k->cfg.power_pct != k->last_power) /* PDM shifts f -> re-settle */
    {
        k->last_power = k->cfg.power_pct;
        k->run_ms = 0u;
    }
    k->run_ms++;
    if (k->run_ms == LOAD_SETTLE_MS)
    {
        k->f_ref = k->f_int;
    }
    if (k->run_ms > LOAD_SETTLE_MS)
    {
        /* both directions: on the low (73 kHz) branch pulling the rod raises f; fixed floor: slow pull-out */
        const bool jump = (k->cfg.load_trip_hz > 0.0f) && (fabsf(k->f_ref - k->f_int) > k->cfg.load_trip_hz);
        const bool floor = k->f_int < (k->cfg.probe_fth_hz - k->cfg.probe_fhys_hz);
        if (jump || floor)
        {
            outputs_off();
            k->out_on = false;
            k->load = false;
            k->pr_ms = PROBE_PERIOD_MS / 2u; /* first probe after ~125 ms ring-down */
            k->st = HEATER_NOLOAD;
            (void)printf("load removed -> NOLOAD\n");
        }
        else
        {
            k->f_ref += LOAD_REF_ALPHA * (k->f_int - k->f_ref);
        }
    }
}

/**
 * @brief RUN: pulse-density power control (bridge on for the first on_ms of every window,
 *        f_int held while off; the first ms after a restart = tank ring-up is ignored) + PI.
 * @param k control state
 * @return nothing
 */
static void st_run(ctl_t *k)
{
    uint32_t on_ms = (uint32_t)lroundf((k->cfg.power_pct * (float)PDM_WINDOW_MS) / PERCENT);
    if (on_ms < 1u)
    {
        on_ms = 1u;
    }
    const bool want = (k->pdm_ms < on_ms);
    k->pdm_ms++;
    if (k->pdm_ms >= PDM_WINDOW_MS)
    {
        k->pdm_ms = 0u;
    }
    const bool was_valid = k->out_on && !k->skip;
    if (want && !k->out_on)
    {
        k->f = k->f_int;
        bridge_start(k, DUTY_HALF);
        k->out_on = true;
        k->skip = true;
    }
    else if (!want && k->out_on)
    {
        outputs_off();
        k->out_on = false;
    }
    else if (k->out_on)
    {
        k->skip = false;
    }
    else
    {
        /* PDM off-time continues */
    }
    if (was_valid && (k->samples != 0u))
    {
        run_regulate(k);
    }
}

/**
 * @brief STOPPING: ramp f up (current falls, switching stays inductive), then outputs off.
 * @param k control state
 * @return nothing
 */
static void st_stopping(ctl_t *k)
{
    k->f *= STOP_RAMP;
    if (k->f >= k->cfg.f_max_hz)
    {
        outputs_off();
        k->st = HEATER_IDLE;
    }
}

/**
 * @brief FAULT: outputs stay off until RESET.
 * @param k control state
 * @return nothing
 */
static void st_fault(ctl_t *k)
{
    if (has_cmd(k, CMD_RESET))
    {
        k->st = HEATER_IDLE;
        uint32_t irq = spin_lock_blocking(s_lock);
        s_status.fault[0] = '\0';
        spin_unlock(s_lock, irq);
    }
}

/**
 * @brief Run the state machine for one tick.
 * @param k control state
 * @return nothing
 */
static void state_step(ctl_t *k)
{
    switch (k->st)
    {
        case HEATER_IDLE: st_idle(k); break;
        case HEATER_OPEN: st_open(k); break;
        case HEATER_NOLOAD: st_noload(k); break;
        case HEATER_SWEEP: st_sweep(k); break;
        case HEATER_RUN: st_run(k); break;
        case HEATER_STOPPING: st_stopping(k); break;
        case HEATER_FAULT: st_fault(k); break;
        default: go_fault(&k->st, "invalid state"); break;
    }
}

/**
 * @brief Capacitive-mode guard (jump frequency up), frequency limits and PWM update.
 * @param k control state
 * @return nothing
 */
static void guard_and_output(ctl_t *k)
{
    const bool active = (k->st == HEATER_SWEEP) || ((k->st == HEATER_RUN) && k->out_on && !k->skip);
    if (active && (k->samples != 0u) && (k->theta < k->cfg.theta_min))
    {
        k->f = fminf(k->f * CAP_JUMP, k->cfg.f_max_hz);
        k->f_int = k->f;
        k->cap_events++;
        k->cap_streak++;
        if (k->cap_streak > CAP_STREAK_FAULT)
        {
            go_fault(&k->st, "capacitive mode");
        }
    }
    else
    {
        k->cap_streak = 0u;
    }

    if (k->st != HEATER_OPEN)
    {
        if (k->f < k->cfg.f_min_hz)
        {
            k->f = k->cfg.f_min_hz;
        }
        if (k->f > k->cfg.f_max_hz)
        {
            k->f = k->cfg.f_max_hz;
        }
    }
    const float duty = (k->st == HEATER_OPEN) ? k->cfg.open_duty : DUTY_HALF;
    const bool switching = (k->st == HEATER_SWEEP) || ((k->st == HEATER_RUN) && k->out_on) ||
                           (k->st == HEATER_STOPPING) || (k->st == HEATER_OPEN);
    if (switching)
    {
        const uint32_t w = pwm_word(k->f, k->cfg.dead_ns, duty, &k->period, &k->dead, &k->hs);
        if (!pio_sm_is_tx_fifo_full(s_pio, s_sm_pwm))
        {
            pio_sm_put(s_pio, s_sm_pwm, w);
        }
    }
}

/**
 * @brief Publish the status snapshot for core0 (spinlock protected).
 * @param k control state
 * @return nothing
 */
static void publish(const ctl_t *k)
{
    const bool stopped = (k->st == HEATER_IDLE) || (k->st == HEATER_FAULT) || (k->st == HEATER_NOLOAD);
    uint32_t irq = spin_lock_blocking(s_lock);
    s_status.state = k->st;
    s_status.f_hz = stopped ? 0.0f : ((float)clock_get_hz(clk_sys) / (float)k->period);
    s_status.power_pct = k->cfg.power_pct;
    s_status.probe_f_hz = k->pr_f;
    s_status.probe_theta = k->pr_theta;
    s_status.load = k->load;
    s_status.theta_deg = k->theta;
    s_status.phi_raw_deg = k->phi;
    s_status.f_lock_hz = k->f_lock;
    s_status.samples = k->samples;
    s_status.cap_events = k->cap_events;
    s_status.duty = (float)k->hs / (float)(k->period - (2u * k->dead));
    s_status.comp_high = gpio_get(HEATER_PIN_PHASE);
    spin_unlock(s_lock, irq);
}

/**
 * @brief Core1 main loop: drains phase samples continuously, runs the state
 *        machine (sweep / PI / protection) every 1 ms. Never returns.
 * @return never
 */
void heater_core1_entry(void)
{
    multicore_lockout_victim_init(); /* lets core0 park us during flash writes */
    ctl_t k;
    (void)memset(&k, 0, sizeof k);
    k.st = HEATER_IDLE;
    k.f = s_cfg.f_max_hz;
    k.f_int = k.f;
    k.last_power = -1.0f;
    k.period = 1u;
    k.dead = 1u;
    k.hs = 1u;
    absolute_time_t next = make_timeout_time_ms(1u);

    for (;;)
    {
        drain_samples(&k);
        if (absolute_time_diff_us(get_absolute_time(), next) <= 0)
        {
            next = delayed_by_ms(next, 1u);
            tick_begin(&k);
            supervise(&k);
            state_step(&k);
            guard_and_output(&k);
            publish(&k);
        }
    }
}
