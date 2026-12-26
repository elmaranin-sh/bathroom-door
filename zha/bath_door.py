"""ZHA v2 quirk for the DIY BathDoor-E73 door contact."""

import asyncio

from zha.application.platforms import AttrConfig, ClusterConfig, EntityCategory
from zha.application.platforms.binary_sensor import BinaryInput
from zha.application.platforms.sensor import Battery, Sensor
from zhaquirks.builder import (
    PERCENTAGE,
    BinarySensorDeviceClass,
    EntityType,
    QuirkBuilder,
    SensorDeviceClass,
    SensorStateClass,
    UnitOfElectricPotential,
)
from zhaquirks.clusters import CustomCluster
import zigpy.types as t
from zigpy.zcl import (
    AttributeReadEvent,
    AttributeReportedEvent,
    AttributeUpdatedEvent,
    ReportingConfig,
)
from zigpy.zcl.clusters.general import Basic
from zigpy.zcl.clusters.general import BinaryInput as BinaryInputCluster
from zigpy.zcl.clusters.general import Ota, PowerConfiguration
from zigpy.zcl.foundation import BaseAttributeDefs, ZCLAttributeDef


class DoorControl(CustomCluster):
    """Firmware 1.1.5+ configuration and diagnostics on the contact endpoint."""

    cluster_id = 0xFC44
    ep_attribute = "door_control"

    class AttributeDefs(BaseAttributeDefs):
        tx_power = ZCLAttributeDef(
            id=0, type=t.int8s, access="rwp", manufacturer_code=0xFFF1
        )
        uptime = ZCLAttributeDef(
            id=1, type=t.uint32_t, access="rp", manufacturer_code=0xFFF1
        )
        reset_reason = ZCLAttributeDef(
            id=2, type=t.enum8, access="rp", manufacturer_code=0xFFF1
        )


RESET_REASONS = {
    0: "Power-on or brownout",
    1: "Watchdog",
    2: "Software reset",
    3: "CPU lockup",
    4: "Reset pin",
    5: "Other",
}


class InstalledFirmware(Sensor):
    """Keep the Basic build string in sync with the OTA client's installed version."""

    _attribute_name = Basic.AttributeDefs.sw_build_id.name
    _server_cluster_config = {
        Basic.cluster_id: ClusterConfig(
            attributes={Basic.AttributeDefs.sw_build_id: AttrConfig(read_on_startup=True)}
        )
    }

    def on_add(self) -> None:
        super().on_add()
        endpoint = self.device.device.endpoints.get(2)
        ota = endpoint.out_clusters.get(Ota.cluster_id) if endpoint else None
        if ota is None:
            return

        self._refresh_task = None
        for event in (AttributeReadEvent, AttributeReportedEvent, AttributeUpdatedEvent):
            self._on_remove_callbacks.append(
                ota.on_event(event.event_type, self._ota_changed)
            )
        # A sleepy device can start with two different cached versions after OTA.
        self._check_version(ota.get(Ota.AttributeDefs.current_file_version.id))

    def _ota_changed(
        self, event: AttributeReadEvent | AttributeReportedEvent | AttributeUpdatedEvent
    ) -> None:
        if event.attribute_id == Ota.AttributeDefs.current_file_version.id:
            self._check_version(event.value)

    def _check_version(self, version: int | None) -> None:
        if version is None or version == 0xFFFFFFFF:
            return
        # Match build.py's encoding. Only a real Basic read updates the sensor.
        major, minor, patch, tweak = version.to_bytes(4, "big")
        self._expected = f"{major}.{minor}.{patch}" + (f"+{tweak}" if tweak else "")
        if self.native_value == self._expected:
            return
        if self._refresh_task is not None and not self._refresh_task.done():
            return
        task = self.device.gateway.async_create_background_task(
            self._refresh_build(), name=f"Refresh {self.unique_id}"
        )
        self._refresh_task = task
        self._tracked_tasks.append(task)
        task.add_done_callback(self._tracked_tasks.remove)

    async def _refresh_build(self) -> None:
        if self.native_value == self._expected:
            return
        await self.async_update()
        if self.native_value == self._expected:
            return
        # Allow one retry if the device was still rebooting or missed the read.
        await asyncio.sleep(15)
        if self.native_value != self._expected:
            await self.async_update()


