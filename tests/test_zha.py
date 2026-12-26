"""Offline ZHA integration checks with the versions listed in docs/operation.md."""

import asyncio
from pathlib import Path
from unittest.mock import AsyncMock, MagicMock, patch

import zhaquirks
from zha.const import STATE_CHANGED
from zha.quirks import DEVICE_REGISTRY
from zha.zigbee.cluster_config import aggregate_cluster_configs
from zha.zigbee.device import BaseDevice
from zigpy.device import ZigbeeDevice
from zigpy.types import EUI64
from zigpy.zcl import foundation, ReportingConfig
from zigpy.zdo.types import LogicalType, MACCapabilityFlags, NodeDescriptor


def resolve(gateway, model, inputs):
    app = gateway.application_controller
    app.ota.check_cluster_for_ota = AsyncMock()
    device = ZigbeeDevice(app, EUI64.convert("00:11:22:33:44:55:66:77"), 0x1234)
    device.manufacturer = "DIY"
    device.model = model
    device.node_desc = NodeDescriptor(
        logical_type=LogicalType.EndDevice,
        mac_capability_flags=MACCapabilityFlags.AllocateAddress,
        manufacturer_code=0xFFF1,
    )
    for num, device_type, servers, clients in [(1, 12, inputs, []), (2, 0xFFF0, [0], [25])]:
        ep = device.add_endpoint(num)
        ep.profile_id = 0x104
        ep.device_type = device_type
        for cid in servers:
            ep.add_input_cluster(cid)
        for cid in clients:
            ep.add_output_cluster(cid)
    return DEVICE_REGISTRY.resolve(device)


async def check(inputs):
    gateway = MagicMock()
    raw = resolve(gateway, "BathDoor-E73", inputs)
    dev = BaseDevice.new(raw, gateway)
    dev._discover_new_entities()
    settings = aggregate_cluster_configs(dev._discovered_entities)
    cfg = settings[1, 0xFC44, True]
    assert cfg.bind and set(cfg.attributes) == {"tx_power", "uptime", "reset_reason"}
    assert all(a.read_on_startup and a.reporting for a in cfg.attributes.values())
    assert cfg.attributes["uptime"].reporting == ReportingConfig(60, 3600, 3600)
    assert settings[1, 1, True].attributes["battery_voltage"].reporting == ReportingConfig(60, 21600, 1)
    assert settings[1, 15, True].attributes["present_value"].reporting == ReportingConfig(0, 3600, 1)
    await dev._add_pending_entities(emit_event=False)
    entities = list(dev.platform_entities.values())
    assert len({e.unique_id for e in entities}) == len(entities)
    standard = {e.device_class: e for e in entities}
    assert {"door", "battery", "voltage", "firmware"} <= standard.keys()
    clusters = raw.endpoints[1].in_clusters
    cluster = clusters[0xFC44]
    cluster._configure_reporting = AsyncMock(
        return_value=[[foundation.ConfigureReportingResponseRecord(status=foundation.Status.SUCCESS)]]
    )
    await cluster.configure_reporting_multiple(
        {cluster.find_attribute(name): attr.reporting for name, attr in cfg.attributes.items()}
    )
    assert cluster._configure_reporting.await_count == 1
    records, options = cluster._configure_reporting.await_args
    assert options["manufacturer"] == 0xFFF1
    assert {r.attrid: (r.datatype, r.max_interval) for r in records[0]} == {
        0: (0x28, 21600), 1: (0x23, 3600), 2: (0x30, 21600)
    }
    uptime = next(r for r in records[0] if r.attrid == 1)
    assert (uptime.min_interval, uptime.reportable_change) == (60, 3600)
    control = {e._attribute_name: e for e in entities if getattr(e, "_cluster", None) is cluster}
    assert set(control) == {"tx_power", "uptime", "reset_reason"}, control
    power = control["tx_power"]
    assert (power.native_min_value, power.native_max_value, power.native_step) == (-8, 8, 4)
    assert power.native_unit_of_measurement == "dBm"

    def report(cid, data):
        c = clusters[cid]
        header = b"\x1c\xf1\xff" if cid == 0xFC44 else b"\x18"
        c.handle_message(*c.deserialize(header + b"\x01\x0a" + data))

    for v in (0, 1, 0):
        report(15, bytes([0x55, 0, 0x10, v]))
        assert standard["door"].is_on is (not v)
    for v in (20, 21, 24, 28, 30, 33):
        report(1, bytes([32, 0, 0x20, v]))
        assert standard["battery"].native_value == min(100, (v - 20) * 10)
        assert standard["voltage"].native_value == 100 * v
    report(0xFC44, bytes.fromhex("000028fc 0100233c000000 02003001"))
    assert power.native_value == -4
    assert control["uptime"].native_value == 60
    assert control["reset_reason"].native_value == "Watchdog"
    report(0xFC44, bytes.fromhex("02003000"))
    assert control["reset_reason"].native_value == "Power-on or brownout"
    report(0xFC44, bytes.fromhex("02003006"))
    assert control["reset_reason"].native_value == "Unknown"

    cluster.write_attributes_raw = AsyncMock(
        return_value=[[foundation.WriteAttributesStatusRecord(status=foundation.Status.SUCCESS)]]
    )
    for dbm in (-8, -4, 0, 4, 8):
        await power.async_set_native_value(dbm)
        args, kwargs = cluster.write_attributes_raw.await_args
        assert kwargs["manufacturer_code"] == 0xFFF1
        assert args[0][0].serialize() == bytes([0, 0, 0x28, dbm & 255])
        assert power.native_value == dbm
    await asyncio.sleep(0)


