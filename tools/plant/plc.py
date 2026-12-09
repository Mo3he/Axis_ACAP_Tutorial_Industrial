"""A simulated PLC: a tank that fills, and a pump that empties it.

    plc.py [PORT]   serve Modbus TCP on PORT, 5020 by default

Holding register 0  the tank's level in %, 0 to 100
Coil 0              the pump: the PLC's program switches it on at 90 % and off
                    at 20 %. Anyone may switch it too, as from an operator panel.
The tank fills by 1 % a second; the pump empties it by 2 % a second.
"""
import asyncio
import sys

from pymodbus.datastore import ModbusDeviceContext, ModbusSequentialDataBlock, ModbusServerContext
from pymodbus.server import ModbusTcpServer

FILL, PUMP, ON_AT, OFF_AT = 1.0, 2.0, 90, 20


async def tank(store):
    level, pump = 50.0, False
    while True:
        pump = bool(store.getValues(1, 0, 1)[0])  # an operator may have switched it
        level = min(100.0, max(0.0, level + FILL - (PUMP if pump else 0)))
        if level >= ON_AT:
            pump = True
        elif level <= OFF_AT:
            pump = False
        store.setValues(3, 0, [round(level)])
        store.setValues(1, 0, [pump])
        print(f"level {round(level):3d} %   pump {'on ' if pump else 'off'}", flush=True)
        await asyncio.sleep(1)


async def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 5020
    store = ModbusDeviceContext(co=ModbusSequentialDataBlock(0, [0] * 10), hr=ModbusSequentialDataBlock(0, [0] * 10),
                                di=ModbusSequentialDataBlock(0, [0] * 10), ir=ModbusSequentialDataBlock(0, [0] * 10))
    server = ModbusTcpServer(ModbusServerContext(devices={1: store}, single=False), address=("0.0.0.0", port))
    print(f"A simulated PLC on port {port}: holding register 0 is the tank's level, coil 0 the pump. Ctrl+C stops.")
    await asyncio.gather(server.serve_forever(), tank(store))


try:
    asyncio.run(main())
except KeyboardInterrupt:
    pass
