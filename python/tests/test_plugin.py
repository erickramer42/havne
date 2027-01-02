import json
import os
import shutil
import stat

import pytest

import havne
import havne.signals
from havne._core import lib

from conftest import PLUGINS, ROOT, SIGNALS

def test_the_example_plugin_loads_and_a_session_decodes_through_a_variant():
    p = havne.Plugin(os.path.join(PLUGINS, "example-sim"))
    assert p.id == "example-sim"
    assert p.variants[0] == "base" and len(p.variants) >= 2
    assert p.register("base") == "plugin.example-sim.base"
    with havne.Session("mock://py", plugin=p, variant=p.variants[1]) as s:
        assert "profile=plugin.example-sim." + p.variants[1] in s.uri
        assert s.signals, "the variant's signals"

def test_a_packed_plugin_loads_with_no_read_callback():
    p = havne.Plugin(os.path.join(ROOT, "tests", "fixtures", "plugins", "packed.json"))
    assert p.id == "packed"
    assert p.variants == ["base"]
    assert oil_name(p) == "Oil Temp"
    assert p.requires_core == (0, 7, 2)
    folder = os.path.join(PLUGINS, "example-sim")
    with open(os.path.join(folder, "manifest.json"), encoding="utf-8") as f:
        said = json.load(f)["requires"]["core"]
    assert havne.Plugin(folder).requires_core == tuple(int(n) for n in said.split("."))

def copy_of_the_example(folder, plugin_id, oil_name):
    shutil.copytree(os.path.join(PLUGINS, "example-sim"), folder)
    for name, old, new in (("manifest.json", '"id": "example-sim"', f'"id": "{plugin_id}"'),
                           ("data/base.json", '"name": "Oil Temp"', f'"name": "{oil_name}"')):
        path = os.path.join(folder, name)
        with open(path, encoding="utf-8") as f:
            body = f.read()
        assert body.count(old) == 1, name
        with open(path, "w", encoding="utf-8") as f:
            f.write(body.replace(old, new))
    return folder

def oil_name(plugin):
    d = lib.ecuio_plugin_variant_find(plugin._handle, 0, b"oil_temp")
    return d.contents.name.decode("utf-8")

def test_a_read_that_raises_is_a_file_that_cannot_be_read(tmp_path, monkeypatch):
    folder = copy_of_the_example(str(tmp_path / "raises"), "raises", "Oil Temp")
    real_open = open

    def raising_open(path, *args, **kwargs):
        if os.path.basename(path) != "manifest.json":
            raise RuntimeError("not a file system error")
        return real_open(path, *args, **kwargs)

    monkeypatch.setattr(havne.signals, "open", raising_open, raising=False)
    with pytest.raises(havne.Error) as e:
        havne.Plugin(folder)
    assert e.value.name == "INVALID_ARGUMENT"
    assert "data/base.json" in e.value.detail, e.value.detail

def a_link_at(monkeypatch, linked):
    real = os.lstat

    def lstat(path, *args, **kwargs):
        st = real(path, *args, **kwargs)
        if os.path.abspath(path) == os.path.abspath(linked):
            return os.stat_result((stat.S_IFLNK | 0o777,) + tuple(st)[1:])
        return st

    monkeypatch.setattr(os, "lstat", lstat)

def test_a_link_in_the_folder_is_not_followed_out_of_it(tmp_path, monkeypatch):
    folder = copy_of_the_example(str(tmp_path / "linked"), "linked", "Oil Temp")
    a_link_at(monkeypatch, os.path.join(folder, "data", "base.json"))
    with pytest.raises(havne.Error) as e:
        havne.Plugin(folder)
    assert e.value.name == "INVALID_ARGUMENT"
    assert "data/base.json" in e.value.detail, e.value.detail

    a_link_at(monkeypatch, os.path.join(folder, "manifest.json"))
    with pytest.raises(OSError) as e:
        havne.Plugin(folder)
    assert "no regular file" in str(e.value)

class ReparsePoint:
    """A file's lstat result with Windows' reparse attribute and a tag"""

    def __init__(self, st, tag):
        self.st_mode = st.st_mode
        self.st_file_attributes = 0x400
        self.st_reparse_tag = tag

def a_reparse_point_at(monkeypatch, at, tag):
    real = os.lstat

    def lstat(path, *args, **kwargs):
        st = real(path, *args, **kwargs)
        if os.path.abspath(path) == os.path.abspath(at):
            return ReparsePoint(st, tag)
        return st

    monkeypatch.setattr(os, "lstat", lstat)

