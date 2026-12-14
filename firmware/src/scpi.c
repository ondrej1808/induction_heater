/**
 * @file scpi.c
 * @brief Minimal SCPI-style command set over USB CDC (same port as the debug console).
 *
 * Syntax: HEADER[:HEADER] [value] terminated by LF/CR, case-insensitive, short or long form
 * (e.g. "FREQ 80000", "FREQuency?", "conf:dead 300"). Several commands may be joined by ';'.
 * Queries end with '?' and return one line. Errors are stored and read with SYST:ERR?.
 *
 *   *IDN?  *RST  *OPC?               identification / outputs off + defaults / "1"
 *   OUTPut ON|OFF|1|0  OUTPut?        start (in current MODE) / stop + clear fault
 *   MODE OPEN|PLL  MODE?              open loop (fixed f + duty) or PLL (sweep + lock)
 *   FREQuency <Hz>  FREQuency?        open-loop frequency setpoint (query = setpoint)
 *   DUTY <percent>  DUTY?             open-loop HS duty 5..95
 *   CONFigure:DEAD|THETa|THMIn|FMIN|FMAX|DELay|KP|KI|RATE|REF|INVert <v>  (and ...?)
 *   MEASure:FREQuency?|THETa?|PHI?|SAMPles?|DUTY?|CAPacitive?|STATe?|FAULt?|ALL?
 *   SYSTem:ERRor?                     last error ("0,No error")
 *
 * MISRA C:2012 deviations in this file: Rule 21.6 (printf/snprintf from <stdio.h> are the
 * reply channel of the remote interface).
 */
#include "scpi.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "heater_ctrl.h"

/* SCPI error codes (IEEE 488.2 / SCPI-99) */
#define ERR_UNDEF_HEADER  (-113)
#define ERR_MISSING_PARAM (-109)
#define ERR_OUT_OF_RANGE  (-222)
#define ERR_ILLEGAL_VALUE (-224)

#define ERR_BUF   48 /**< size of the stored error text */
#define KW_BUF    24 /**< longest single keyword */
#define FIRST_BUF 16 /**< first token of a line, for SCPI detection */
#define NO_ERROR  "0,No error"

/* open-loop limits and *RST defaults */
#define OPEN_F_MIN   15000.0f /**< FREQuency limits [Hz] */
#define OPEN_F_MAX   200000.0f
#define OPEN_D_MIN   5.0f /**< DUTY limits [%] */
#define OPEN_D_MAX   95.0f
#define RST_OPEN_F   80000.0f /**< *RST open-loop frequency [Hz] */
#define RST_OPEN_D   0.5f     /**< *RST open-loop duty (fraction) */
#define PERCENT      100.0f
#define ON_THRESHOLD 1.0f /**< numeric argument >= 1 means ON */

static bool s_mode_open = true; /**< OUTP ON starts open loop (true) or PLL (false) */
static char s_err[ERR_BUF] = NO_ERROR;

/** Numeric config parameter reachable via CONFigure:<name>. */
typedef struct
{
    const char *kw;
    float *val;
    float min;
    float max;
} cfgpar_t;

/** One parsed command: header, optional argument, query flag and numeric value of the argument. */
typedef struct
{
    const char *hdr; /**< header without leading ':' and trailing '?' */
    const char *arg; /**< argument text or NULL */
    bool query;      /**< header ended with '?' */
    float v;         /**< numeric argument; 0 if none, NAN if out of float range */
} scpi_cmd_t;

/**
 * @brief Store an error for SYST:ERR?.
 * @param code SCPI error code (negative), @param msg text
 * @return nothing
 */
static void set_err(int code, const char *msg)
{
    (void)snprintf(s_err, sizeof s_err, "%d,\"%s\"", code, msg);
}

/**
 * @brief Match one header token against a SCPI keyword (upper-case part = short form).
 * @param tok user token (any case), @param len token length, @param kw keyword like "FREQuency"
 * @return true if tok equals the short form or the full long form (case-insensitive)
 */
static bool kw_match(const char *tok, size_t len, const char *kw)
{
    size_t sh = 0u;
    const size_t lg = strlen(kw);
    while ((sh < lg) && (isupper((int)(unsigned char)kw[sh]) != 0))
    {
        sh++;
    }
    bool ok = (len == sh) || (len == lg);
    for (size_t i = 0u; ok && (i < len); i++)
    {
        ok = (toupper((int)(unsigned char)tok[i]) == toupper((int)(unsigned char)kw[i]));
    }
    return ok;
}

