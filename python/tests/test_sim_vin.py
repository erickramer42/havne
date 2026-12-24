import os
import sys
from collections import namedtuple

import havne

from conftest import EXAMPLES

Frame = namedtuple("Frame", "arbitration_id data")

class SimBus:
    """python-can's send and recv over an unbound sim: the tester's Single
    Frame asked, the reply framed as the engine ECU frames it"""

    def __init__(self, sim, sequence_from=1):
        self.sim = sim
        self.due = []
        self.held = []
        self.flows = []
        self.sequence_from = sequence_from

    def send(self, frame):
        data = bytes(frame.data)
        if data[0] >> 4 == 3:
            self.flows.append(data[:3])
            self.due += self.held
            self.held = []
            return
        for reply in self.sim.ask(data[1:1 + data[0]], to=frame.arbitration_id):
            body = bytes(reply.data)
            if len(body) <= 7:
                self.due.append(Frame(reply.id, bytes([len(body)]) + body))
                continue
            self.due.append(Frame(reply.id, bytes([0x10 | len(body) >> 8, len(body) & 0xFF])
                                  + body[:6]))
            rest = [body[i:i + 7] for i in range(6, len(body), 7)]
            self.held = [Frame(reply.id, bytes([0x20 | (self.sequence_from + i) & 0x0F]) + part)
                         for i, part in enumerate(rest)]

    def recv(self, timeout):
        return self.due.pop(0) if self.due else None

def example():
    sys.path.insert(0, EXAMPLES)
    try:
        import sim_vin
    finally:
        sys.path.pop(0)
    return sim_vin

def test_the_example_reads_the_vin_through_its_own_iso_tp():
    sim_vin = example()
    with havne.Sim.unbound("mock://sim?vin=ZZZFAKE11M0000001") as sim:
        bus = SimBus(sim)
        assert sim_vin.vin_of(sim_vin.ask(bus, [0x09, 0x02], Frame)) == "ZZZFAKE11M0000001"
        assert bus.flows == [b"\x30\x00\x00"]
        assert sim_vin.ask(bus, [0x01, 0x0C], Frame)[:2] == b"\x41\x0c"
        assert sim_vin.vin_of(sim_vin.ask(bus, [0x01, 0x0C], Frame)) is None
        assert sim_vin.ask(SimBus(sim, sequence_from=2), [0x09, 0x02], Frame) is None
    with havne.Sim.unbound("mock://sim?faults=silent:1") as sim:
        assert sim_vin.ask(SimBus(sim), [0x09, 0x02], Frame, seconds=0.2) is None
    assert os.path.isfile(os.path.join(EXAMPLES, "sim_vin.py"))
