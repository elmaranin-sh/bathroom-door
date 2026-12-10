#include <zephyr/dfu/mcuboot.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/reboot.h>
#include <zboss_api.h>
#include <zb_nrf_platform.h>
#include <zigbee/zigbee_app_utils.h>
#include <zigbee/zigbee_fota.h>

#define CONTACT_EP 1
#define SERVER ZB_ZCL_CLUSTER_SERVER_ROLE

static const struct gpio_dt_spec contact = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), contact_gpios);
static struct gpio_callback contact_irq;
static atomic_t stack_ready;
static zb_uint8_t zcl_version = ZB_ZCL_VERSION, power_source = 3;
static zb_char_t manufacturer[] = "\x03" "DIY";
static zb_char_t model[] = "\x0c" "BathDoor-E73";
static zb_char_t firmware[17];
static zb_bool_t closed, out_of_service;
static zb_uint8_t status_flags;

ZB_ZCL_START_DECLARE_ATTRIB_LIST(basic_attrs)
	ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_BASIC_ZCL_VERSION_ID, &zcl_version)
	ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_BASIC_MANUFACTURER_NAME_ID, manufacturer)
	ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_BASIC_MODEL_IDENTIFIER_ID, model)
	ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_BASIC_POWER_SOURCE_ID, &power_source)
	ZB_ZCL_SET_ATTR_DESC(ZB_ZCL_ATTR_BASIC_SW_BUILD_ID, firmware)
ZB_ZCL_FINISH_DECLARE_ATTRIB_LIST;

ZB_ZCL_DECLARE_BINARY_INPUT_ATTRIB_LIST(input_attrs, &out_of_service, &closed, &status_flags);
static zb_zcl_cluster_desc_t clusters[] = {
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_BASIC, ARRAY_SIZE(basic_attrs), basic_attrs,
			    SERVER, ZB_ZCL_MANUF_CODE_INVALID),
	ZB_ZCL_CLUSTER_DESC(ZB_ZCL_CLUSTER_ID_BINARY_INPUT, ARRAY_SIZE(input_attrs), input_attrs,
			    SERVER, ZB_ZCL_MANUF_CODE_INVALID),
};
ZB_DECLARE_SIMPLE_DESC(2, 0);
static ZB_AF_SIMPLE_DESC_TYPE(2, 0) desc = {
	CONTACT_EP, ZB_AF_HA_PROFILE_ID, ZB_HA_SIMPLE_SENSOR_DEVICE_ID, 0, 0, 2, 0,
	{ZB_ZCL_CLUSTER_ID_BASIC, ZB_ZCL_CLUSTER_ID_BINARY_INPUT}
};
ZBOSS_DEVICE_DECLARE_REPORTING_CTX(reports, 2);
ZB_AF_DECLARE_ENDPOINT_DESC(contact_ep, CONTACT_EP, ZB_AF_HA_PROFILE_ID, 0, NULL,
	ARRAY_SIZE(clusters), clusters, (zb_af_simple_desc_1_1_t *)&desc,
	ARRAY_SIZE(reports), reports, 0, NULL);
extern zb_af_endpoint_desc_t zigbee_fota_client_ep;
ZBOSS_DECLARE_DEVICE_CTX_2_EP(door_ctx, contact_ep, zigbee_fota_client_ep);

static void read_contact(zb_cb_param_t unused)
{
	int level = gpio_pin_get_dt(&contact);
	if (level >= 0 && level != closed) {
		zb_uint8_t value = level != 0;
		ZB_ZCL_SET_ATTRIBUTE(CONTACT_EP, ZB_ZCL_CLUSTER_ID_BINARY_INPUT, SERVER,
			ZB_ZCL_ATTR_BINARY_INPUT_PRESENT_VALUE_ID, &value, ZB_FALSE);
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
	zigbee_default_signal_handler(buf);
	if (result == RET_OK && (sig == ZB_BDB_SIGNAL_DEVICE_FIRST_START ||
	    sig == ZB_BDB_SIGNAL_DEVICE_REBOOT || sig == ZB_BDB_SIGNAL_STEERING)) {
		atomic_set(&stack_ready, 1);
		read_contact(0);
		if (ZB_JOINED() && !boot_is_img_confirmed()) {
			boot_write_img_confirmed();
		}
	}
	if (buf) {
		zb_buf_free(buf);
	}
}

int main(void)
{
	if (!gpio_is_ready_dt(&contact) || gpio_pin_configure_dt(&contact, GPIO_INPUT) < 0) {
		return -ENODEV;
	}
	gpio_init_callback(&contact_irq, contact_changed, BIT(contact.pin));
	if (gpio_add_callback(contact.port, &contact_irq) < 0 ||
	    gpio_pin_interrupt_configure_dt(&contact, GPIO_INT_EDGE_BOTH) < 0) {
		return -EIO;
	}
	int level = gpio_pin_get_dt(&contact);
	if (level < 0) {
		return level;
	}
	closed = level != 0;
	BUILD_ASSERT(sizeof(CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION) <= sizeof(firmware));
	ZB_ZCL_SET_STRING_VAL(firmware, CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION,
			      sizeof(CONFIG_MCUBOOT_IMGTOOL_SIGN_VERSION) - 1);
	ZB_AF_REGISTER_DEVICE_CTX(&door_ctx);
	zigbee_fota_init(ota_event);
	ZB_ZCL_REGISTER_DEVICE_CB(device_command);
	zigbee_configure_sleepy_behavior(true);
	zb_zdo_pim_set_long_poll_interval(1000);
	zigbee_enable();
	return 0;
}
