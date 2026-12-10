"""An OPC UA client, like the one in a SCADA system or an MES.

    opcua.py browse CAMERA [PORT]          list the server's nodes and values
    opcua.py watch  CAMERA [PORT]          subscribe, and print each change
    opcua.py write  CAMERA NAME VALUE [PORT]  write a variable, such as TooHotAbove
    opcua.py alarms CAMERA [PORT] [--once]  the alarm list, then each alarm event
    opcua.py ack    CAMERA NAME [PORT]     acknowledge an alarm, as an operator does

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


async def until_lost(client):
    """Waits, checking once a second that the camera still answers. If it
    doesn't, such as when the app restarts, there is nothing more to see."""
    state = client.get_node(ua.ObjectIds.Server_ServerStatus_State)
    while True:
        await asyncio.sleep(1)
        try:
            await state.read_value()
        except (ConnectionError, OSError, asyncio.TimeoutError, ua.UaError):
            sys.exit("Lost the connection to the camera. Did the app restart? Run the command again.")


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
    await until_lost(client)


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


# The alarm fields to ask for. Each event of an alarm (a condition) carries
# them; the last one is the alarm's own node, which Acknowledge is called on.
ALARM_FIELDS = ["EventId", "Time", "Message", "Severity", "Retain", "ActiveState/Id", "AckedState/Id"]


def alarm_filter():
    f = ua.EventFilter()
    clauses = [(ua.ObjectIds.BaseEventType, path, ua.AttributeIds.Value) for path in ALARM_FIELDS]
    clauses += [(ua.ObjectIds.ConditionType, "ConditionName", ua.AttributeIds.Value),
                (ua.ObjectIds.ConditionType, "", ua.AttributeIds.NodeId)]
    for type_id, path, attribute in clauses:
        f.SelectClauses.append(ua.SimpleAttributeOperand(
            TypeDefinitionId=ua.NodeId(type_id), AttributeId=attribute,
            BrowsePath=[ua.QualifiedName(p, 0) for p in path.split("/") if p]))
    return f


class Alarms:
    """The latest event of each alarm, by name; prints each one if asked."""

    def __init__(self, show):
        self.latest = {}
        self.show = show

    def event_notification(self, event):
        name = getattr(event, "ConditionName", None)
        if not name:  # the start and end marks of a refresh
            return
        self.latest[name] = event
        if self.show:
            active, acked = getattr(event, "ActiveState/Id"), getattr(event, "AckedState/Id")
            state = ("ACTIVE" if active else "inactive") + (", acknowledged" if acked else ", not acknowledged")
            listed = "" if event.Retain else "  (off the list)"
            when = event.Time.strftime("%H:%M:%S UTC") if event.Time else "--:--:--"
            print(f"{when}  {name}  severity {event.Severity}  {state}  {event.Message.Text!r}{listed}", flush=True)


async def subscribe_alarms(client, handler):
    subscription = await client.create_subscription(200, handler)
    await subscription.subscribe_events(client.nodes.server, ua.ObjectIds.OffNormalAlarmType, evfilter=alarm_filter())
    # ConditionRefresh: the server sends the alarms on its list again, so a
    # client that has just connected knows them.
    await client.get_node(ua.ObjectIds.ConditionType).call_method(
        ua.NodeId(ua.ObjectIds.ConditionType_ConditionRefresh),
        ua.Variant(subscription.subscription_id, ua.VariantType.UInt32))
    await asyncio.sleep(1)


async def alarms(client, once):
    handler = Alarms(show=True)
    print("The alarms on the list now:")
    await subscribe_alarms(client, handler)
    if not handler.latest:
        print("  (none)")
    if once:
        return
    print("Watching for alarm events; Ctrl+C stops.")
    await until_lost(client)


async def acknowledge(client, name):
    handler = Alarms(show=False)
    await subscribe_alarms(client, handler)
    event = handler.latest.get(name)
    if event is None:
        names = ", ".join(handler.latest) or "none"
        sys.exit(f"No alarm named {name} on the list (on the list: {names}).")
    try:
        await client.get_node(event.NodeId).call_method(
            ua.NodeId(ua.ObjectIds.AcknowledgeableConditionType_Acknowledge),
            ua.Variant(event.EventId, ua.VariantType.ByteString), ua.LocalizedText("Acknowledged from plant.sh"))
    except ua.UaStatusCodeError as error:
        sys.exit(f"The camera said no: {type(error).__name__}, {error}")
    print(f"{name} acknowledged")


async def main():
    logging.getLogger("asyncua").setLevel(logging.CRITICAL)  # until_lost() says what matters
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("command", choices=["browse", "watch", "write", "alarms", "ack"])
    parser.add_argument("camera")
    parser.add_argument("rest", nargs="*")
    parser.add_argument("--once", action="store_true", help="alarms: show the list, then stop")
    args = parser.parse_args()
    rest = args.rest
    if args.command == "write" and len(rest) < 2:
        sys.exit("Usage: write NAME VALUE [PORT]")
    if args.command == "ack" and not rest:
        sys.exit("Usage: ack NAME [PORT]")
    after = {"write": 2, "ack": 1}.get(args.command, 0)  # the arguments before PORT
    port = rest[after] if len(rest) > after else "4840"
    url = f"opc.tcp://{args.camera}:{port}"
    try:
        async with Client(url, timeout=5) as client:
            if args.command == "browse":
                await browse(client)
            elif args.command == "watch":
                await watch(client)
            elif args.command == "alarms":
                await alarms(client, args.once)
            elif args.command == "ack":
                await acknowledge(client, rest[0])
            else:
                await write(client, rest[0], rest[1])
    except (OSError, asyncio.TimeoutError) as error:
        sys.exit(f"Could not connect to {url}: {str(error) or 'timed out'}. Is the app running, and is the port right?")


if __name__ == "__main__":
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
