"""An OPC UA client, like the one in a SCADA system or an MES.

    opcua.py browse CAMERA [PORT]          list the server's nodes and values
    opcua.py watch  CAMERA [PORT]          subscribe, and print each change
    opcua.py write  CAMERA NAME VALUE [PORT]  write a variable, such as TooHotAbove

It finds the nodes by browsing from Objects, so it works with any server, not
only the lessons' apps.
"""
import argparse
import asyncio
import logging
import sys

from asyncua import Client, ua

SKIP = {"Server", "Aliases", "Locations"}  # the server's own folders, not the app's


async def variables(node, path=""):
    """(path, node) for every variable below node, depth first."""
    found = []
    for child in await node.get_children():
        name = (await child.read_browse_name()).Name
        if not path and name in SKIP:
            continue
        here = f"{path}/{name}" if path else name
        if await child.read_node_class() == ua.NodeClass.Variable:
            found.append((here, child))
        else:
            found.extend(await variables(child, here))
    return found


def show(value):
    return f"{value:.2f}" if isinstance(value, float) else str(value)


async def browse(client):
    for path, node in await variables(client.nodes.objects):
        data = await node.read_data_value()
        writable = ua.AccessLevel.CurrentWrite in await node.get_access_level()
        print(f"{path:22} {data.Value.VariantType.name:8} {show(data.Value.Value):>10}"
              f"  {'writable ' if writable else ''}{node.nodeid.to_string()}")


class Printer:
    def __init__(self, names):
        self.names = names

    def datachange_notification(self, node, value, data):
        stamp = data.monitored_item.Value.SourceTimestamp
        # The time the value changed, from the server; in UTC, as the container has no time zone.
        when = stamp.strftime("%H:%M:%S UTC") if stamp else "--:--:--"
        print(f"{when}  {self.names[node.nodeid]} = {show(value)}")


async def watch(client):
    found = await variables(client.nodes.objects)
    if not found:
        sys.exit("The server has no variables to watch.")
    names = {node.nodeid: path for path, node in found}
    subscription = await client.create_subscription(500, Printer(names))
    await subscription.subscribe_data_change([node for _, node in found])
    print(f"Watching {len(found)} variables; Ctrl+C stops.")
    while True:
        await asyncio.sleep(1)


async def write(client, name, text):
    match = [node for path, node in await variables(client.nodes.objects) if path.split("/")[-1] == name]
    if not match:
        sys.exit(f"No variable named {name}. Browse to see the names.")
    node = match[0]
    kind = await node.read_data_type_as_variant_type()
    value = text.lower() in ("1", "true", "yes") if kind == ua.VariantType.Boolean else (
        float(text) if kind in (ua.VariantType.Float, ua.VariantType.Double) else int(text))
    try:
        await node.write_value(ua.Variant(value, kind))
    except ua.UaStatusCodeError as error:
        sys.exit(f"The camera said no: {type(error).__name__}, {error}")
    print(f"{name} is now {show(await node.read_value())}")


async def main():
    logging.getLogger("asyncua").setLevel(logging.ERROR)  # it notes routine details as warnings
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=["browse", "watch", "write"])
    parser.add_argument("camera")
    parser.add_argument("rest", nargs="*")
    args = parser.parse_args()
    rest = args.rest
    if args.command == "write" and len(rest) < 2:
        sys.exit("Usage: write NAME VALUE [PORT]")
    port = rest[2] if args.command == "write" and len(rest) > 2 else (
        rest[0] if args.command != "write" and rest else "4840")
    url = f"opc.tcp://{args.camera}:{port}"
    try:
        async with Client(url, timeout=5) as client:
            if args.command == "browse":
                await browse(client)
            elif args.command == "watch":
                await watch(client)
            else:
                await write(client, rest[0], rest[1])
    except (OSError, asyncio.TimeoutError) as error:
        sys.exit(f"Could not connect to {url}: {error or 'timed out'}. Is the app running, and is the port right?")


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
