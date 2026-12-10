import {binary} from "zigbee-herdsman-converters/lib/modernExtend";

export default {
    zigbeeModel: ["BathDoor-E73"],
    model: "BathDoor-E73",
    vendor: "DIY",
    description: "Bathroom door contact",
    ota: true,
    extend: [binary({
        name: "contact", cluster: "genBinaryInput", attribute: "presentValue",
        valueOn: [true, 1], valueOff: [false, 0], access: "STATE_GET",
        description: "True when the door is closed and the magnet is near the sensor",
        reporting: {min: 0, max: 3600, change: 1},
    })],
};
