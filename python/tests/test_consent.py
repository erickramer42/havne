import hashlib
import json
import os
import subprocess
import time

import pytest

import havne

from conftest import PLUGINS, ROOT, Emulator, havne_cli, skip_or_fail, until

TALKER3 = os.path.join(ROOT, "tests", "fixtures", "plugins", "talker3.json")
FORMAT2 = os.path.join(ROOT, "tests", "fixtures", "plugins", "conversation.json")

def test_a_plugin_says_its_fingerprint_its_publisher_and_its_terms(tmp_path):
    p = havne.Plugin(TALKER3)
    assert len(p.fingerprint) == 64 and p.fingerprint == p.fingerprint.lower()
    assert p.publisher.name and p.publisher.terms_sha256
    assert p.terms
    assert hashlib.sha256(p.terms.encode("utf-8")).hexdigest() == p.publisher.terms_sha256
    assert p.conversation_ecus().keys() == {"pcm", "tcm"}
    p = havne.Plugin(FORMAT2)
    assert p.publisher is None and p.terms is None
    assert len(p.fingerprint) == 64
    assert p.conversation_ecus().keys() == {"pcm", "tcm"}, "the module it would talk to"
    with havne.ConsentStore(tmp_path / "consent.json") as store:
        with pytest.raises(havne.Error):
            store.give(p, "")
        assert store.records() == []

def test_give_is_refused_unless_it_is_shown_the_plugins_terms(tmp_path):
    p = havne.Plugin(TALKER3)
    with havne.ConsentStore(tmp_path / "consent.json") as store:
        for shown in ("", p.terms + " ", "something else", p.terms[:-1]):
            with pytest.raises(ValueError, match="terms"):
                store.give(p, shown)
        assert store.records() == []
        assert not (tmp_path / "consent.json").exists()
        for bad in ("", "zz" * 32, "ab" * 31):
            with pytest.raises(ValueError, match="64 hex"):
                store.find(bad)
        store.give(p, p.terms)
        store.withdraw("talker3")
        assert store.find(p.fingerprint) is None
    closed = havne.ConsentStore(tmp_path / "closed.json")
    closed.close()
    closed.close()
    with pytest.raises(ValueError, match="closed"):
        closed.records()

def test_the_store_gives_finds_lists_and_withdraws(tmp_path):
    p = havne.Plugin(TALKER3)
    path = tmp_path / "consent.json"
    with havne.ConsentStore(path) as store:
        assert store.find(p.fingerprint) is None and store.latest("talker3") is None
        record = store.give(p, p.terms)
        assert record.id == "talker3" and record.version == "1.0.0"
        assert record.fingerprint == p.fingerprint
        assert record.terms_sha256 == p.publisher.terms_sha256
        assert record.publisher == p.publisher.name
        assert abs(record.given_utc - time.time()) < 60
        assert store.find(p.fingerprint.upper()) == record
        assert store.latest("talker3") == record
        assert store.records() == [record]
        assert record.text_version == havne._ecuio.ECUIO_CONSENT_TEXT_VERSION
        assert record.set == havne._ecuio.ECUIO_CONSENT_SET_CONVERSATION
        assert store.asks_again(p) is None
        time.sleep(1.1)
        assert store.give(p, p.terms) == record, "a fingerprint given again keeps its second"
        assert len(store.records()) == 1
    with havne.ConsentStore(path) as again:
        assert again.records() == [record], "the give was on the disk"
        again.withdraw("talker3", p.fingerprint)
        assert again.records() == []
        with pytest.raises(havne.Error) as no_record:
            again.withdraw("talker3")
        assert no_record.value.name == "INVALID_ARGUMENT"
    with havne.ConsentStore(path) as last:
        assert last.records() == []

def test_a_record_made_before_the_text_version_asks_again(tmp_path):
    p = havne.Plugin(TALKER3)
    path = tmp_path / "consent.json"
    with havne.ConsentStore(path) as store:
        record = store.give(p, p.terms)
    with open(path, encoding="utf-8") as f:
        text = json.load(f)
    for entry in text["entries"]:
        del entry["text_version"], entry["set"]
    with open(path, "w", encoding="utf-8") as f:
        json.dump(text, f)
    with havne.ConsentStore(path) as store:
        assert store.find(p.fingerprint).text_version == 0
        assert store.asks_again(p) == \
            "Havne's consent text changed since this plugin was allowed."
        time.sleep(1.1)
        again = store.give(p, p.terms)
        assert again.given_utc > record.given_utc and store.asks_again(p) is None

