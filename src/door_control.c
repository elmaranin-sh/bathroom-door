#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/reboot.h>
#include <zigbee/zigbee_settings_subsys.h>
#include <zigbee/zigbee_error_handler.h>
#include "door_control.h"

LOG_MODULE_DECLARE(bath_door);

#define POWER_KEY "door/tx"
#define SERVER ZB_ZCL_CLUSTER_SERVER_ROLE
#define READ_REPORT (ZB_ZCL_ATTR_ACCESS_READ_ONLY | ZB_ZCL_ATTR_ACCESS_REPORTING)

enum { TX_DBM, UPTIME_SECONDS, RESET_REASON, CHECK_IN };
enum { POWER_OR_BROWNOUT, WATCHDOG, SOFTWARE, LOCKUP, PIN, OTHER, UNKNOWN };

static zb_int8_t requested_dbm;
static zb_uint32_t uptime;
static zb_uint8_t reason = UNKNOWN;
static zb_uint8_t check_in;
static int64_t restore_guard_until;

ZB_ZCL_START_DECLARE_ATTRIB_LIST(door_attrs)
	ZB_ZCL_SET_MANUF_SPEC_ATTR_DESC(TX_DBM, ZB_ZCL_ATTR_TYPE_S8,
		ZB_ZCL_ATTR_ACCESS_READ_WRITE | ZB_ZCL_ATTR_ACCESS_REPORTING,
		DOOR_MANUFACTURER, &requested_dbm)
	ZB_ZCL_SET_MANUF_SPEC_ATTR_DESC(UPTIME_SECONDS, ZB_ZCL_ATTR_TYPE_U32,
		READ_REPORT, DOOR_MANUFACTURER, &uptime)
	ZB_ZCL_SET_MANUF_SPEC_ATTR_DESC(RESET_REASON, ZB_ZCL_ATTR_TYPE_8BIT_ENUM,
		READ_REPORT, DOOR_MANUFACTURER, &reason)
	ZB_ZCL_SET_MANUF_SPEC_ATTR_DESC(CHECK_IN, ZB_ZCL_ATTR_TYPE_U8,
		ZB_ZCL_ATTR_ACCESS_READ_ONLY, DOOR_MANUFACTURER, &check_in)
ZB_ZCL_FINISH_DECLARE_ATTRIB_LIST;

static bool valid_power(int dbm)
{
	return dbm >= -8 && dbm <= 8 && dbm % 4 == 0;
}

static void mark(zb_uint16_t attr)
{
	if (ZB_JOINED()) {
		zb_zcl_mark_attr_for_reporting_manuf(CONTACT_EP, DOOR_CLUSTER, SERVER, attr,
						    DOOR_MANUFACTURER);
	}
}

void door_report_diagnostics(void)
{
	for (int i = 0; i < DOOR_REPORT_COUNT; ++i) {
		mark(i);
	}
}

void door_check_in(enum door_window window)
{
	if (window == DOOR_RESTORE) {
		/* A write triggered by either of the first two taps may still be in transit. */
		restore_guard_until = k_uptime_get() + 15 * MSEC_PER_SEC;
	}
	check_in = window;

	/* Use the existing diagnostic binding even after OTA, without requiring
	 * a new Configure Reporting request to reach a sleeping device.
	 */
	zb_bufid_t buf = zb_buf_get_out();
	if (buf == ZB_UNDEFINED_BUFFER) {
		return;
	}
	zb_uint8_t *ptr = ZB_ZCL_START_PACKET(buf);
	ZB_ZCL_CONSTRUCT_GENERAL_COMMAND_REQ_FRAME_CONTROL_A(ptr, ZB_ZCL_FRAME_DIRECTION_TO_CLI,
		ZB_ZCL_MANUFACTURER_SPECIFIC, ZB_ZCL_DISABLE_DEFAULT_RESPONSE);
	ZB_ZCL_CONSTRUCT_COMMAND_HEADER_EXT(ptr, ZB_ZCL_GET_SEQ_NUM(), ZB_TRUE,
		DOOR_MANUFACTURER, ZB_ZCL_CMD_REPORT_ATTRIB);
	ZB_ZCL_PACKET_PUT_DATA16_VAL(ptr, CHECK_IN);
	ZB_ZCL_PACKET_PUT_DATA8(ptr, ZB_ZCL_ATTR_TYPE_U8);
	ZB_ZCL_PACKET_PUT_DATA8(ptr, check_in);
	zb_addr_u destination = {0};
	ZB_ZCL_FINISH_N_SEND_PACKET(buf, ptr, destination, ZB_APS_ADDR_MODE_DST_ADDR_ENDP_NOT_PRESENT,
		0, CONTACT_EP, ZB_AF_HA_PROFILE_ID, DOOR_CLUSTER, NULL);
}

void door_update_uptime(void)
{
	zb_uint32_t seconds = k_uptime_get() / MSEC_PER_SEC;
	if (ZB_JOINED()) {
		zb_zcl_set_attr_val_manuf(CONTACT_EP, DOOR_CLUSTER, SERVER, UPTIME_SECONDS,
					  DOOR_MANUFACTURER, (zb_uint8_t *)&seconds, ZB_FALSE);
	} else {
		uptime = seconds;
	}
}