/**
 * @brief Length of the next ':'-separated element of a header.
 * @param s header text starting at the element, @param more [out] true when a ':' follows
 * @return number of characters before ':' or the end of the string
 */
static size_t elem_len(const char *s, bool *more)
{
    size_t n = 0u;
    while ((s[n] != '\0') && (s[n] != ':'))
    {
        n++;
    }
    *more = (s[n] == ':');
    return n;
}

/**
 * @brief Match a full header path, e.g. "conf:dead" against "CONFigure:DEAD".
 * @param hdr header text (without '?'), @param path keyword path with ':' separators
 * @return true on match
 */
static bool hdr_match(const char *hdr, const char *path)
{
    size_t ih = 0u;
    size_t ip = 0u;
    bool ok = true;
    while (ok && (hdr[ih] != '\0') && (path[ip] != '\0'))
    {
        bool hmore;
        bool pmore;
        const size_t hl = elem_len(&hdr[ih], &hmore);
        const size_t pl = elem_len(&path[ip], &pmore);
        char kw[KW_BUF];
        if (pl >= sizeof kw)
        {
            ok = false;
        }
        else
        {
            (void)memcpy(kw, &path[ip], pl);
            kw[pl] = '\0';
            ok = kw_match(&hdr[ih], hl, kw) && (hmore == pmore);
            ih += hl + (hmore ? 1u : 0u);
            ip += pl + (pmore ? 1u : 0u);
        }
    }
    return ok && (hdr[ih] == '\0') && (path[ip] == '\0');
}

/**
 * @brief Parse a numeric argument (errno-checked strtof).
 * @param arg argument text or NULL
 * @return value, 0 when there is no argument or no number, NAN when out of float range
 */
static float parse_num(const char *arg)
{
    float v = 0.0f;
    if (arg != NULL)
    {
        errno = 0;
        v = strtof(arg, NULL);
        if (errno != 0)
        {
            v = NAN; /* fails every range check below */
        }
    }
    return v;
}

/**
 * @brief Split a command into header, argument and query flag (in place).
 * @param text command text (modified: '\0' inserted), @param out parsed command
 * @return false for an empty command
 */
static bool split_cmd(char *text, scpi_cmd_t *out)
{
    size_t i = 0u;
    while ((text[i] == ' ') || (text[i] == ':'))
    {
        i++;
    }
    char *hdr = &text[i];
    char *arg = strchr(hdr, ' ');
    if (arg != NULL)
    {
        *arg = '\0';
        size_t j = 1u;
        while (arg[j] == ' ')
        {
            j++;
        }
        arg = &arg[j];
    }
    const size_t n = strlen(hdr);
    out->query = (n > 0u) && (hdr[n - 1u] == '?');
    if (out->query)
    {
        hdr[n - 1u] = '\0';
    }
    out->hdr = hdr;
    out->arg = arg;
    out->v = parse_num(arg);
    return (n > 0u);
}

/**
 * @brief True when the argument means "on" (word ON or a number >= 1).
 * @param c parsed command
 * @return true for ON
 */
static bool arg_on(const scpi_cmd_t *c)
{
    return (c->arg != NULL) && ((strcasecmp(c->arg, "ON") == 0) || (c->v >= ON_THRESHOLD));
}

/**
 * @brief True when a numeric argument is present and within limits.
 * @param c parsed command, @param lo,hi inclusive limits
 * @return true when in range (NAN never is)
 */
static bool arg_in(const scpi_cmd_t *c, float lo, float hi)
{
    return (c->arg != NULL) && (c->v >= lo) && (c->v <= hi);
}

/**
 * @brief OUTPut command.
 * @param c parsed command, @param st status snapshot
 * @return nothing
 */
static void do_output(const scpi_cmd_t *c, const heater_status_t *st)
{
    if (c->query)
    {
        (void)printf("%d\n", ((st->state != HEATER_IDLE) && (st->state != HEATER_FAULT)) ? 1 : 0);
    }
    else if (arg_on(c))
    {
        if (s_mode_open)
        {
            heater_cmd_open();
        }
        else
        {
            heater_cmd_start();
        }
    }
    else if (c->arg != NULL)
    {
        heater_cmd_stop();
        heater_cmd_reset();
    }
    else
    {
        set_err(ERR_MISSING_PARAM, "Missing parameter");
    }
}

/**
 * @brief MODE command.
 * @param c parsed command
 * @return nothing
 */
