#include <zephyr/dfu/mcuboot.h>
#include <zephyr/drivers/adc.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/input/input.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>
#include <zboss_api.h>
#include <zb_nrf_platform.h>
#include <zigbee/zigbee_app_utils.h>
#include <zigbee/zigbee_error_handler.h>
#include <zigbee/zigbee_fota.h>
#include "door_control.h"

LOG_MODULE_REGISTER(bath_door);

#define SERVER ZB_ZCL_CLUSTER_SERVER_ROLE
#define MSEC_PER_MIN (SEC_PER_MIN * MSEC_PER_SEC)
#define MSEC_PER_HOUR (SEC_PER_HOUR * MSEC_PER_SEC)
#define IDLE_POLL_MS (60 * MSEC_PER_SEC)
#define ACTIVE_POLL_MS (2 * MSEC_PER_SEC)
#define ACTIVE_WINDOW_MS (2 * MSEC_PER_MIN)
#define REPLY_WINDOW_MS (8 * MSEC_PER_SEC)
#define VOLTAGE_SETTLE_MS (5 * MSEC_PER_SEC)
#define VOLTAGE_SAMPLES 8

BUILD_ASSERT(ZB_MILLISECONDS_TO_BEACON_INTERVAL(30 * MSEC_PER_MIN) < ZB_HALF_MAX_TIME_VAL);

static const struct gpio_dt_spec contact = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), contact_gpios);
static const struct adc_dt_spec supply = ADC_DT_SPEC_GET(DT_PATH(zephyr_user));
static struct gpio_callback contact_irq;
static atomic_t stack_ready;
static zb_bufid_t deferred_start;
static bool resetting;
static bool wait_for_pairing;
static zb_uint8_t zcl_version = ZB_ZCL_VERSION, power_source = 3;
static zb_char_t manufacturer[] = "\x03" "DIY";
static zb_char_t model[] = "\x0c" "BathDoor-E73";
static zb_char_t firmware[17];
static zb_bool_t closed, out_of_service;
static zb_uint8_t status_flags;
static zb_uint8_t battery_voltage = ZB_ZCL_POWER_CONFIG_BATTERY_VOLTAGE_INVALID;

ZB_ZCL_START_DECLARE_ATTRIB_LIST(basic_attrs)
	ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_BASIC_ZCL_VERSION_ID, &zcl_version)
	ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, manufacturer)
	ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, model)
	ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_BASIC_POWER_SOURCE_ID, &power_source)
	ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_BASIC_SW_BUILD_ID, firmware)
ZB_ZCL_FINISH_DECLARE_ATTRIB_LIST;

ZB_ZCL_DECLARE_BINARY_INPUT_ATTRIB_LIST(input_attrs, &out_of_service, &closed, &status_flags);
ZB_ZCL_START_DECLARE_ATTRIB_LIST(power_attrs)
	{ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID, ZB_ZCL_ATTR_TYPE_U8,
	 ZB_ZCL_ATTR_ACCESS_READ_ONLY | ZB_ZCL_ATTR_ACCESS_REPORTING,
	 ZB_ZCL_NON_MANUFACTURER_SPECIFIC, &battery_voltage},
ZB_ZCL_FINISH_DECLARE_ATTRIB_LIST;
static zb_zcl_cluster_desc_t clusters[] = {
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_BASIC, ARRAY_SIZE(basic_attrs), basic_attrs,
			    SERVER, ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_BINARY_INPUT, ARRAY_SIZE(input_attrs), input_attrs,
			    SERVER, ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_POWER_CONFIG, ARRAY_SIZE(power_attrs), power_attrs,
			    SERVER, ZB_ZCL_MANUF_CODE_INVALID),
	{DOOR_CLUSTER, ARRAY_SIZE(door_attrs), door_attrs, SERVER, DOOR_MANUFACTURER, door_cluster_init},
};
ZB_DECLARE_SIMPLE_DESC(4, 0);
static ZB_AF_SIMPLE_DESC_TYPE(4, 0) desc = {
	CONTACT_EP, ZB_AF_HA_PROFILE_ID, ZB_HA_SIMPLE_SENSOR_DEVICE_ID, 0, 0, 4, 0,
	{ZB_ZCL_CLUSTER_ID_BASIC, ZB_ZCL_CLUSTER_ID_BINARY_INPUT, ZB_ZCL_CLUSTER_ID_POWER_CONFIG,
	 DOOR_CLUSTER}
};
ZBOSS_DEVICE_DECLARE_REPORTING_CTX(reports, ZB_ZCL_BINARY_INPUT_REPORT_ATTR_COUNT + 1 + DOOR_REPORT_COUNT);
ZB_AF_DECLARE_ENDPOINT_DESC(contact_ep, CONTACT_EP, ZB_AF_HA_PROFILE_ID, 0, NULL,
	ARRAY_SIZE(clusters), clusters, (zb_af_simple_desc_1_1_t *)&desc,
	ARRAY_SIZE(reports), reports, 0, NULL);
