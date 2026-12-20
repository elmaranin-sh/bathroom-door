import {battery, binary} from "zigbee-herdsman-converters/lib/modernExtend";

export default {
    zigbeeModel: ["BathDoor-E73"],
    model: "BathDoor-E73",
    vendor: "DIY",
    description: "Bathroom door contact",
    ota: true,
    extend: [
        binary({
            name: "contact", cluster: "genBinaryInput", attribute: "presentValue",
            valueOn: [false, 0], valueOff: [true, 1], access: "STATE_GET",
            description: "True when the door is closed and the magnet is near the sensor",
            reporting: {min: 0, max: 3600, change: 1},
        }),
        battery({
            percentage: true, percentageReporting: false,
            voltageToPercentage: "3V_2100",
            voltage: true, voltageReporting: true,
            voltageReportingConfig: {min: 60, max: 21600, change: 1},
        }),
    ],
};