def test_the_lines_are_cores_words_by_class():
    conversation = havne.consent_lines("conversation")
    assert conversation and all(x.text for x in conversation)
    assert conversation[0].id == havne.c.ECUIO_CONSENT_LINE_HAVNE_1
    assert havne.consent_lines(["conversation", "read"]) == conversation
    with pytest.raises(ValueError):
        havne.consent_lines("flash")
    with pytest.raises(ValueError):
        havne.consent_lines([])
    data = havne.Plugin(os.path.join(PLUGINS, "example-car"))
    assert data.consent_classes == () and havne.consent_lines(data) == []
    assert havne.consent_title(data) is None
    assert havne.consent_title(["conversation", "read"]) == \
        "Allow this plugin to unlock and read your car's modules?"
    assert havne.consent_title("write", "Talker", "1.0.0", allow=True) == \
        "Allow Talker 1.0.0 to unlock and write to your car's modules."

def test_a_plugins_consent_shows_its_plans_classes(tmp_path):
    writer = os.environ.get("HAVNE_DUMP_FIXTURE")
    if not writer or not os.path.exists(writer):
        skip_or_fail("no cli_dump_fixture (HAVNE_DUMP_FIXTURE)")
    dump, flash = tmp_path / "dump.json", tmp_path / "flash.json"
    assert subprocess.run([writer, str(dump), str(tmp_path / "k.json"),
                           str(tmp_path / "c.json")]).returncode == 0
    assert subprocess.run([writer, "--flash", str(flash)]).returncode == 0
    keys = {}
    for name, path, classes in (("talker", TALKER3, ("conversation",)),
                                ("dump", str(dump), ("conversation", "read")),
                                ("flash", str(flash), ("conversation", "write"))):
        p = havne.Plugin(path)
        assert p.consent_classes == classes, name
        keys[name] = [x.key for x in havne.consent_lines(p)]
    assert keys["talker"] == keys["dump"] == keys["flash"] == \
        ["asks", "blurb-plugin", "this-version", "not-a-confirmation"]

def test_each_confirmation_has_cores_lines():
    flash = havne.confirm_lines("flash", 2, 1)
    assert [x.key for x in flash] == ["lockout-count", "power", "no-undo", "own-restore", "blurb-write"]
    assert not any(x.behind or x.heading for x in flash)
    repeat = havne.confirm_lines("flash", 2, 1, repeat=True)
    assert [x.key for x in repeat] == [x.key for x in flash if x.action]
    assert [x.key for x in havne.confirm_lines("dump", 2, 1)] == \
        ["engine-state", "lockout-count", "power-read", "blurb-read"]
    assert "recovery" in [x.key for x in havne.confirm_lines("recovery", 2, 1)]
    with pytest.raises(ValueError):
        havne.confirm_lines("erase", 2, 1)
    with pytest.raises(ValueError):
        havne.confirm_lines("dump", 2, 1, repeat=True)
    closing = [x.key for x in havne.confirm_lines("dump", 2, 1, clear="every", routine=True)]
    assert "closing-routine" in closing and not [k for k in closing if k.startswith("clear")]
    for bad in ({"clear": "all"}, {"confirm": "unlock", "clear": "module"},
                {"confirm": "unlock", "routine": True}, {"confirm": "unlock", "modules": True}):
        with pytest.raises(ValueError):
            havne.confirm_lines(**{"confirm": "dump", "attempts": 2, "failed": 1, **bad})

def test_every_line_reaches_a_screen_filled():
    count = [x.text for x in havne.confirm_lines("unlock", 12, 345) if x.key == "lockout-count"]
    assert count == ["This run will make 12 unlock attempts, one for each session it reads "
                     "or writes in. This module has 345 failed attempts on record."]
    one = [x.text for x in havne.confirm_lines("unlock", 1, 1) if x.key == "lockout-count"]
    assert one == ["This run will make 1 unlock attempt, one for each session it reads "
                   "or writes in. This module has 1 failed attempt on record."]
    shown = havne.consent_lines(["conversation", "read", "write"], "Talker", "1.2.3")
    assert shown[0].text.startswith("Talker 1.2.3 asks")
    for kind in ("unlock", "dump", "flash", "restore-copy", "restore-file", "recovery"):
        shown += havne.confirm_lines(kind, 1, 0)
    assert not [x.key for x in shown if "[" in x.text or "{" in x.text]
    assert havne.consent_fill("{name}{version}[K][N]{name}", "a{version}", "b", 0, 4294967295) \
        == "a{version}b04294967295a{version}"

@pytest.fixture
def emulator():
    havne_cli()
    emu = Emulator()
    yield emu
    emu.close()