def read_response(cluster, attr_id, value):
    attr = cluster.find_attribute(attr_id)
    record = foundation.ReadAttributeRecord(
        attrid=attr_id,
        status=foundation.Status.SUCCESS,
        value=foundation.TypeValue(type=attr.zcl_type, value=attr.type(value)),
    )
    return [[record]]


async def check_firmware(stale_on_startup):
    gateway = MagicMock()
    gateway.async_create_background_task.side_effect = asyncio.create_task
    raw = resolve(gateway, "BathDoor-E73", [0, 15, 1])
    basic = raw.endpoints[1].in_clusters[0]
    ota = raw.endpoints[2].out_clusters[25]
    basic.update_attribute(0x4000, "1.1.4")
    ota.update_attribute(2, 0x01010500 if stale_on_startup else 0x01010400)
    basic.read_attributes_raw = AsyncMock(return_value=read_response(basic, 0x4000, "1.1.5"))
    dev = BaseDevice.new(raw, gateway)
    await dev.async_initialize(from_cache=True)
    (installed,) = (
        e for e in dev.platform_entities.values() if e.fallback_name == "Installed firmware"
    )
    assert installed.unique_id == f"{raw.ieee}-1-sw_build_id"
    versions = []
    installed.on_event(STATE_CHANGED, lambda event: versions.append(installed.native_value))
    if not stale_on_startup:
        # An available/downloaded image does not mean the sensor has booted it.
        ota.update_attribute(4, 0x01010500)
        ota.update_attribute(2, 0x01010400)
        ota.update_attribute(2, None)
        await asyncio.sleep(0)
        basic.read_attributes_raw.assert_not_awaited()
        assert installed.native_value == "1.1.4"
        # Reproduce zigpy's post-OTA read followed by a duplicate device query.
        ota.read_attributes_raw = AsyncMock(return_value=read_response(ota, 2, 0x01010500))
        await ota.read_attributes(["current_file_version"], allow_cache=False)
        ota.update_attribute(2, 0x01010500)
    await asyncio.sleep(0)
    basic.read_attributes_raw.assert_awaited_once()
    assert installed.native_value == "1.1.5"
    assert versions == ["1.1.5"]
    ota.update_attribute(2, 0x01010500)
    await asyncio.sleep(0)
    basic.read_attributes_raw.assert_awaited_once()

    # Keep the last confirmed value while the sensor is still rebooting.
    basic.read_attributes_raw.side_effect = [
        TimeoutError(), read_response(basic, 0x4000, "1.1.6+1")
    ]
    with patch("asyncio.sleep", new_callable=AsyncMock) as delay:
        ota.update_attribute(2, 0x01010601)
        await installed._refresh_task
        delay.assert_awaited_once_with(15)
    assert installed.native_value == "1.1.6+1"
    assert basic.read_attributes_raw.await_count == 3

    # Two missed reads leave the previous version intact. A later query can retry.
    basic.read_attributes_raw.side_effect = TimeoutError()
    with patch("asyncio.sleep", new_callable=AsyncMock) as delay:
        ota.update_attribute(2, 0x01010500)
        await installed._refresh_task
        delay.assert_awaited_once_with(15)
    assert basic.read_attributes_raw.await_count == 5
    assert installed.native_value == "1.1.6+1"
    basic.read_attributes_raw.side_effect = None
    ota.update_attribute(2, 0x01010500)
    await installed._refresh_task
    assert versions == ["1.1.5", "1.1.6+1", "1.1.5"]

    # Cancel an outstanding retry and unsubscribe when ZHA removes the entity.
    basic.read_attributes_raw.side_effect = TimeoutError()
    ota.update_attribute(2, 0x01010700)
    await asyncio.sleep(0)
    await installed.on_remove()
    assert installed._refresh_task.cancelled()
    ota.update_attribute(2, 0x01010400)
    await asyncio.sleep(0)
    assert basic.read_attributes_raw.await_count == 7


async def main():
    zhaquirks.setup(str(Path(__file__).resolve().parents[1] / "zha"))
    assert 0xFC44 not in resolve(MagicMock(), "Other", [0, 15, 1]).endpoints[1].in_clusters
    await check([0, 15, 1])  # Cached 1.1.4 interview
    await check([0, 15, 1, 0xFC44])
    print("ZHA discovery, reporting, diagnostics, signed TX writes and model isolation passed")
    await check_firmware(stale_on_startup=False)
    await check_firmware(stale_on_startup=True)
    print("Automatic post-OTA and cached firmware refresh, retry and cleanup passed")


if __name__ == "__main__":
    asyncio.run(main())
