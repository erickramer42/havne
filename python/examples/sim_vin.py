
import argparse
import sys
import time

REQUEST_ID = 0x7E0
REPLY_ID = 0x7E8

def ask(bus, request, make, seconds=2.0):
    """One request of at most 7 bytes to the engine ECU; its whole reply
    from the service byte on, or None when it didn't come in time. make
    builds a frame from an ID and its bytes."""
    bus.send(make(REQUEST_ID, bytes([len(request)]) + bytes(request)))
    until = time.monotonic() + seconds
    reply = b""
    length = 0
    expect = 1
    while time.monotonic() < until:
        frame = bus.recv(0.1)
        if frame is None or frame.arbitration_id != REPLY_ID or not frame.data:
            continue
        data = bytes(frame.data)
        kind = data[0] >> 4
        if kind == 0:
            return data[1:1 + (data[0] & 0x0F)]
        if kind == 1 and len(data) >= 2:
            length = ((data[0] & 0x0F) << 8) | data[1]
            reply = data[2:]
            expect = 1
            bus.send(make(REQUEST_ID, bytes([0x30, 0x00, 0x00])))
        elif kind == 2 and length:
            if data[0] & 0x0F != expect:
                return None
            expect = (expect + 1) & 0x0F
            reply += data[1:]
            if len(reply) >= length:
                return reply[:length]
    return None

def vin_of(reply):
    """The VIN in a 49 02 reply, or None"""
    if reply is None or len(reply) < 20 or reply[:2] != b"\x49\x02":
        return None
    return reply[3:20].decode("ascii", "replace")

def main(argv=None):
    parser = argparse.ArgumentParser(description="Read the simulated ECU's VIN with python-can")
    parser.add_argument("interface", help="the virtual CAN interface, e.g. vcan0")
    args = parser.parse_args(argv)
    import can

    def make(can_id, data):
        return can.Message(arbitration_id=can_id, data=data.ljust(8, b"\x00"),
                           is_extended_id=False)

    with can.Bus(interface="socketcan", channel=args.interface) as bus:
        vin = vin_of(ask(bus, [0x09, 0x02], make))
    if vin is None:
        print("sim_vin: no VIN from 0x7E8 (is havne-cli sim running on the interface?)",
              file=sys.stderr)
        return 1
    print(vin)
    return 0

if __name__ == "__main__":
    sys.exit(main())
