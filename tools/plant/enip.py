"""A simulated ControlLogix for Industrial lesson 10: libplctag's ab_server
emulator, with the same tank as plc.py.

    enip.py [PORT]   serve EtherNet/IP on PORT, 44818 by default

Tank_Level  DINT  the tank's level in %, 0 to 100
Temp        REAL  the temperature in degrees C
Pump        BOOL  the pump: the program switches it on at 90 % and off at 20 %
Counter     DINT  goes up once a second
The tank fills by 1 % a second; the pump empties it by 2 % a second.
The path to the CPU is 1,0, as for a ControlLogix in slot 0 of its rack.

ab_server holds the tags and answers like a PLC. It has no program of its own,
so this script plays the PLC's program: once a second it writes new values
with tag_rw2, a tool that comes with libplctag.
"""
import math
import subprocess
import sys
import time

TAGS = ["Tank_Level:DINT[1]", "Temp:REAL[1]", "Pump:BOOL[1]", "Counter:DINT[1]"]


def write(port, name, kind, value):
    tag = f"protocol=ab-eip&gateway=127.0.0.1:{port}&path=1,0&plc=controllogix&name={name}"
    subprocess.run(["tag_rw2", f"--type={kind}", f"--tag={tag}", f"--write={value}"],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 44818
    server = subprocess.Popen(["ab_server", "--plc=ControlLogix", "--path=1,0", f"--port={port}"]
                              + [f"--tag={tag}" for tag in TAGS],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print(f"A simulated ControlLogix on port {port}, path 1,0: Tank_Level (DINT), Temp (REAL), "
          "Pump (BOOL), Counter (DINT). Ctrl+C stops.", flush=True)
    time.sleep(1)
    level, pump, count = 50, False, 0
    try:
        while True:
            level = min(100, max(0, level + 1 - (2 if pump else 0)))
            if level >= 90:
                pump = True
            elif level <= 20:
                pump = False
            temp = round(25 + 4 * math.sin(count / 20), 1)  # 21.0 to 29.0 C
            write(port, "Tank_Level", "sint32", level)
            write(port, "Temp", "real32", temp)
            write(port, "Pump", "uint8", int(pump))
            write(port, "Counter", "sint32", count)
            print(f"Tank_Level {level:3d}   Temp {temp:4.1f}   Pump {'on ' if pump else 'off'}   Counter {count}",
                  flush=True)
            count += 1
            time.sleep(1)
    except KeyboardInterrupt:
        pass
    finally:
        server.terminate()


if __name__ == "__main__":
    main()