static void do_mode(const scpi_cmd_t *c)
{
    if (c->query)
    {
        (void)printf("%s\n", s_mode_open ? "OPEN" : "PLL");
    }
    else if ((c->arg != NULL) && (strncasecmp(c->arg, "OPEN", strlen("OPEN")) == 0))
    {
        s_mode_open = true;
    }
    else if ((c->arg != NULL) && (strncasecmp(c->arg, "PLL", strlen("PLL")) == 0))
    {
        s_mode_open = false;
    }
    else
    {
        set_err(ERR_ILLEGAL_VALUE, "Illegal parameter value");
    }
}

/**
 * @brief Set or query a float variable with limits (query prints with the given scale).
 * @param c parsed command, @param val variable, @param lo,hi limits of the argument,
 *        @param scale argument units per variable unit (e.g. 100 for percent of a fraction)
 * @return nothing
 */
static void do_float(const scpi_cmd_t *c, float *val, float lo, float hi, float scale)
{
    if (c->query)
    {
        (void)printf("%.1f\n", (double)(*val * scale));
    }
    else if (arg_in(c, lo, hi))
    {
        *val = c->v / scale;
    }
    else
    {
        set_err(ERR_OUT_OF_RANGE, "Data out of range");
    }
}

/**
 * @brief MEASure:... queries.
 * @param c parsed command, @param st status snapshot
 * @return true when the header was a known measurement query
 */
static bool do_measure(const scpi_cmd_t *c, const heater_status_t *st)
{
    bool done = c->query;
    if (!c->query)
    {
        /* measurements are queries only */
    }
    else if (hdr_match(c->hdr, "MEASure:FREQuency"))
    {
        (void)printf("%.1f\n", (double)st->f_hz);
    }
    else if (hdr_match(c->hdr, "MEASure:THETa"))
    {
        (void)printf("%.2f\n", (double)st->theta_deg);
    }
    else if (hdr_match(c->hdr, "MEASure:PHI"))
    {
        (void)printf("%.2f\n", (double)st->phi_raw_deg);
    }
    else if (hdr_match(c->hdr, "MEASure:SAMPles"))
    {
        (void)printf("%lu\n", (unsigned long)st->samples);
    }
    else if (hdr_match(c->hdr, "MEASure:DUTY"))
    {
        (void)printf("%.2f\n", (double)(st->duty * PERCENT));
    }
    else if (hdr_match(c->hdr, "MEASure:CAPacitive"))
    {
        (void)printf("%lu\n", (unsigned long)st->cap_events);
    }
    else if (hdr_match(c->hdr, "MEASure:STATe"))
    {
        (void)printf("%s\n", heater_state_name(st->state));
    }
    else if (hdr_match(c->hdr, "MEASure:FAULt"))
    {
        (void)printf("\"%s\"\n", st->fault);
    }
    else if (hdr_match(c->hdr, "MEASure:ALL"))
    {
        (void)printf("%s,%.1f,%.2f,%.2f,%.2f,%lu,%lu\n", heater_state_name(st->state), (double)st->f_hz,
                     (double)(st->duty * PERCENT), (double)st->theta_deg, (double)st->phi_raw_deg,
                     (unsigned long)st->samples, (unsigned long)st->cap_events);
    }
    else if (hdr_match(c->hdr, "MEASure:PROBe"))
    {
        (void)printf("%.1f,%.2f,%d,%.0f\n", (double)st->probe_f_hz, (double)st->probe_theta, st->load ? 1 : 0,
                     (double)st->power_pct);
    }
    else
    {
        done = false;
    }
    return done;
}

/**
 * @brief CONFigure:<name> numeric parameters.
 * @param c parsed command, @param cfg live config
 * @return true when the header was a known parameter
 */
