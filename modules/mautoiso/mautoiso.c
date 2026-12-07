#include <module.h>
#include <dryos.h>
#include <property.h>
#include <config.h>
#include <menu.h>
#include <lens.h>

#ifndef CONFIG_5D2
#error "mautoiso is only supported on Canon EOS 5D Mark II"
#endif

static CONFIG_INT("mautoiso.enabled", mautoiso_enabled, 0);
static CONFIG_INT("mautoiso.lv", mautoiso_lv, 1);
static CONFIG_INT("mautoiso.iso_min", mautoiso_iso_min, 72); /* ISO 100 */
static CONFIG_INT("mautoiso.iso_max", mautoiso_iso_max, 112); /* ISO 3200 */
static CONFIG_INT("mautoiso.ec", mautoiso_ec, 0); /* 1/10 EV */
static CONFIG_INT("mautoiso.delay", mautoiso_delay, 5); /* deciseconds */

static volatile int mautoiso_running;
static volatile int mautoiso_reference_bv = INT_MIN;
static volatile int mautoiso_reference_iso_raw;
static volatile int last_bv = INT_MIN;
static volatile int last_ec = INT_MIN;
static volatile int last_update_ms;

static int mautoiso_coerce(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}

static int mautoiso_round_iso_raw(int iso_raw)
{
    int index = raw2index_iso(iso_raw);
    iso_raw = codes_iso[index];
    return mautoiso_coerce(iso_raw, mautoiso_iso_min, mautoiso_iso_max);
}

static int mautoiso_target_iso(int bv, int reference_bv, int reference_iso_raw)
{
    int corrected_delta_bv = bv - reference_bv - mautoiso_ec;
    int iso_delta_raw = (corrected_delta_bv * 8 +
                         (corrected_delta_bv >= 0 ? 5 : -5)) / 10;
    int target_raw = reference_iso_raw - iso_delta_raw;

    target_raw = mautoiso_coerce(target_raw, mautoiso_iso_min, mautoiso_iso_max);
    return mautoiso_round_iso_raw(target_raw);
}

static void mautoiso_reset_reference(void)
{
    mautoiso_reference_bv = INT_MIN;
    last_bv = INT_MIN;
    last_ec = INT_MIN;
}

static void mautoiso_apply(void)
{
    if (!mautoiso_enabled || shooting_mode != SHOOTMODE_M)
    {
        mautoiso_reset_reference();
        return;
    }

    if (!lv && mautoiso_lv == 0)
        /* LiveView setting is intentionally independent; CBR handles mode. */
        ;

    if (lv && !mautoiso_lv)
        return;

    if (mautoiso_running)
        return;

    mautoiso_running = 1;

    int bv = get_bv();
    int now = get_seconds_clock() * 10;

    if (bv < -200 || bv > 200)
    {
        mautoiso_running = 0;
        return;
    }

    if (mautoiso_reference_bv == INT_MIN)
    {
        mautoiso_reference_bv = bv;
        mautoiso_reference_iso_raw = lens_info.iso_equiv_raw;
    }

    if (bv == last_bv && mautoiso_ec == last_ec)
    {
        mautoiso_running = 0;
        return;
    }

    if (mautoiso_delay > 0 && now - last_update_ms < mautoiso_delay)
    {
        mautoiso_running = 0;
        return;
    }

    int target_raw = mautoiso_target_iso(
        bv, mautoiso_reference_bv, mautoiso_reference_iso_raw);
    if (target_raw != lens_info.iso_equiv_raw)
        lens_set_rawiso(target_raw);

    last_bv = bv;
    last_ec = mautoiso_ec;
    last_update_ms = now;
    mautoiso_running = 0;
}

static unsigned int mautoiso_shoot_task(void)
{
    if (!mautoiso_enabled || shooting_mode != SHOOTMODE_M)
        mautoiso_reset_reference();
    else if (!mautoiso_running)
        task_create("mautoiso_apply", 0x1c, 0x1000, mautoiso_apply, NULL);

    return 0;
}

static unsigned int mautoiso_meter_task(void)
{
    mautoiso_apply();
    return 0;
}