extern zb_af_endpoint_desc_t zigbee_fota_client_ep;
ZBOSS_DECLARE_DEVICE_CTX_2_EP(door_ctx, contact_ep, zigbee_fota_client_ep);

/* Only the Zigbee thread touches the rejoin state and its alarms. */
static int64_t disconnected_at = -1;
static int64_t last_attempt;
static uint32_t initial_delay_ms;

static void retry_join(zb_cb_param_t unused);

/* Keep the SDK's ten-minute safeguard for a stalled steering operation. */
static void steering_timeout(zb_cb_param_t buf)
{
	if (disconnected_at < 0 || !zigbee_network_join_commissioning_active()) {
		if (buf != ZB_UNDEFINED_BUFFER) {
			zb_buf_free(buf);
		}
		return;
	}
	if (buf == ZB_UNDEFINED_BUFFER) {
		zb_buf_get_out_delayed(steering_timeout);
	} else {
		bdb_cancel_joining(buf);
	}
}

static void stop_retries(void)
{
	disconnected_at = -1;
	ZB_SCHEDULE_APP_ALARM_CANCEL(retry_join, ZB_ALARM_ANY_PARAM);
	ZB_SCHEDULE_APP_ALARM_CANCEL(steering_timeout, ZB_ALARM_ANY_PARAM);
}

static void schedule_retry(void)
{
	int64_t now = k_uptime_get();
	if (disconnected_at < 0) {
		disconnected_at = now;
		last_attempt = now;
		initial_delay_ms = MSEC_PER_SEC;
	}
	int64_t elapsed = now - disconnected_at;
	uint32_t delay;

	/* Match Nordic's exponential backoff, then send one attempt per interval.
	 * Clip the last wait in each phase so we retry at the boundary.
	 */
	if (elapsed < 3 * MSEC_PER_MIN) {
		delay = MIN(initial_delay_ms, 3 * MSEC_PER_MIN - elapsed);
		initial_delay_ms = MIN(2 * initial_delay_ms, 3 * MSEC_PER_MIN);
	} else {
		/* Count time spent scanning toward the interval between attempts. */
		int64_t next;
		if (elapsed < 30 * MSEC_PER_MIN) {
			next = MIN(last_attempt + MSEC_PER_MIN, disconnected_at + 30 * MSEC_PER_MIN);
		} else if (elapsed < 6 * MSEC_PER_HOUR) {
			next = MIN(last_attempt + 5 * MSEC_PER_MIN, disconnected_at + 6 * MSEC_PER_HOUR);
		} else {
			next = last_attempt + 30 * MSEC_PER_MIN;
		}
		delay = MAX(next - now, 1);
	}
	ZB_SCHEDULE_APP_ALARM_CANCEL(retry_join, ZB_ALARM_ANY_PARAM);
	ZB_ERROR_CHECK(ZB_SCHEDULE_APP_ALARM(retry_join, 0,
					   ZB_MILLISECONDS_TO_BEACON_INTERVAL(delay)));
}

