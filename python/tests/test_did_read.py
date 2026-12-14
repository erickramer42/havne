import pytest

import havne
from havne import c


def read(s, dids):
    answer = s.wait_did_answer(s.read_dids(dids))
    assert answer is not None
    return answer


def test_the_mock_echoes_in_request_order_and_drops_what_it_lacks():
    with havne.Session("mock://demo") as s:
        s.start()
        answer = read(s, [0xF195, 0xF186])
        assert answer.state == c.ECUIO_DID_READ_ANSWERED
        assert havne.Session.did_records(answer) == [(0xF195, b"M1.0"), (0xF186, b"")]
        answer = read(s, [0x1234, 0xF186, 0xF18A])
        assert havne.Session.did_records(answer) == [(0x1234, None), (0xF186, b""),
                                                     (0xF18A, b"HV")]


def test_a_refusal_comes_with_its_code():
    with havne.Session("mock://demo") as s:
        s.start()
        answer = read(s, [0x1234])
        assert answer.state == c.ECUIO_DID_READ_REFUSED
        assert answer.nrc == 0x31
        assert havne.Session.did_records(answer) == [(0x1234, None)]


def test_a_read_outside_one_to_six_dids_or_a_waiting_wait_is_refused():
    with havne.Session("mock://demo") as s:
        s.start()
        for dids in ([], list(range(7))):
            with pytest.raises(ValueError):
                s.read_dids(dids)
        with pytest.raises(havne.Error) as e:
            s.read_dids([0xF186], channel=9)
        assert e.value.name == "INVALID_ARGUMENT"
        assert s.wait_did_answer(10 ** 6, timeout_s=0.1) is None
