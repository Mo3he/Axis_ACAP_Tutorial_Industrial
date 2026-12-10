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
        # Objects hold variables, and a variable can hold properties, such as
        # the names of a multi-state value's states (EnumStrings).
        found.extend(await variables(child, here))
    return found


def show(value):
    if isinstance(value, list):  # such as a multi-state value's names
        return "[" + ", ".join(show(v) for v in value) + "]"
    if isinstance(value, ua.LocalizedText):
        return value.Text or ""
    if isinstance(value, ua.Range):  # an analog value's scale (EURange)
        return f"{show(value.Low)} to {show(value.High)}"
    if isinstance(value, ua.EUInformation):  # its unit, and the unit's UNECE code, from the unit id
        code = value.UnitId.to_bytes(4, "big").lstrip(b"\0").decode(errors="replace") if value.UnitId > 0 else "?"
        return f"{value.DisplayName.Text} ({code})"
    return f"{value:.2f}" if isinstance(value, float) else str(value)


def type_name(variant):
    """The value's type; for a structure, such as a Range, its own name."""
    if variant.VariantType == ua.VariantType.ExtensionObject and variant.Value is not None:
        return type(variant.Value).__name__
    return variant.VariantType.name


def quality(status):
    """Nothing when the value is Good; otherwise the status code's name, which
    says how far to trust the value."""
    return "" if status.is_good() else f"  ({status.name})"


async def browse(client):
    rows = []
    for path, node in await variables(client.nodes.objects):
        # Read the value even when its status isn't Good: the status is part of the answer.
        data = await node.read_data_value(raise_on_bad_status=False)
        writable = ua.AccessLevel.CurrentWrite in await node.get_access_level()
        rows.append((path, type_name(data.Value), show(data.Value.Value),
                     f"{'writable ' if writable else ''}{node.nodeid.to_string()}{quality(data.StatusCode)}"))
    # Columns as wide as their longest entry, and at least 22 and 8 characters.
    wide = max([22] + [len(r[0]) + 1 for r in rows])
    kind = max([8] + [len(r[1]) for r in rows])
    for path, kind_name, value, rest in rows:
        print(f"{path:{wide}} {kind_name:{kind}} {value:>10}  {rest}")


class Printer:
    def __init__(self, names):
        self.names = names

    def datachange_notification(self, node, value, data):
        seen = data.monitored_item.Value
        # The time the value changed, from the server; in UTC, as the container has no time zone.
        when = seen.SourceTimestamp.strftime("%H:%M:%S UTC") if seen.SourceTimestamp else "--:--:--"
        print(f"{when}  {self.names[node.nodeid]} = {show(value)}{quality(seen.StatusCode)}")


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