static void retry_join(zb_cb_param_t unused)
{
	if (disconnected_at < 0 || resetting || wait_for_pairing || zb_bdb_is_factory_new() ||
	    zigbee_network_join_commissioning_active()) {
		return;
	}
	ZB_SCHEDULE_APP_ALARM_CANCEL(retry_join, ZB_ALARM_ANY_PARAM);
	last_attempt = k_uptime_get();
	if (!bdb_start_top_level_commissioning(ZB_BDB_NETWORK_STEERING_ONLY)) {
		schedule_retry();
		return;
	}
	zigbee_network_join_commissioning_set_active(true);
	ZB_ERROR_CHECK(ZB_SCHEDULE_APP_ALARM(steering_timeout, ZB_UNDEFINED_BUFFER,
					   ZB_MILLISECONDS_TO_BEACON_INTERVAL(10 * MSEC_PER_MIN)));
}

/* Only the Zigbee thread changes polling. A parent can discard queued
 * commands well before the next idle poll. Stay reachable during setup.
 */
static int64_t active_poll_until;

static void open_poll_window(int64_t duration_ms)
{
	/* OTA blocks extend the deadline without restarting the poll timer. */
	if (!active_poll_until) {
		zb_zdo_pim_set_long_poll_interval(ACTIVE_POLL_MS);
	}
	active_poll_until = MAX(active_poll_until, k_uptime_get() + duration_ms);
}

static bool restore_pending;

static void start_active_window(void)
{
	open_poll_window(ACTIVE_WINDOW_MS);
	door_check_in(restore_pending ? DOOR_RESTORE : DOOR_ACTIVE);
	restore_pending = false;
}

static void read_contact(zb_cb_param_t unused)
{
	int level = gpio_pin_get_dt(&contact);
	if (level >= 0 && level != closed) {
		if (ZB_JOINED() && disconnected_at < 0 && !resetting) {
			open_poll_window(REPLY_WINDOW_MS);
		}
		zb_uint8_t value = level != 0;
		ZB_ZCL_SET_ATTRIBUTE(CONTACT_EP, ZB_ZCL_CLUSTER_ID_BINARY_INPUT, SERVER,
			ZB_ZCL_ATTR_BINARY_INPUT_PRESENT_VALUE_ID, &value, ZB_FALSE);
		retry_join(0);
	}
}

