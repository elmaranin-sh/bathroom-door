"""ZHA v2 quirk for the DIY BathDoor-E73 door contact."""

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
from zigpy.zcl import ReportingConfig
from zigpy.zcl.clusters.general import Basic
from zigpy.zcl.clusters.general import BinaryInput as BinaryInputCluster
from zigpy.zcl.clusters.general import PowerConfiguration


class DoorContact(BinaryInput):
    """The firmware reports true when the magnet is present (closed)."""

    _attr_device_class = BinarySensorDeviceClass.DOOR
    _attr_translation_key = None
    _server_cluster_config = {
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

    # Keep the original 2.1–3.3 V scale below the 3.0 V full threshold.
    EMPTY = 21
    FULL = 30
    SCALE_MAX = 33

    def formatter(self, value: int) -> int:
        if value >= self.FULL:
            return 100
        return round(100 * max(0, value - self.EMPTY) / (self.SCALE_MAX - self.EMPTY))


(
    QuirkBuilder("DIY", "BathDoor-E73")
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
    .sensor(
        attribute_name=Basic.AttributeDefs.sw_build_id.name,
        cluster_id=Basic.cluster_id,
        endpoint_id=1,
        entity_type=EntityType.DIAGNOSTIC,
        attribute_initialized_from_cache=False,
        translation_key="installed_firmware",
        fallback_name="Installed firmware",
    )
    .add_to_registry()
)
