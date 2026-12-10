"""A Modbus TCP client, like the one in a PLC or SCADA system.

    modbus.py read  CAMERA [PORT] [--once]   read lesson 1's registers every second
    modbus.py write CAMERA VALUE [PORT]      set TooHotAbove (holding register 0)
    modbus.py alarms CAMERA [PORT] [--once]  poll lesson 6's alarms and print each change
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


def how_many(client):
    """How many events the camera serves: the first address it refuses."""
    for n in range(1, 2001):
        if client.read_input_registers(n - 1, count=1).isError():
            return n - 1
    return 2000


def alarms(client, once):
    """Poll like a PLC: each event's state (discrete input N) and count
    (input register N), twice a second, and print what changed."""
    n = how_many(client)
    if n == 0:
        sys.exit("The camera serves no events: choose some on the app's settings page.")
    print(f"The camera serves {n} events, at addresses 0 to {n - 1}.")
    before = None
    while True:
        di = client.read_discrete_inputs(0, count=n)
        ir = client.read_input_registers(0, count=n)
        if di.isError() or ir.isError():
            # The events changed on the settings page: count them again.
            n = how_many(client)
            before = None
            print(f"The camera now serves {n} events.")
            time.sleep(1)
            continue
        now = [(int(di.bits[i]), ir.registers[i]) for i in range(n)]
        when = time.strftime("%H:%M:%S")
        for i, (state, count) in enumerate(now):
            if before is None or now[i] != before[i]:
                print(f"{when}  address {i}: state {state}, count {count}")
        before = now
        if once:
            return
        time.sleep(0.5)


def main():
    try:
        run()
    except (ConnectionError, OSError) as error:
        # Such as the app hanging up on a request it couldn't read.
        sys.exit(f"The connection to the camera ended: {error}. Check the app's log.")


def run():
    parser = argparse.ArgumentParser(usage=__doc__)
    parser.add_argument("command", choices=["read", "write", "alarms"])
    parser.add_argument("camera")
    parser.add_argument("rest", nargs="*")
    parser.add_argument("--once", action="store_true", help="read once and stop")
    args = parser.parse_args()
    if args.command in ("read", "alarms"):
        port = int(args.rest[0]) if args.rest else 1502
        try:
            (read if args.command == "read" else alarms)(connect(args.camera, port), args.once)
        except KeyboardInterrupt:
            pass
    else:
        if not args.rest:
            sys.exit(__doc__)
        port = int(args.rest[1]) if len(args.rest) > 1 else 1502
        write(connect(args.camera, port), int(args.rest[0]))


main()
