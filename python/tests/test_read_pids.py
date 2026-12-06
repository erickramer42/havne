from conftest import Emulator, run_example


def printed(out):
    return {line.split(": ", 1)[0]: line for line in out.splitlines()}


def test_the_script_reads_the_mock():
    rc, out, err = run_example("read_pids.py", "mock://read-pids")
    assert rc == 0, err
    assert set(printed(out)) == {"RPM", "Vehicle Speed", "Coolant Temp"}


def test_the_script_reads_the_elm327_emulator():
    emu = Emulator()
    try:
        rc, out, err = run_example("read_pids.py", f"elm327://127.0.0.1:{emu.port}",
                                   "--seconds", "40")
    finally:
        emu.close()
    assert rc == 0, err
    lines = printed(out)
    assert lines.get("RPM") == "RPM: 2000 RPM"            # the canned engine speed
    assert {"Vehicle Speed", "Coolant Temp"} <= lines.keys()