static void queue_read(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(contact_work, queue_read);

static void queue_read(struct k_work *work)
{
	if (atomic_get(&stack_ready) && zigbee_schedule_callback(read_contact, 0) != RET_OK) {
		k_work_reschedule(&contact_work, K_MSEC(50));
	}
}

static void contact_changed(const struct device *dev, struct gpio_callback *cb, uint32_t pins)
{
	k_work_reschedule(&contact_work, K_MSEC(10));
}

static bool read_voltage(zb_uint8_t *value)
{
	int16_t raw[VOLTAGE_SAMPLES];
	const struct adc_sequence_options options = {
		.extra_samplings = ARRAY_SIZE(raw) - 1,
	};
	struct adc_sequence seq = {
		.options = &options,
		.buffer = raw,
		.buffer_size = sizeof(raw),
	};

	if (adc_sequence_init_dt(&supply, &seq) != 0 || adc_read_dt(&supply, &seq) != 0) {
		return false;
	}

	/* Sort the short burst in place. Round to Zigbee units only after filtering. */
	for (size_t i = 1; i < ARRAY_SIZE(raw); i++) {
		int16_t sample = raw[i];
		size_t j = i;
		while (j > 0 && raw[j - 1] > sample) {
			raw[j] = raw[j - 1];
			j--;
		}
		raw[j] = sample;
	}

	const size_t mid = ARRAY_SIZE(raw) / 2;
	int32_t mv = DIV_ROUND_CLOSEST(raw[mid - 1] + raw[mid], 2);
	if (adc_raw_to_millivolts_dt(&supply, &mv) != 0 || mv <= 0) {
		return false;
	}
	*value = DIV_ROUND_CLOSEST(mv, 100);
	return true;
}

static bool voltage_pending;
static int64_t voltage_ready_at;

/* The stack can still poll autonomously. Avoid our own fast-poll windows
 * and let the supply recover before sampling on a subsequent health tick.
 */
static void refresh_voltage_if_idle(void)
{
	if (!voltage_pending || active_poll_until || k_uptime_get() < voltage_ready_at ||
	    !ZB_JOINED() || disconnected_at >= 0 || resetting || door_power_pending()) {
		return;
	}

	voltage_pending = false;
	zb_uint8_t value;
	if (read_voltage(&value)) {
		ZB_ZCL_SET_ATTRIBUTE(CONTACT_EP, ZB_ZCL_CLUSTER_ID_POWER_CONFIG, SERVER,
			ZB_ZCL_ATTR_POWER_CONFIG_BATTERY_VOLTAGE_ID, &value, ZB_FALSE);
	}
}

static void queue_check_in(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(check_in_work, queue_check_in);

static void hourly_check_in(zb_cb_param_t unused)
{
	if (!ZB_JOINED() || disconnected_at >= 0 || resetting) {
		return;
	}

	voltage_pending = true;
	refresh_voltage_if_idle();
	/* A busy radio or ADC error must never delay a queued HA command. */
	open_poll_window(REPLY_WINDOW_MS);
	door_check_in(DOOR_REPLY);
	k_work_reschedule(&check_in_work, K_HOURS(1));
}

static void queue_check_in(struct k_work *work)
{
	if (zigbee_schedule_callback(hourly_check_in, 0) != RET_OK) {
		k_work_reschedule(&check_in_work, K_MSEC(50));
	}
}

/* Only a callback that actually executes on the Zigbee thread can feed the
 * watchdog. Keep checking while unpaired or offline, independent of RF traffic.
 */
static const struct device *const watchdog = DEVICE_DT_GET(DT_NODELABEL(wdt0));
static int watchdog_channel;
static void queue_health_check(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(health_work, queue_health_check);

static void health_check(zb_cb_param_t unused)
{
	/* Reuse this wakeup instead of scheduling a separate expiry alarm. */
	if (active_poll_until && k_uptime_get() >= active_poll_until) {
		active_poll_until = 0;
		if (ZB_JOINED()) {
			zb_zdo_pim_set_long_poll_interval(IDLE_POLL_MS);
			voltage_ready_at = k_uptime_get() + VOLTAGE_SETTLE_MS;
		}
	}
	refresh_voltage_if_idle();
	door_update_uptime();
	/* A missing TX completion can strand a write even with a live scheduler. */
	if (!door_power_pending()) {
		wdt_feed(watchdog, watchdog_channel);
	}
	k_work_reschedule(&health_work, K_SECONDS(15));
}

static void queue_health_check(struct k_work *work)
{
	if (zigbee_schedule_callback(health_check, 0) != RET_OK) {
		k_work_reschedule(&health_work, K_SECONDS(1));
	}
}

static void resume_startup(void)
{
	zigbee_default_signal_handler(deferred_start);
	zb_buf_free(deferred_start);
	deferred_start = 0;
}

void door_power_ready(void)
{
	atomic_set(&stack_ready, 1);
	k_work_reschedule(&health_work, K_NO_WAIT);
	if (!zb_bdb_is_factory_new()) {
		resume_startup();
	}
}

static void button_action(zb_cb_param_t reset)
{
	static int64_t first_tap;
	static unsigned int taps;

	if (resetting) {
		return;
	}
	if (deferred_start) {
		if (!reset) {
			resume_startup();
		}
		return;
	}
	if (reset) {
		taps = 0;
		resetting = true;
		stop_retries();
		zigbee_network_rejoin_abort();
		zb_bdb_reset_via_local_action(0);
		return;
	}
	/* Restore reachability without erasing pairing if the new level is too low. */
	int64_t now = k_uptime_get();
	if (!taps || now - first_tap > 2000) {
		first_tap = now;
		taps = 0;
	}
	if (++taps == 3) {
		restore_pending = true;
		taps = 0;
		door_default_power();
	}
	if (disconnected_at >= 0) {
		retry_join(0);
	} else if (ZB_JOINED()) {
		start_active_window();
	} else {
		wait_for_pairing = false;
		if (zb_bdb_is_factory_new()) {
			if (bdb_start_top_level_commissioning(ZB_BDB_NETWORK_STEERING_ONLY)) {
				zigbee_network_join_commissioning_set_active(true);
			}
		} else {
			user_input_indicate();
		}
	}
}

static void queue_button(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(join_work, queue_button);
static K_WORK_DELAYABLE_DEFINE(reset_work, queue_button);

static void queue_button(struct k_work *work)
{
	struct k_work_delayable *request = k_work_delayable_from_work(work);
	if (!atomic_get(&stack_ready) ||
	    zigbee_schedule_callback(button_action, request == &reset_work) != RET_OK) {
		k_work_reschedule(request, K_MSEC(50));
	}
}

static void button_event(struct input_event *event, void *user_data)
{
	if (event->value) {
		k_work_reschedule(event->code == INPUT_KEY_CONNECT ? &join_work : &reset_work,
				  K_NO_WAIT);
	}
}

INPUT_CALLBACK_DEFINE(DEVICE_DT_GET(DT_NODELABEL(button_gestures)), button_event, NULL);

static void ota_event(const struct zigbee_fota_evt *event)
{
	if (event->id == ZIGBEE_FOTA_EVT_FINISHED) {
		sys_reboot(SYS_REBOOT_COLD);
	}
}

static void device_command(zb_cb_param_t param)
{
	zb_bufid_t buf = (zb_bufid_t)param;
	zb_zcl_device_callback_param_t *cb = ZB_BUF_GET_PARAM(buf, zb_zcl_device_callback_param_t);
	if (cb->device_cb_id == ZB_ZCL_OTA_UPGRADE_VALUE_CB_ID) {
		if (ZB_JOINED()) {
			open_poll_window(ACTIVE_WINDOW_MS);
		}
		zigbee_fota_zcl_cb(buf);
	} else {
		cb->status = RET_NOT_IMPLEMENTED;
	}
}

void zboss_signal_handler(zb_cb_param_t param)
{
	zb_bufid_t buf = (zb_bufid_t)param;
	zb_zdo_app_signal_hdr_t *header;
	zb_zdo_app_signal_type_t sig = zb_get_app_signal(buf, &header);
	zb_ret_t result = ZB_GET_APP_SIGNAL_STATUS(buf);

	zigbee_fota_signal_handler(buf);
	if (sig == ZB_ZDO_SIGNAL_SKIP_STARTUP) {
		/* Nordic KRKNWK-22734. Only cancel the stack's periodic diagnostic alarm. */
		(void)ZB_SCHEDULE_APP_ALARM_CANCEL(zb_diag_core_watchdog, ZB_ALARM_ANY_PARAM);
		/* Resume after per-channel TX setup, and a tap for factory-new units. */
		deferred_start = buf;
		door_apply_startup_power();
		return;
	}
	bool left = sig == ZB_ZDO_SIGNAL_LEAVE && result == RET_OK;
	bool reset_leave = left &&
		ZB_ZDO_SIGNAL_GET_PARAMS(header, zb_zdo_signal_leave_params_t)->leave_type ==
		ZB_NWK_LEAVE_TYPE_RESET;
	bool join_result = sig == ZB_BDB_SIGNAL_DEVICE_REBOOT ||
		sig == ZB_BDB_SIGNAL_TC_REJOIN_DONE || sig == ZB_BDB_SIGNAL_STEERING;
	bool failed = (join_result && result != RET_OK) || sig == ZB_BDB_SIGNAL_STEERING_CANCELLED;
	if (sig == ZB_ZDO_SIGNAL_LEAVE && (resetting || reset_leave)) {
		resetting = false;
		wait_for_pairing = result == RET_OK;
		if (wait_for_pairing) {
			restore_pending = false;
			door_default_power();
		}
		stop_retries();
		zigbee_network_rejoin_abort();
		voltage_pending = false;
		k_work_cancel_delayable(&check_in_work);
	} else if ((left || failed) && !resetting && !wait_for_pairing &&
		   !deferred_start && !zb_bdb_is_factory_new()) {
		/* The default handler would start a second, time-limited retry loop.
		 * Leave factory-new commissioning to it, but own saved-network retries.
		 */
		ZB_SCHEDULE_APP_ALARM_CANCEL(steering_timeout, ZB_ALARM_ANY_PARAM);
		zigbee_network_join_commissioning_set_active(false);
		schedule_retry();
	} else if ((!resetting && !wait_for_pairing) || sig == ZB_COMMON_SIGNAL_CAN_SLEEP) {
		zigbee_default_signal_handler(buf);
	}
	if (result == RET_OK && (sig == ZB_BDB_SIGNAL_DEVICE_FIRST_START || join_result)) {
		stop_retries();
		read_contact(0);
		if (ZB_JOINED()) {
			/* ZBOSS restores its default poll interval during joining. */
			active_poll_until = 0;
			start_active_window();
			/* The contact may have changed while reports could not be delivered. */
			zb_zcl_mark_attr_for_reporting(CONTACT_EP, ZB_ZCL_CLUSTER_ID_BINARY_INPUT,
						       SERVER, ZB_ZCL_ATTR_BINARY_INPUT_PRESENT_VALUE_ID);
			voltage_pending = true;
			k_work_reschedule(&check_in_work, K_HOURS(1));
			door_update_uptime();
			door_report_diagnostics();
			if (!boot_is_img_confirmed()) {
				boot_write_img_confirmed();
			}
		}
	}
	if (buf) {
		zb_buf_free(buf);
	}
}

static int init_inputs(void)
{
	if (!adc_is_ready_dt(&supply) || adc_channel_setup_dt(&supply) < 0 ||
	    !device_is_ready(DEVICE_DT_GET(DT_NODELABEL(button_gestures)))) {
		return -ENODEV;
	}
	if (!gpio_is_ready_dt(&contact) || gpio_pin_configure_dt(&contact, GPIO_INPUT) < 0) {
		return -ENODEV;
	}
	if (gpio_add_callback(contact.port, &contact_irq) < 0) {
		return -EIO;
	}
	if (gpio_pin_interrupt_configure_dt(&contact, GPIO_INT_EDGE_BOTH) < 0) {
		gpio_remove_callback(contact.port, &contact_irq);
		return -EIO;
	}
	int level = gpio_pin_get_dt(&contact);
	if (level < 0) {
		gpio_pin_interrupt_configure_dt(&contact, GPIO_INT_DISABLE);
		gpio_remove_callback(contact.port, &contact_irq);
		return level;
	}
	closed = level != 0;
	return 0;
}

int main(void)
{
	const struct wdt_timeout_cfg timeout = {
		.window.max = 60000,
		.flags = WDT_FLAG_RESET_SOC,
	};
	if (!device_is_ready(watchdog) ||
	    (watchdog_channel = wdt_install_timeout(watchdog, &timeout)) < 0 ||
	    wdt_setup(watchdog, WDT_OPT_PAUSE_HALTED_BY_DBG) != 0) {
		k_sleep(K_SECONDS(30));
		sys_reboot(SYS_REBOOT_COLD);
	}
	gpio_init_callback(&contact_irq, contact_changed, BIT(contact.pin));
	for (int attempt = 0; door_control_init() || init_inputs(); ++attempt) {
		if (attempt == 3) {
			/* Leave the watchdog armed to bound the restart rate. */
			k_sleep(K_FOREVER);
		}
		k_sleep(K_SECONDS(1 << attempt));
	}
	/* Seed the attribute before commissioning or saved-network rejoin. */
	read_voltage(&battery_voltage);
	BUILD_ASSERT(sizeof(CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION) <= sizeof(firmware));
	ZB_ZCL_SET_STRING_VAL(firmware, CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION,
			      sizeof(CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION) - 1);
	ZB_AF_REGISTER_DEVICE_CTX(&door_ctx);
	if (zigbee_fota_init(ota_event) != 0) {
		k_sleep(K_FOREVER);
	}
	ZB_ZCL_REGISTER_DEVICE_CB(device_command);
	zigbee_configure_sleepy_behavior(true);
	zigbee_enable();
	return 0;
}