def unlock_is(s, what):
    c = s.conversation("pcm")
    return c if c.unlock == what else None

def test_a_session_applies_a_consent_only_with_a_record(tmp_path, emulator):
    p = havne.Plugin(TALKER3)
    with havne.ConsentStore(tmp_path / "consent.json") as store:
        with havne.Session(emulator.uri(), plugin=p) as s:
            assert s.wants_consent
            with pytest.raises(havne.Error) as none:
                s.apply_consent(store)
            assert none.value.name == "CONSENT_REQUIRED"
            s.start()
            time.sleep(1.0)
            assert s.conversation("pcm").state == "none", "no record: no code talks"
        store.give(p, p.terms)
        with havne.Session(emulator.uri(), plugin=p) as s:
            s.apply_consent(store)
            assert not s.wants_consent
            s.start()
            until("the module's conversation talks",
                  lambda: s.conversation("pcm").state == "talking")
    with havne.Session("mock://py") as plain:
        assert not plain.wants_consent
        with havne.ConsentStore(tmp_path / "other.json") as store, \
                pytest.raises(ValueError, match="plugin="):
            plain.apply_consent(store)

DECLARING = (
    '{"havne_signals": 1, "name": "Declaring", "source": {"name": "t"}, '
    '"ecus": [{"id": "pcm", "rx": "7E8", "session": "extended"}], '
    '"signals": [{"key": "a", "name": "A", "ecu": "pcm", "read": '
    '{"service": "22", "number": "1E1C"}, "field": {"byte": 0, "bits": 16}}]}')

def test_an_own_files_record_is_listed_and_withdrawn_without_an_id(tmp_path):
    print_ = hashlib.sha256(DECLARING.encode("utf-8")).hexdigest()
    path = tmp_path / "consent.json"
    path.write_text('{"havne_consent_store":1,"entries":[{"file":"My car.json",'
                    f'"fingerprint":"{print_}","given_utc":1700000000}}]}}')
    with havne.ConsentStore(path) as store:
        [record] = store.records()
        assert record.name == "My car.json" and record.id == ""
        assert record.flags == havne.c.ECUIO_CONSENT_RECORD_FILE
        assert record.fingerprint == print_
        store.withdraw(None, print_)
        assert store.records() == []

def test_a_declared_session_is_asked_only_with_its_files_record(tmp_path, emulator):
    print_ = hashlib.sha256(DECLARING.encode("utf-8")).hexdigest()
    uri = emulator.uri("declaring").replace("plugin.declaring.base", "user.declaring")
    with havne.ConsentStore(tmp_path / "consent.json") as store:
        with havne.Session(uri, signals=havne.SignalFile(DECLARING)) as s:
            assert s.declared_prints == [(0x7E8, print_)]
            s.apply_consent(store)
            s.start()
            time.sleep(1.5)
            assert s.session_state() is None, "no record: the declaration asks nothing"
    path = tmp_path / "held.json"
    path.write_text('{"havne_consent_store":1,"entries":[{"file":"Declaring.json",'
                    f'"fingerprint":"{print_}","given_utc":1700000000,'
                    '"text_version":4,"set":1}]}')
    with havne.ConsentStore(path) as store:
        with havne.Session(uri, signals=havne.SignalFile(DECLARING)) as s:
            s.apply_consent(store)
            s.start()
            until("the declared session is asked", lambda: s.session_state() is not None)

def test_an_ecu_is_named_by_the_plugins_id_or_a_channel_number(tmp_path, emulator):
    p = havne.Plugin(TALKER3)
    with havne.Session(emulator.uri(), plugin=p) as s:
        assert s.conversation("pcm").rx_id == p.conversation_ecus()["pcm"]
        channel = [rx for rx, _ in s.modules].index(p.conversation_ecus()["pcm"])
        assert s.conversation("pcm") == s.conversation(channel)
        with pytest.raises(ValueError, match="talks to no ECU"):
            s.conversation("nope")
        with pytest.raises(havne.Error) as bad:
            s.conversation(99)
        assert bad.value.name == "INVALID_ARGUMENT"

def unlock_plugins(tmp_path):
    writer = os.environ.get("HAVNE_UNLOCK_FIXTURE")
    if not writer or not os.path.exists(writer):
        skip_or_fail("no cli_unlock_fixture (HAVNE_UNLOCK_FIXTURE)")
    right, wrong = tmp_path / "right.json", tmp_path / "wrong.json"
    done = subprocess.run([writer, str(right), str(wrong)], capture_output=True)
    assert done.returncode == 0, done.stderr
    return havne.Plugin(str(right)), havne.Plugin(str(wrong))

