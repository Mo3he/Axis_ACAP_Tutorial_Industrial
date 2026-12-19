"""A simulated PLC: a tank that fills, and a pump that empties it.

    plc.py [PORT]   serve Modbus TCP on PORT, 5020 by default

Holding register 0  the tank's level in %, 0 to 100
Holding register 1  the temperature in tenths of a degree C (253 is 25.3 C)
Holding register 2  the flow in liters a minute: 0 while the pump is off
Holding register 3  a counter that goes up once a second, back to 0 after 65535
Coil 0              the pump: the PLC's program switches it on at 90 % and off
                    at 20 %. Anyone may switch it too, as from an operator panel.
The tank fills by 1 % a second; the pump empties it by 2 % a second.
"""
import asyncio
import math
import sys

from pymodbus.server import ModbusTcpServer
from pymodbus.simulator import DataType, SimData, SimDevice

FILL, PUMP, ON_AT, OFF_AT = 1.0, 2.0, 90, 20


async def tank(server):
    level, pump = 50.0, False
    count = 0
    while True:
        pump = bool((await server.async_getValues(1, 1, 0, 1))[0])  # an operator may have switched it
        level = min(100.0, max(0.0, level + FILL - (PUMP if pump else 0)))
        if level >= ON_AT:
            pump = True
        elif level <= OFF_AT:
            pump = False
        temperature = round(250 + 40 * math.sin(count / 20))  # 21.0 to 29.0 C, in tenths
        flow = 120 if pump else 0
        await server.async_setValues(1, 3, 0, [round(level), temperature, flow, count])
        await server.async_setValues(1, 1, 0, [pump])
        print(f"level {round(level):3d} %   pump {'on ' if pump else 'off'}   temperature {temperature / 10:.1f} C"
              f"   flow {flow:3d}   count {count}", flush=True)
        count = (count + 1) % 65536
        await asyncio.sleep(1)


async def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 5020
    # Unit 1, with separate coils, discrete inputs, holding and input registers.
    bits = [SimData(0, count=16, values=False, datatype=DataType.BITS)]
    regs = [SimData(0, count=10, values=0, datatype=DataType.REGISTERS)]
    device = SimDevice(id=1, simdata=(bits, list(bits), regs, list(regs)))
    server = ModbusTcpServer(device, address=("0.0.0.0", port))
    print(f"A simulated PLC on port {port}: holding register 0 is the tank's level, coil 0 the pump; "
          "registers 1 to 3 are the temperature, the flow and a counter. Ctrl+C stops.")
    await asyncio.gather(server.serve_forever(), tank(server))


try:
    asyncio.run(main())
except KeyboardInterrupt:
    pass
