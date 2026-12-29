import pytest

import havne
from havne import c


def test_a_read_and_a_session_come_back_as_answers_with_the_pairs_timing():
    with havne.Session("mock://demo") as s:
        s.start()
        answer = s.request(0x7E0, 0x7E8, b"\x22\xF1\x95")
        assert answer.state == "answered"
        assert answer.reply == b"\x62\xF1\x95M1.0"
        assert (answer.p2_ms, answer.p2star_ms) == (50, 5000)
        answer = s.request(0x7E0, 0x7E8, [0x10, 0x03], timeout=0.5)
        assert answer.reply == b"\x50\x03\x00\x19\x01\x2C"
        assert (answer.p2_ms, answer.p2star_ms) == (25, 3000)
        assert answer.flags & c.ECUIO_RAW_ANSWER_TIMING_HEARD
        refused = s.request(0x7E0, 0x7E8, b"\x22\x12\x34")
        assert (refused.state, refused.nrc) == ("refused", 0x31)


def test_a_write_is_not_allowed_and_a_pair_that_is_no_module_is_refused():
    with havne.Session("mock://demo") as s:
        s.start()
        for payload in (b"\x2E\xF1\x90\x00", b"\x10\x02", b"\x27\x01", b"\x11\x01"):
            answer = s.request(0x7E0, 0x7E8, payload)
            assert answer.state == "not-allowed"
            assert answer.reply == b""
        with pytest.raises(havne.Error) as refused:
            s.request(0x7E1, 0x7E9, b"\x22\xF1\x90")
        assert refused.value.name == "INVALID_ARGUMENT"
        with pytest.raises(ValueError):
            s.request(0x7E0, 0x7E8, b"")
        for tx, rx in ((-1, 0x7E8), (0x7E0, 0x20000000), (0x1_0000_07E0, 0x7E8)):
            with pytest.raises(ValueError, match="no CAN ID"):
                s.request(tx, rx, b"\x22\xF1\x90")