def word(session, ecu, level, seconds=20):
    end = time.time() + seconds
    while time.time() < end:
        try:
            return session.unlock(ecu, level)
        except havne.TooSoon as soon:
            if soon.wait_ms:
                raise
        except havne.Error as e:
            if e.name != "REPORT_CHANGED":
                raise
        time.sleep(0.05)
    raise AssertionError("the word was never taken")

def session_with_consent(emu, plugin, tmp_path, name):
    store = havne.ConsentStore(tmp_path / f"{name}-consent.json")
    store.give(plugin, plugin.terms)
    s = havne.Session(emu.uri("talker"), plugin=plugin)
    s.security_store(tmp_path / f"{name}-security.json", "bench")
    s.apply_consent(store)
    store.close()
    return s

def test_the_right_key_opens_the_level_and_the_word_goes_once(tmp_path, emulator):
    right, _ = unlock_plugins(tmp_path)
    with session_with_consent(emulator, right, tmp_path, "right") as s:
        s.start()
        until("talking", lambda: s.conversation("pcm").state == "talking")
        shown = s.conversation("pcm")
        assert shown.kept and shown.unlock in ("none", "waiting") and shown.failed == 0
        assert word(s, "pcm", 1) >= 0
        done = until("unlocked", lambda: unlock_is(s, "unlocked"))
        assert done.failed == 0 and done.level == 1
        s.unlock("pcm", 1)
        again = until("already unlocked", lambda: unlock_is(s, "already_unlocked"))
        assert again.failed == 0

def test_the_wrong_key_is_a_failed_attempt_and_the_delay_refuses_the_next(tmp_path, emulator):
    _, wrong = unlock_plugins(tmp_path)
    with session_with_consent(emulator, wrong, tmp_path, "wrong") as s:
        s.start()
        until("talking", lambda: s.conversation("pcm").state == "talking")
        word(s, "pcm", 1)
        failed = until("failed", lambda: unlock_is(s, "failed"))
        assert failed.failed == 1
        with pytest.raises(havne.TooSoon) as soon:
            s.unlock("pcm", 1)
        assert 0 < soon.value.wait_ms <= 60000

def test_a_stale_generation_changes_nothing(tmp_path, emulator):
    right, _ = unlock_plugins(tmp_path)
    with session_with_consent(emulator, right, tmp_path, "stale") as s:
        s.start()
        until("talking", lambda: s.conversation("pcm").state == "talking")
        with pytest.raises(havne.Error) as changed:
            s.unlock("pcm", 1, generation=s.conversation("pcm").generation + 1000)
        assert changed.value.name == "REPORT_CHANGED"
        assert s.conversation("pcm").unlock in ("none", "waiting")

def scripted(s, monkeypatch, *states):
    """The session's report walking through (state, fault) pairs, the last for good"""
    seen = iter(states)
    last = []

    def report(channel):
        last[:] = [next(seen, None) or last[0]]
        r = havne.c.ecuio_channel_conversation_t()
        r.state, r.fault = last[0]
        return r

    monkeypatch.setattr(s, "_report", report)

def test_wait_talking_returns_on_talk_and_raises_on_refusal_end_or_time(monkeypatch):
    c = havne.c
    with havne.Session("mock://py") as s:
        scripted(s, monkeypatch, (c.ECUIO_CONVERSATION_NONE, 0),
                 (c.ECUIO_CONVERSATION_UNBEGUN, 0), (c.ECUIO_CONVERSATION_TALKING, 0))
        assert s.wait_talking(0, timeout_s=5).state == "talking"
        scripted(s, monkeypatch, (c.ECUIO_CONVERSATION_DECLINED, 0))
        with pytest.raises(havne.Error, match="declined") as refused:
            s.wait_talking(0)
        assert refused.value.name == "REQUEST_FAILED"
        scripted(s, monkeypatch, (c.ECUIO_CONVERSATION_FAULTED, c.ECUIO_CONVERSATION_FAULT_KEY))
        with pytest.raises(havne.Error, match="fault ended.*key"):
            s.wait_talking(0)
        scripted(s, monkeypatch, (c.ECUIO_CONVERSATION_ENDED, 0))
        with pytest.raises(havne.Error) as ended:
            s.wait_talking(0)
        assert ended.value.name == "SESSION_CLOSED"
        scripted(s, monkeypatch, (c.ECUIO_CONVERSATION_UNBEGUN, 0))
        with pytest.raises(TimeoutError, match="unbegun"):
            s.wait_talking(0, timeout_s=0.1)
