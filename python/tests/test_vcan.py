
from conftest import need_vcan, run_example

import havne

def test_a_script_opens_socketcan_decodes_pids_and_prints_them():
    iface = need_vcan()
    with havne.Sim("mock://sim?values=canned", interface=iface):
        rc, out, err = run_example("read_pids.py", f"socketcan://{iface}?profile=obd2")
    assert rc == 0, err
    printed = out.splitlines()
    assert "RPM: 2000 RPM" in printed                     # the canned engine speed
    assert any(line.startswith("Vehicle Speed: ") for line in printed)
    assert any(line.startswith("Coolant Temp: ") for line in printed)
