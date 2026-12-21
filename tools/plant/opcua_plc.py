"""A simulated OPC UA server, like the one in a PLC: a tank, a thermometer and a counter.

    opcua_plc.py [PORT]   serve OPC UA on PORT, 4840 by default (no security)

The nodes are in namespace 2, with string node IDs, and are read-only:

    ns=2;s=Tank/Level        the tank's level in %, 0 to 100 (Double)
    ns=2;s=Tank/Temperature  the water's temperature in degrees C (Double)
    ns=2;s=Counter           a counter that goes up once a second (UInt32)
    ns=2;s=Tank/Pressure     a pressure sensor that has failed: its status is
                             BadSensorFailure, so its value is not usable

The tank follows the same program as plc.py: it fills by 1 % a second, and the
pump empties it by 2 % a second. The pump switches on at 90 % and off at 20 %.
"""
import asyncio
import logging
import math
import sys

from asyncua import Server, ua

FILL, PUMP, ON_AT, OFF_AT = 1.0, 2.0, 90, 20
URI = "https://axis.mohome.net/Axis_ACAP_Tutorial_Industrial/plant"


async def main():
    logging.getLogger("asyncua").setLevel(logging.ERROR)  # no warnings about the security policies we leave out
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 4840
    server = Server()
    await server.init()
    server.set_endpoint(f"opc.tcp://0.0.0.0:{port}")
    server.set_security_policy([ua.SecurityPolicyType.NoSecurity])
    ns = await server.register_namespace(URI)

    tank = await server.nodes.objects.add_object(ua.NodeId("Tank", ns), ua.QualifiedName("Tank", ns))
    level = await tank.add_variable(ua.NodeId("Tank/Level", ns), ua.QualifiedName("Level", ns), 50.0,
                                    datatype=ua.NodeId(ua.ObjectIds.Double))
    temperature = await tank.add_variable(ua.NodeId("Tank/Temperature", ns), ua.QualifiedName("Temperature", ns), 25.0,
                                          datatype=ua.NodeId(ua.ObjectIds.Double))
    pressure = await tank.add_variable(ua.NodeId("Tank/Pressure", ns), ua.QualifiedName("Pressure", ns), 0.0,
                                       datatype=ua.NodeId(ua.ObjectIds.Double))
    counter = await server.nodes.objects.add_variable(ua.NodeId("Counter", ns), ua.QualifiedName("Counter", ns),
                                                      ua.Variant(0, ua.VariantType.UInt32))

    print(f"A simulated OPC UA server at opc.tcp://<this computer>:{port}, namespace {ns}: Tank/Level, "
          "Tank/Temperature, Counter, and Tank/Pressure (a failed sensor). Ctrl+C stops.", flush=True)
    async with server:
        # The failed sensor: the server serves the node with a Bad status.
        await pressure.write_value(ua.DataValue(ua.Variant(0.0, ua.VariantType.Double),
                                                StatusCode=ua.StatusCode(ua.StatusCodes.BadSensorFailure)))
        pumping, tick, here = False, 0, 50.0
        while True:
            here = min(100.0, max(0.0, here + FILL - (PUMP if pumping else 0)))
            if here >= ON_AT:
                pumping = True
            elif here <= OFF_AT:
                pumping = False
            warm = round(25 + 4 * math.sin(tick / 20), 1)  # 21.0 to 29.0 C
            await level.write_value(float(round(here)))
            await temperature.write_value(warm)
            await counter.write_value(ua.Variant(tick, ua.VariantType.UInt32))
            print(f"level {round(here):3d} %   temperature {warm:.1f} C   count {tick}", flush=True)
            tick += 1
            await asyncio.sleep(1)


try:
    asyncio.run(main())
except KeyboardInterrupt:
    pass
