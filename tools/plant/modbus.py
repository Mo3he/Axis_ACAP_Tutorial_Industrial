"""A Modbus TCP client, like the one in a PLC or SCADA system.

    modbus.py read  CAMERA [PORT] [--once]   read lesson 1's registers every second
    modbus.py write CAMERA VALUE [PORT]      set TooHotAbove (holding register 0)
"""
import argparse
import sys
import time

from pymodbus.client import ModbusTcpClient


def connect(host, port):
    client = ModbusTcpClient(host, port=port, timeout=3)
    if not client.connect():
        sys.exit(f"Could not connect to {host}:{port}. Is the app running, and is the port right?")
    return client


def read(client, once):
    if not once:
        print("Reading every second; Ctrl+C stops.")
    while True:
        ir = client.read_input_registers(0, count=4)
        hr = client.read_holding_registers(0, count=1)
        di = client.read_discrete_inputs(0, count=1)
        if ir.isError() or hr.isError() or di.isError():
            print("The camera answered with an error:", ir, hr, di)
        else:
            temp, load, up_hi, up_lo = ir.registers
            print(
                f"input registers {ir.registers}  holding {hr.registers}  discrete {[int(di.bits[0])]}"
                f"  ->  {temp / 10:.1f} °C, load {load / 100:.2f}, up {up_hi << 16 | up_lo} s,"
                f" too hot above {hr.registers[0]} °C: {'yes' if di.bits[0] else 'no'}"
            )
        if once:
            sys.exit(1 if ir.isError() or hr.isError() or di.isError() else 0)
        time.sleep(1)


def write(client, value):
    answer = client.write_register(0, value)
    if answer.isError():
        print(f"The camera refused {value}: exception code {answer.exception_code}")
    else:
        print(f"TooHotAbove is now {value} °C")


def main():
    parser = argparse.ArgumentParser(usage=__doc__)
    parser.add_argument("command", choices=["read", "write"])
    parser.add_argument("camera")
    parser.add_argument("rest", nargs="*")
    parser.add_argument("--once", action="store_true", help="read once and stop")
    args = parser.parse_args()
    if args.command == "read":
        port = int(args.rest[0]) if args.rest else 1502
        try:
            read(connect(args.camera, port), args.once)
        except KeyboardInterrupt:
            pass
    else:
        if not args.rest:
            sys.exit(__doc__)
        port = int(args.rest[1]) if len(args.rest) > 1 else 1502
        write(connect(args.camera, port), int(args.rest[0]))


main()