class DoorContact(BinaryInput):
    """The firmware reports true when the magnet is present (closed)."""

    _attr_device_class = BinarySensorDeviceClass.DOOR
    _attr_translation_key = None
    _server_cluster_config = {
        # Builder entities with reporting enabled otherwise rely on the cache
        # until the first report, which can take six hours after an upgrade.
        DoorControl.cluster_id: ClusterConfig(
            attributes={
                attr: AttrConfig(read_on_startup=True)
                for attr in DoorControl.AttributeDefs
            }
        ),
        BinaryInputCluster.cluster_id: ClusterConfig(
            bind=True,
            attributes={
                BinaryInputCluster.AttributeDefs.present_value: AttrConfig(
                    read_on_startup=True,
                    reporting=ReportingConfig(0, 3600, 1),
                    reporting_override=True,
                ),
            },
        ),
    }

    @staticmethod
    def parse(value: bool | int) -> bool:
        return not value


class DoorBattery(Sensor):
    """Estimate charge from the only battery attribute the firmware supports."""

    _attribute_name = PowerConfiguration.AttributeDefs.battery_voltage.name
    _attr_device_class = SensorDeviceClass.BATTERY
    _attr_state_class = SensorStateClass.MEASUREMENT
    _attr_entity_category = EntityCategory.DIAGNOSTIC
    _attr_native_unit_of_measurement = PERCENTAGE
    _attr_suggested_display_precision = 0
    _server_cluster_config = {
        PowerConfiguration.cluster_id: ClusterConfig(
            bind=True,
            attributes={
                PowerConfiguration.AttributeDefs.battery_voltage: AttrConfig(
                    read_on_startup=True,
                    reporting=ReportingConfig(60, 21600, 1),
                ),
            },
        ),
    }

    def formatter(self, value: int) -> int:
        # Zigbee reports tenths of a volt. Each step above 2.0 V adds 10%.
        return min(100, max(0, (value - 20) * 10))


(
    QuirkBuilder("DIY", "BathDoor-E73")
    # Also add the cluster to devices whose cached interview predates 1.1.5.
    .adds(DoorControl, endpoint_id=1)
    .number(
        attribute_name="tx_power",
        cluster_id=DoorControl.cluster_id,
        min_value=-8,
        max_value=8,
        step=4,
        unit="dBm",
        reporting_config=ReportingConfig(0, 21600, 1),
        translation_key="tx_power",
        fallback_name="Transmit power",
    )
    .sensor(
        attribute_name="uptime",
        cluster_id=DoorControl.cluster_id,
        entity_type=EntityType.DIAGNOSTIC,
        device_class=SensorDeviceClass.DURATION,
        unit="s",
        suggested_display_precision=0,
        # Uptime counts seconds. Match the change threshold to the hourly deadline.
        reporting_config=ReportingConfig(60, 3600, 3600),
        translation_key="uptime",
        fallback_name="Uptime",
    )
    .sensor(
        attribute_name="reset_reason",
        cluster_id=DoorControl.cluster_id,
        entity_type=EntityType.DIAGNOSTIC,
        attribute_converter=lambda value: RESET_REASONS.get(value, "Unknown"),
        reporting_config=ReportingConfig(0, 21600, 1),
        translation_key="reset_reason",
        fallback_name="Last reset reason",
    )
    .replaces_entity(BinaryInput, DoorContact, endpoint_id=1)
    .replaces_entity(Battery, DoorBattery, endpoint_id=1)
    .sensor(
        attribute_name=PowerConfiguration.AttributeDefs.battery_voltage.name,
        cluster_id=PowerConfiguration.cluster_id,
        multiplier=100,
        suggested_display_precision=0,
        entity_type=EntityType.DIAGNOSTIC,
        device_class=SensorDeviceClass.VOLTAGE,
        state_class=SensorStateClass.MEASUREMENT,
        unit=UnitOfElectricPotential.MILLIVOLT,
        fallback_name="Battery voltage",
    )
    .adds_entity(
        InstalledFirmware,
        cluster_id=Basic.cluster_id,
        endpoint_id=1,
        unique_id_suffix=Basic.AttributeDefs.sw_build_id.name,
        entity_type=EntityType.DIAGNOSTIC,
        force_create=True,
        translation_key="installed_firmware",
        fallback_name="Installed firmware",
    )
    .add_to_registry()
)
