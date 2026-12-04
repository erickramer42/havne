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


def test_the_loop_reads_every_module_in_order():
    with havne.Session("mock://py") as s:
        s.start()
        reports, not_reached = s.read_all_module_codes()
    assert not_reached == 0 and [r.rx_id for r in reports] == [0x7E8]
    assert written(reports[0], reports[0].held) == CODES


def test_the_words_come_from_core():
    assert havne.dtc_format_uds(0x012800) == "P0128-00"
    assert havne.dtc_format_uds(0x012800, c.ECUIO_DTC_FORMAT_J1939) == "0x012800"
    assert havne.dtc_title_uds(0x030100) == "Cylinder 1 Misfire Detected"
    assert havne.dtc_title_uds(0x012800, c.ECUIO_DTC_FORMAT_J1939) is None
    assert [havne.dtc_status_state(x) for x in (0x01, 0x08)] == ["Active", "Not now"]
    assert [havne.dtc_status_class(x) for x in (0x08, 0x04, 0x20, 0x01)] == \
        ["Stored", "Pending", "History", None]


def test_a_code_in_the_standard_list_is_marked():
    with havne.Session("mock://py") as s:
        s.start()
        report = s.wait_module_codes(s.read_module_codes(0))
        standard = s.diagnostics(0)
    assert havne.module_code_emissions_lists(standard, 0x030100) == ["stored"]
    assert havne.module_code_emissions_lists(standard, 0x012800) == []
    assert havne.module_code_emissions_lists(standard, 0x030100,
                                             c.ECUIO_DTC_FORMAT_J1939) == []
    assert report.held == 4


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


def stubbed(flags_list, read_id=1):
    reports = []
    for flags in flags_list:
        r = c.ecuio_module_codes_t()
        r.flags = flags
        r.read_id = read_id
        reports.append(r)
    return iter(reports)


def test_a_report_still_reading_is_not_the_end(monkeypatch):
    with havne.Session("mock://py") as s:
        seen = stubbed([c.ECUIO_MODULE_CODES_READING, c.ECUIO_MODULE_CODES_COMPLETE])
        monkeypatch.setattr(s, "module_codes", lambda channel=0: next(seen))
        report = s.wait_module_codes(1, timeout_s=5)
        assert report.flags & c.ECUIO_MODULE_CODES_COMPLETE
        assert next(seen, None) is None


def test_an_earlier_reads_report_is_not_the_one_waited_for(monkeypatch):
    with havne.Session("mock://py") as s:
        old = c.ecuio_module_codes_t()
        old.flags = c.ECUIO_MODULE_CODES_COMPLETE
        old.read_id = 1
        monkeypatch.setattr(s, "module_codes", lambda channel=0: old)
        assert s.wait_module_codes(2, timeout_s=0.1) is None


def test_a_module_that_could_not_be_opened_is_not_reached(monkeypatch):
    with havne.Session("mock://py") as s:
        s.start()
        closed = c.ecuio_module_codes_t()
        closed.flags = c.ECUIO_MODULE_CODES_COMPLETE | c.ECUIO_MODULE_CODES_NOT_OPENED
        closed.read_id = 1
        monkeypatch.setattr(s, "module_codes", lambda channel=0: closed)
        reports, not_reached = s.read_all_module_codes()
    assert reports == [] and not_reached == 1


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
def test_a_module_clear_passes_the_caller_s_word(monkeypatch, running, moving, flags):
    from havne import session as module
    calls = []

    def take(handle, targets, count, given):
        calls.append(([(targets[k].channel, targets[k].generation, targets[k].group)
                       for k in range(count)], given))
        return 0
    monkeypatch.setattr(module.lib, "ecuio_session_clear_module_codes", take)
    with havne.Session("mock://py") as s:
        assert s.clear_module_codes(0, s.module_codes(0), confirm=True,
                                    engine_running=running, moving=moving) == 0
    assert calls == [([(0, 0, c.ECUIO_MODULE_CLEAR_ALL)], flags)]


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
