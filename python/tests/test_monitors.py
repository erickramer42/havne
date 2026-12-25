import pytest

import havne
from havne import c


def test_the_mock_lists_its_monitors_and_one_test_fails_its_limits():
    with havne.Session("mock://demo") as s:
        s.start()
        report = s.wait_monitors(s.read_monitors())
        assert report is not None
        assert report.outcome == c.ECUIO_MONITOR_OK
        assert (report.mids_listed, report.mids_read, report.count) == (4, 4, 5)
        assert report.flags == 0
        tests = report.tests[:report.count]
        assert [(t.mid, t.tid, t.verdict) for t in tests] == [
            (0x01, 0x01, c.ECUIO_MONITOR_VERDICT_PASS),
            (0x01, 0x02, c.ECUIO_MONITOR_VERDICT_PASS),
            (0x21, 0x01, c.ECUIO_MONITOR_VERDICT_FAIL),
            (0x39, 0x01, c.ECUIO_MONITOR_VERDICT_PASS),
            (0xA1, 0x01, c.ECUIO_MONITOR_VERDICT_PASS),
        ]


def test_a_known_id_is_scaled_and_an_unknown_one_stays_raw_with_its_id():
    with havne.Session("mock://demo") as s:
        s.start()
        tests = s.wait_monitors(s.read_monitors()).tests
        volts, percent, unknown, signed = tests[0], tests[2], tests[3], tests[4]
        assert volts.flags & c.ECUIO_MONITOR_TEST_SCALED
        assert (volts.unit, volts.value) == (b"V", 450)
        assert volts.scaled_value == pytest.approx(0.45)
        assert (percent.unit, percent.scaled_value, percent.scaled_max) == (b"%", 50.0, 30.0)
        assert not unknown.flags & c.ECUIO_MONITOR_TEST_SCALED
        assert (unknown.uas_id, unknown.unit, unknown.scaled_value) == (0x3A, b"", 0.0)
        assert (signed.value, signed.scaled_value, signed.scaled_min) == (0xFFFE, -2.0, -10.0)


def test_a_read_of_a_channel_the_session_lacks_is_refused():
    with havne.Session("mock://demo") as s:
        s.start()
        with pytest.raises(havne.Error) as e:
            s.read_monitors(channel=9)
        assert e.value.name == "INVALID_ARGUMENT"
        assert s.wait_monitors(10 ** 6, timeout_s=0.1) is None
