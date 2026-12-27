#pragma once

#include <zboss_api.h>

#define CONTACT_EP 1
#define DOOR_CLUSTER 0xfc44
#define DOOR_MANUFACTURER CONFIG_ZIGBEE_FOTA_MANUFACTURER_ID
#define DOOR_REPORT_COUNT 3
enum door_window { DOOR_RESTORE, DOOR_REPLY, DOOR_ACTIVE };

/* Also reserve the check-in, cluster revision and end marker. */
extern zb_zcl_attr_t door_attrs[DOOR_REPORT_COUNT + 3];
void door_cluster_init(void);
int door_control_init(void);
void door_apply_startup_power(void);
bool door_power_pending(void);
void door_power_ready(void);
void door_default_power(void);
void door_update_uptime(void);
void door_report_diagnostics(void);
void door_check_in(enum door_window window);