def test_a_cloud_placeholder_is_read_and_a_junction_is_not(tmp_path, monkeypatch):
    folder = copy_of_the_example(str(tmp_path / "cloud"), "cloud", "Oil Temp")
    data = os.path.join(folder, "data", "base.json")
    a_reparse_point_at(monkeypatch, data, 0x9000001A)
    assert oil_name(havne.Plugin(folder)) == "Oil Temp"
    a_reparse_point_at(monkeypatch, os.path.join(folder, "data"), 0x9000001A)
    assert oil_name(havne.Plugin(folder)) == "Oil Temp"

    a_reparse_point_at(monkeypatch, data, 0xA0000003)
    with pytest.raises(havne.Error) as e:
        havne.Plugin(folder)
    assert e.value.name == "INVALID_ARGUMENT"
    assert "data/base.json" in e.value.detail, e.value.detail

def test_a_data_file_that_is_no_regular_file_is_not_read(tmp_path):
    folder = copy_of_the_example(str(tmp_path / "dir"), "dir", "Oil Temp")
    data = os.path.join(folder, "data", "base.json")
    os.remove(data)
    os.mkdir(data)
    with pytest.raises(havne.Error) as e:
        havne.Plugin(folder)
    assert e.value.name == "INVALID_ARGUMENT"
    assert "data/base.json" in e.value.detail, e.value.detail

def test_a_data_file_is_read_no_further_than_core_takes(tmp_path, monkeypatch):
    folder = copy_of_the_example(str(tmp_path / "big"), "big", "Oil Temp")
    with open(os.path.join(folder, "data", "base.json"), "ab") as f:
        f.write(b" " * (2 * havne.c.ECUIO_SIGNAL_FILE_MAX_BYTES))
    real_open, asked = open, []

    class Recorded:
        def __init__(self, f):
            self.f = f

        def __enter__(self):
            return self

        def __exit__(self, *exc):
            self.f.close()

        def read(self, size=-1):
            asked.append(size)
            return self.f.read(size)

    def recording_open(path, *args, **kwargs):
        f = real_open(path, *args, **kwargs)
        return f if os.path.basename(path) == "manifest.json" else Recorded(f)

    monkeypatch.setattr(havne.signals, "open", recording_open, raising=False)
    with pytest.raises(havne.Error) as e:
        havne.Plugin(folder)
    assert e.value.name == "INVALID_ARGUMENT"
    assert asked == [havne.c.ECUIO_SIGNAL_FILE_MAX_BYTES + 1], asked

def test_a_plugin_says_the_key_each_signal_of_a_variant_is_kept_under():
    p = havne.Plugin(os.path.join(PLUGINS, "example-sim"))
    base = p.keys()
    assert base[0] == "7E8:4104:2.0:8", "obd2's first signal: the variant extends it"
    assert base[-2:] == ["7E9:62F411:3.0:8", "boost"], (
        "a DID by its address, a computed signal by its author's key")
    assert len(set(base)) == len(base)
    newer = p.keys("my2019")
    assert "7E9:62F412:3.0:16" in newer and "7E9:62F412:3.0:16" not in base
    assert p.key_of("Oil Temp") == "7E8:62F40D:3.0:8"
    assert p.key_of("Clutch Slip", "my2019") == "7E9:62F412:3.0:16"
    assert p.key_of("7E9:62F412:3.0:16", "my2019") == "7E9:62F412:3.0:16"
    with pytest.raises(havne.Error, match="no signal with the key or name 'Clutch Slip'"):
        p.key_of("Clutch Slip", "base")

def test_a_plugin_says_a_variant_s_expression(tmp_path):
    (tmp_path / "manifest.json").write_text(
        '{"havne_plugin": 1, "id": "chained", "name": "Chained", "version": "1.0.0", '
        '"requires": {"core": "0.1.0"}, "source": {"name": "Havne\'s tests"}, '
        '"tiers": ["data"], "ecus": [{"id": "pcm", "rx": "7E8"}], '
        '"variants": [{"id": "plain", "files": ["a.json"]}, '
        '{"id": "chain", "files": ["a.json", "b.json"]}]}')
    (tmp_path / "a.json").write_text(
        '{"havne_signals": 1, "signals": [{"key": "oil", "name": "Oil", '
        '"read": {"service": "22", "number": "F40D"}, "field": {"byte": 0}, '
        '"offset": -40, "unit": "degC"}]}')
    (tmp_path / "b.json").write_text(
        '{"havne_signals": 2, "signals": ['
        '{"key": "hot", "name": "Hot", "kind": "computed", "expr": "if(oil > 100, 1, 0)"}, '
        '{"key": "hot_twice", "name": "Hot Twice", "kind": "computed", "expr": "hot * 2"}]}')
    plugin = havne.Plugin(str(tmp_path))
    assert plugin.expr("hot") is None, "the first variant has no such signal"
    assert plugin.expr("oil", "chain") is None, "a number signal has none"
    assert plugin.expr("hot", "chain") == "if(oil > 100, 1, 0)"
    assert plugin.expr("hot_twice", "chain") == "hot * 2"
    assert plugin.expr("no_such_signal", "chain") is None
    assert plugin.format() == 1, "the first variant's, when none is named"
    assert plugin.format("chain") == 2, "the newest among its files"