int door_control_init(void)
{
	int err = zigbee_settings_backend_init();
	if (err) {
		return err;
	}
	zb_int8_t saved;
	ssize_t len = settings_load_one(POWER_KEY, &saved, sizeof(saved));
	if (len < 0 && len != -ENOENT) {
		return len;
	}
	requested_dbm = len == sizeof(saved) && valid_power(saved) ? saved : 0;

	uint32_t flags;
	if (reason == UNKNOWN && hwinfo_get_reset_cause(&flags) == 0) {
		/* RESETREAS has no distinct brownout flag on the nRF52840. */
		if (flags & RESET_WATCHDOG) {
			reason = WATCHDOG;
		} else if (flags & RESET_CPU_LOCKUP) {
			reason = LOCKUP;
		} else if (flags & RESET_SOFTWARE) {
			reason = SOFTWARE;
		} else if (flags & RESET_PIN) {
			reason = PIN;
		} else {
			reason = flags ? OTHER : POWER_OR_BROWNOUT;
		}
		hwinfo_clear_reset_cause();
	}

	return 0;
}

/* Serialize all 16 channel updates through one ZBOSS buffer. Do not start
 * commissioning until the configured scan channels have the same limit.
 */
static zb_int8_t saved_dbm;
static bool starting, applying;
static uint8_t attempts;
static void apply_power(zb_cb_param_t unused);
static void channel_done(zb_cb_param_t buf);

bool door_power_pending(void)
{
	return applying;
}

static void power_failed(void)
{
	if (++attempts < 3) {
		ZB_ERROR_CHECK(ZB_SCHEDULE_APP_ALARM(apply_power, 0, ZB_TIME_ONE_SECOND));
		return;
	}
	/* The radio may have a mixture of channel settings. Reload the last
	 * committed set on reboot. Avoid an immediate reboot loop on startup.
	 */
	if (!starting) {
		sys_reboot(SYS_REBOOT_COLD);
	}
	/* During startup the independent watchdog bounds a stalled setup. */
}

static void apply_channel(zb_cb_param_t buf, unsigned int channel)
{
	while (channel <= 26 && !(CONFIG_ZIGBEE_CHANNEL_MASK & BIT(channel))) {
		++channel;
	}
	if (channel > 26) {
		zb_buf_free(buf);
		if (requested_dbm != saved_dbm &&
		    settings_save_one(POWER_KEY, &requested_dbm, sizeof(requested_dbm)) != 0) {
			power_failed();
			return;
		}
		saved_dbm = requested_dbm;
		applying = false;
		if (starting) {
			starting = false;
			door_power_ready();
		} else {
			mark(TX_DBM);
		}
		return;
	}

	zb_tx_power_params_t *params = zb_buf_initial_alloc(buf, sizeof(*params));
	params->page = ZB_CHANNEL_PAGE0_2_4_GHZ;
	params->channel = channel;
	params->tx_power = requested_dbm;
	params->cb = channel_done;
	if (ZB_SCHEDULE_APP_CALLBACK(zb_set_tx_power_async, buf) != RET_OK) {
		zb_buf_free(buf);
		power_failed();
	}
}

static void channel_done(zb_cb_param_t buf)
{
	zb_tx_power_params_t *params = zb_buf_begin(buf);
	if (params->status != RET_OK) {
		zb_buf_free(buf);
		power_failed();
	} else {
		/* A local restore can supersede an in-flight write. */
		apply_channel(buf, params->tx_power == requested_dbm ? params->channel + 1 : 11);
	}
}

static void apply_power(zb_cb_param_t unused)
{
	zb_bufid_t buf = zb_buf_get_out();
	if (buf == ZB_UNDEFINED_BUFFER) {
		power_failed();
		return;
	}
	apply_channel(buf, 11);
}

void door_apply_startup_power(void)
{
	saved_dbm = requested_dbm;
	starting = true;
	applying = true;
	apply_power(0);
}

static void request_update(void)
{
	if (!applying) {
		applying = true;
		attempts = 0;
		ZB_ERROR_CHECK(ZB_SCHEDULE_APP_CALLBACK(apply_power, 0));
	}
}

void door_default_power(void)
{
	if (requested_dbm != 0 || saved_dbm != 0) {
		requested_dbm = 0;
		request_update();
	}
}

static zb_ret_t check_value(zb_uint16_t attr, zb_uint8_t ep, zb_uint8_t *value)
{
	if (attr == TX_DBM && (applying || !valid_power((zb_int8_t)*value) ||
			       (*value != 0 && k_uptime_get() < restore_guard_until))) {
		/* RET_OUT_OF_RANGE maps to a successful write in this ZBOSS version. */
		return RET_ERROR;
	}
	return RET_OK;
}

static void before_write(zb_uint8_t ep, zb_uint16_t attr, zb_uint8_t *value, zb_uint16_t manufacturer)
{
	if (attr == TX_DBM && (zb_int8_t)*value != requested_dbm) {
		/* ZBOSS copies the new value after returning from this hook. */
		request_update();
	}
}

void door_cluster_init(void)
{
	ZB_ERROR_CHECK(zb_zcl_add_cluster_handlers(DOOR_CLUSTER, SERVER, check_value,
						  before_write, NULL));
}