static MENU_UPDATE_FUNC(mautoiso_iso_min_upd)
{
    MENU_SET_VALUE("%d", raw2iso(mautoiso_iso_min));
}

static MENU_SELECT_FUNC(mautoiso_iso_min_set)
{
    mautoiso_iso_min += delta * 3;
    mautoiso_iso_min = mautoiso_coerce(mautoiso_iso_min, ISO_100, mautoiso_iso_max);
}

static MENU_UPDATE_FUNC(mautoiso_iso_max_upd)
{
    MENU_SET_VALUE("%d", raw2iso(mautoiso_iso_max));
}

static MENU_SELECT_FUNC(mautoiso_iso_max_set)
{
    mautoiso_iso_max += delta * 3;
    mautoiso_iso_max = mautoiso_coerce(mautoiso_iso_max, mautoiso_iso_min, ISO_12800);
}

static MENU_UPDATE_FUNC(mautoiso_ec_upd)
{
    MENU_SET_VALUE("%s%d.%d EV", FMT_FIXEDPOINT1S(mautoiso_ec));
}

static MENU_SELECT_FUNC(mautoiso_ec_set)
{
    mautoiso_ec = mautoiso_coerce(mautoiso_ec + delta * 5, -50, 50);
}

static MENU_UPDATE_FUNC(mautoiso_delay_upd)
{
    MENU_SET_VALUE("%d.%d s", mautoiso_delay / 10, mautoiso_delay % 10);
}

static MENU_SELECT_FUNC(mautoiso_delay_set)
{
    mautoiso_delay = mautoiso_coerce(mautoiso_delay + delta, 0, 100);
}

static struct menu_entry mautoiso_menu[] =
{
    {
        .name = "Manual Auto ISO",
        .priv = &mautoiso_enabled,
        .max = 1,
        .depends_on = DEP_M_MODE,
        .help = "Automatically choose ISO while in Manual mode.",
        .help2 = "Metering changes update ISO; shutter and aperture remain unchanged.",
        .children = (struct menu_entry[]) {
            {
                .name = "Use in LiveView",
                .priv = &mautoiso_lv,
                .max = 1,
            },
            {
                .name = "Minimum ISO",
                .update = mautoiso_iso_min_upd,
                .select = mautoiso_iso_min_set,
                .icon_type = IT_DICE,
            },
            {
                .name = "Maximum ISO",
                .update = mautoiso_iso_max_upd,
                .select = mautoiso_iso_max_set,
                .icon_type = IT_DICE,
            },
            {
                .name = "Exposure compensation",
                .update = mautoiso_ec_upd,
                .select = mautoiso_ec_set,
                .icon_type = IT_DICE,
            },
            {
                .name = "Update delay",
                .update = mautoiso_delay_upd,
                .select = mautoiso_delay_set,
                .icon_type = IT_DICE,
            },
            MENU_EOL,
        }
    }
};

static unsigned int mautoiso_init(void)
{
    menu_add("Expo", mautoiso_menu, COUNT(mautoiso_menu));
    last_update_ms = get_seconds_clock() * 10;
    return 0;
}

static unsigned int mautoiso_deinit(void)
{
    mautoiso_running = 0;
    mautoiso_reset_reference();
    return 0;
}

MODULE_INFO_START()
    MODULE_INIT(mautoiso_init)
    MODULE_DEINIT(mautoiso_deinit)
MODULE_INFO_END()

MODULE_CBRS_START()
    MODULE_CBR(CBR_SHOOT_TASK, mautoiso_shoot_task, 0)
    MODULE_CBR(CBR_LIVEVIEW_CANON_METER, mautoiso_meter_task, 0)
MODULE_CBRS_END()

MODULE_CONFIGS_START()
    MODULE_CONFIG(mautoiso_enabled)
    MODULE_CONFIG(mautoiso_lv)
    MODULE_CONFIG(mautoiso_iso_min)
    MODULE_CONFIG(mautoiso_iso_max)
    MODULE_CONFIG(mautoiso_ec)
    MODULE_CONFIG(mautoiso_delay)
MODULE_CONFIGS_END()