static bool do_config(const scpi_cmd_t *c, heater_cfg_t *cfg)
{
    // clang-format off
    const cfgpar_t P[] = {
        /* keyword               value                   min        max */
        {"CONFigure:DEAD",    &cfg->dead_ns,         50.0f,     2000.0f},
        {"CONFigure:THETa",   &cfg->theta_set,       0.0f,      89.0f},
        {"CONFigure:THMIn",   &cfg->theta_min,       -30.0f,    60.0f},
        {"CONFigure:FMIN",    &cfg->f_min_hz,        15000.0f,  200000.0f},
        {"CONFigure:FMAX",    &cfg->f_max_hz,        15000.0f,  200000.0f},
        {"CONFigure:DELay",   &cfg->delay_ns,        0.0f,      5000.0f},
        {"CONFigure:KP",      &cfg->kp,              0.0f,      1000.0f},
        {"CONFigure:KI",      &cfg->ki,              0.0f,      100.0f},
        {"CONFigure:RATE",    &cfg->sweep_rate,      0.0001f,   0.05f},
        {"CONFigure:REF",     &cfg->ref_deg,         -180.0f,   180.0f},
        {"CONFigure:LTRip",   &cfg->load_trip_hz,    0.0f,      5000.0f},
        {"CONFigure:POWer",   &cfg->power_pct,       5.0f,      100.0f},
        {"CONFigure:PFSTart", &cfg->probe_fstart_hz, 15000.0f,  200000.0f},
        {"CONFigure:PFTH",    &cfg->probe_fth_hz,    0.0f,      200000.0f},
        {"CONFigure:PFHYs",   &cfg->probe_fhys_hz,   0.0f,      5000.0f},
    };
    // clang-format on
    bool found = false;
    for (size_t i = 0u; (!found) && (i < (sizeof P / sizeof P[0])); i++)
    {
        if (hdr_match(c->hdr, P[i].kw))
        {
            found = true;
            if (c->query)
            {
                (void)printf("%g\n", (double)*P[i].val);
            }
            else if (arg_in(c, P[i].min, P[i].max))
            {
                *P[i].val = c->v;
            }
            else
            {
                set_err(ERR_OUT_OF_RANGE, "Data out of range");
            }
        }
    }
    return found;
}

/**
 * @brief Execute a single SCPI command (no ';').
 * @param text command text (modified)
 * @return nothing (prints the reply for queries)
 */
static void exec_one(char *text)
{
    scpi_cmd_t c;
    if (split_cmd(text, &c))
    {
        heater_cfg_t *cfg = heater_cfg();
        heater_status_t st;
        heater_get_status(&st);

        if ((strcmp(c.hdr, "*IDN") == 0) && c.query)
        {
            (void)printf("Induction heater,Pico1 PLL,0,%s\n", __DATE__);
        }
        else if ((strcmp(c.hdr, "*OPC") == 0) && c.query)
        {
            (void)printf("1\n");
        }
        else if (strcmp(c.hdr, "*RST") == 0)
        {
            heater_cmd_stop();
            heater_cmd_reset();
            cfg->open_f_hz = RST_OPEN_F;
            cfg->open_duty = RST_OPEN_D;
            s_mode_open = true;
        }
        else if (hdr_match(c.hdr, "OUTPut"))
        {
            do_output(&c, &st);
        }
        else if (hdr_match(c.hdr, "MODE"))
        {
            do_mode(&c);
        }
        else if (hdr_match(c.hdr, "FREQuency"))
        {
            do_float(&c, &cfg->open_f_hz, OPEN_F_MIN, OPEN_F_MAX, 1.0f);
        }
        else if (hdr_match(c.hdr, "DUTY"))
        {
            do_float(&c, &cfg->open_duty, OPEN_D_MIN, OPEN_D_MAX, PERCENT);
        }
        else if (hdr_match(c.hdr, "CONFigure:INVert"))
        {
            if (c.query)
            {
                (void)printf("%d\n", cfg->invert ? 1 : 0);
            }
            else
            {
                cfg->invert = arg_on(&c);
            }
        }
        else if (hdr_match(c.hdr, "SYSTem:ERRor") && c.query)
        {
            (void)printf("%s\n", s_err);
            (void)strcpy(s_err, NO_ERROR);
        }
        else if (do_measure(&c, &st) || do_config(&c, cfg))
        {
            /* handled */
        }
        else
        {
            set_err(ERR_UNDEF_HEADER, "Undefined header");
            if (c.query)
            {
                (void)printf("ERR\n");
            }
        }
    }
}

/**
 * @brief Decide whether a console line is SCPI (starts with '*' or contains ':' or ends with '?'
 *        or starts with a top-level SCPI keyword) and execute it.
 * @param line input line (modified)
 * @return true if handled as SCPI
 */
bool scpi_exec(char *line)
{
    char first[FIRST_BUF];
    size_t k = 0u;
    while ((line[k] != '\0') && (line[k] != ' ') && (line[k] != ';') && (k < (sizeof first - 1u)))
    {
        first[k] = line[k];
        k++;
    }
    first[k] = '\0';
    const bool is = (line[0] == '*') || (strchr(first, ':') != NULL) || ((k > 0u) && (first[k - 1u] == '?')) ||
                    hdr_match(first, "OUTPut") || hdr_match(first, "MODE") || hdr_match(first, "FREQuency") ||
                    hdr_match(first, "DUTY");
    if (is)
    {
        char *save = NULL;
        char *t = strtok_r(line, ";", &save);
        while (t != NULL)
        {
            exec_one(t);
            t = strtok_r(NULL, ";", &save);
        }
    }
    return is;
}
