import time

import pytest

import havne
from havne import c
from conftest import cli, line_of

CODES = ["P0128-00", "U1123-45", "B1A01-1C", "P0301-00"]


def written(report, n):
    return [havne.dtc_format_uds(report.codes[i].code, report.format) for i in range(n)]


def test_the_mocks_codes_read_under_the_default_mask_and_a_mask_of_bits():
    with havne.Session("mock://py") as s:
        s.start()
        report = s.wait_module_codes(s.read_module_codes(0))
    assert report is not None and report.mask == 0xAF
    assert report.count_outcome == c.ECUIO_DIAG_ANSWERED
    assert report.list_outcome == c.ECUIO_DIAG_ANSWERED
    assert written(report, report.held) == CODES
    with havne.Session("mock://py") as s:
        s.start()
        report = s.wait_module_codes(s.read_module_codes(0, 0xFF))
        assert report.mask == 0xFF and report.held == 5
        assert s.wait_module_codes(10 ** 6, timeout_s=0.2) is None
        with pytest.raises(havne.Error) as e:
            s.read_module_codes(5)
        assert e.value.name == "INVALID_ARGUMENT"


def test_the_clis_line_says_what_python_reads():
    lines = cli("enhanced-codes", "mock://py")
    line = line_of(lines, "enhanced_codes")
    with havne.Session("mock://py") as s:
        s.start()
        reports, _ = s.read_all_module_codes()
        standard = s.diagnostics(0)
    report = reports[0]
    n = report.held
    assert line["list"]["codes"] == written(report, n)
    assert line["list"]["state"] == [havne.dtc_status_state(report.codes[i].status)
                                     for i in range(n)]
    assert line["list"]["class"] == [havne.dtc_status_class(report.codes[i].status)
                                     for i in range(n)]
    assert line["list"]["emissions"] == [
        havne.module_code_emissions_lists(standard, report.codes[i].code) for i in range(n)]
    assert line_of(lines, "enhanced_codes_end")["read"] == len(reports)


def test_a_module_clear_needs_the_caller_s_word_and_saved_report(monkeypatch):
    from havne import session as module
    calls = []
    monkeypatch.setattr(module.lib, "ecuio_session_clear_module_codes",
                        lambda *args: calls.append(args) or 0)
    with havne.Session("mock://py") as s:
        s.start()
        saved = s.wait_module_codes(s.read_module_codes(0))
        other = c.ecuio_module_codes_t()
        other.rx_id = 0x7E9
        for report, confirm in ((saved, False), (None, True), (saved.generation, True),
                                (s.diagnostics(0), True), (other, True)):
            with pytest.raises(ValueError):
                s.clear_module_codes(0, report, confirm=confirm)
    assert calls == []


@pytest.mark.parametrize("running,moving,flags", [
    (False, False, 0),
    (False, True, c.ECUIO_CLEAR_ALLOW_MOVING),
    (True, False, c.ECUIO_CLEAR_ALLOW_RUNNING),
    (True, True, c.ECUIO_CLEAR_ALLOW_RUNNING | c.ECUIO_CLEAR_ALLOW_MOVING),
])
def test_a_module_clear_of_several_leaves_a_moved_report_out(monkeypatch):
    from havne import session as module
    calls = []
    reports = {0: 5, 1: 9, 2: 7}

    def take(handle, targets, count, flags):
        asked = [(targets[k].channel, targets[k].generation) for k in range(count)]
        calls.append(asked)
        reports[1] = 10
        return c.ECUIO_ERR_REPORT_CHANGED if (1, 9) in asked else 0
    monkeypatch.setattr(module.lib, "ecuio_session_clear_module_codes", take)
    with havne.Session("mock://py") as s:
        def codes(channel=0):
            r = c.ecuio_module_codes_t()
            r.generation = reports[channel]
            r.flags = c.ECUIO_MODULE_CODES_COMPLETE
            return r
        saved = [s._read_here(codes(channel), channel) for channel in (0, 1, 2)]
        monkeypatch.setattr(s, "module_codes", codes)
        assert s.clear_module_codes([0, 1, 2], saved, confirm=True) == [5, None, 7]
        reports.update({0: 6, 2: 8})
        with pytest.raises(havne.Error) as e:
            s.clear_module_codes([0, 1, 2], saved, confirm=True)
        assert e.value.name == "REPORT_CHANGED"
    assert calls == [[(0, 5), (1, 9), (2, 7)], [(0, 5), (2, 7)], [(0, 5), (1, 9), (2, 7)]]


def test_a_module_clear_of_the_simulated_car_takes_its_codes():
    with havne.Session("mock://py") as s:
        s.start()
        saved = s.wait_module_codes(s.read_module_codes(0))
        assert saved.held == len(CODES)
        s.clear_module_codes(0, saved, confirm=True)
        until = time.monotonic() + 10
        while time.monotonic() < until and s.module_codes(0).clear == c.ECUIO_CLEAR_NONE:
            time.sleep(0.05)
        assert s.module_codes(0).clear == c.ECUIO_CLEAR_CLEARED
        done = c.ECUIO_MODULE_CODES_COMPLETE | c.ECUIO_MODULE_CODES_READING
        until = time.monotonic() + 10
        while time.monotonic() < until and s.module_codes(0).flags & done !=                 c.ECUIO_MODULE_CODES_COMPLETE:
            time.sleep(0.05)
        assert s.module_codes(0).held == 0
        with pytest.raises(havne.Error) as e:
            s.clear_module_codes(0, saved, confirm=True)
        assert e.value.name == "REPORT_CHANGED"
        assert not s.module_codes(0).flags & c.ECUIO_MODULE_CODES_CLEARING