def fixture_text(name):
    with open(os.path.join(SIGNALS, name), "rb") as f:
        return f.read().replace(b"\r\n", b"\n").decode("utf-8")

def loaded(tmp_path, text, name="p.json"):
    path = tmp_path / name
    path.write_text(text, encoding="utf-8", newline="\n")
    return havne.Plugin(str(path))

def test_a_signal_file_wraps_and_a_variant_goes_in_and_out(tmp_path):
    wrapped = havne.Plugin.wrap(fixture_text("extras.json"))
    p = loaded(tmp_path, wrapped, "a.json")
    assert (p.id, p.version, p.variants) == ("desk-extras", "1.0.0", ["base"])
    assert len(p.lineage) == 32

    put = havne.Plugin.put_variant(wrapped, fixture_text("gauges.json").encode("utf-8"))
    assert isinstance(put, havne.PutVariant) and put.notes == ""
    renamed = havne.Plugin.put_variant(put.text, fixture_text("modules.json"), "modules")
    assert "'tcm' is 'tcm_2'" in renamed.notes, renamed.notes
    dropped = havne.Plugin.drop_variant(renamed.text, "gauged-extras")
    assert loaded(tmp_path, dropped, "c.json").variants == ["base", "modules"]

def test_what_core_refuses_raises_its_words():
    with pytest.raises(havne.Error) as refused:
        havne.Plugin.wrap(fixture_text("refused.json"))
    assert refused.value.call == "ecuio_plugin_wrap" and "line " in refused.value.detail
    with pytest.raises(havne.Error) as no_wmi:
        havne.Plugin.wrap(fixture_text("extras.json"), years=(2015, 2020))
    assert "wmi" in no_wmi.value.detail
    wrapped = havne.Plugin.wrap(fixture_text("extras.json"))
    with pytest.raises(havne.Error) as last:
        havne.Plugin.drop_variant(wrapped, "base")
    assert last.value.call == "ecuio_plugin_drop_variant" and last.value.detail
    with pytest.raises(havne.Error) as bad:
        havne.Plugin.put_variant("{}", fixture_text("gauges.json"))
    assert bad.value.call == "ecuio_plugin_put_variant"

def test_a_variants_text_reads_back_and_moves_into_another_plugin(tmp_path):
    put = havne.Plugin.put_variant(havne.Plugin.wrap(fixture_text("extras.json")),
                                   fixture_text("gauges.json"))
    p = loaded(tmp_path, put.text)
    text = p.variant_text("gauged-extras")
    assert json.loads(text)["havne_signals"] in (1, 2)
    again = havne.SignalFile(text)
    assert again.name == "Desk extras" and again.gauge("coolant") is not None
    mine = loaded(tmp_path, havne.Plugin.put_variant(
        havne.Plugin.wrap(fixture_text("modules.json")), text, "copied").text, "m.json")
    assert mine.variants == ["base", "copied"]
    assert mine.gauge("coolant", "copied") == p.gauge("coolant", "gauged-extras")
    assert p.variant_text() == p.variant_text("base")

def test_a_plugins_pages_are_its_manifests_the_same_packed(tmp_path):
    folder = os.path.join(ROOT, "tests", "fixtures", "plugins", "pages")
    p = havne.Plugin(folder)
    pages = p.pages()
    assert [(path, form) for path, form, _ in pages] == [
        ("pages/engine-phone.json", "phone"), ("pages/engine-desktop.json", "desktop")]
    phone = json.loads(pages[0][2])
    assert phone["form"] == "phone" and phone["pages"][0]["name"] == "Engine"
    with open(os.path.join(folder, "manifest.json"), encoding="utf-8") as f:
        manifest = json.load(f)
    manifest["files"] = {}
    for rel in ["data/base.json", "data/turbo.json"] + manifest["pages"]:
        with open(os.path.join(folder, rel), encoding="utf-8") as f:
            manifest["files"][rel] = json.load(f)
    packed = tmp_path / "pages.havne-plugin.json"
    packed.write_text(json.dumps(manifest, ensure_ascii=False), encoding="utf-8")
    assert havne.Plugin(str(packed)).pages() == pages
    assert havne.Plugin(os.path.join(PLUGINS, "example-sim")).pages() == []

def test_a_plugin_lists_its_plans_and_one_with_none_lists_nothing():
    p = havne.Plugin(os.path.join(ROOT, "tests", "fixtures", "plugins", "operation.json"))
    plans = p.operations()
    assert [(o.id, o.kind, o.class_, o.images) for o in plans] == [
        ("copy-memory", "dump", "read", 65536), ("copy-calibration", "dump", "read", 4096),
        ("copy-boot", "dump", "read", 2048)]
    assert plans[0].title == "Copy the module's memory"
    assert {plans[0].rx, plans[1].rx} <= set(p.conversation_ecus().values())
    assert plans[0].rx != plans[1].rx
    assert havne.Plugin(os.path.join(PLUGINS, "example-sim")).operations() == []
