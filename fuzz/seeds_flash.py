import json


def flash(steps=2, sectors=2, sector_bytes=512, dfi=False, three=False, copy=False,
          start=0, pass_len=1, size_bytes=4, wire=4095, block=0x0402, mask=0, helper=None):
    shape = ((steps - 1) | (sectors - 1) << 1 | (8 if dfi else 0) | (0x10 if three else 0) |
             (0x20 if copy else 0) | start << 6)
    n = sector_bytes - 1
    kernel = 0 if helper is None else 0x10 | helper << 5
    return bytes([shape, n & 0xFF, n >> 8, (pass_len - 1) | (size_bytes - 1) << 2 | kernel,
                  wire & 0xFF, wire >> 8, block & 0xFF, block >> 8, mask])


def flash_seeds():
    one = flash(steps=1, sectors=1, sector_bytes=16)
    two = flash()
    head = bytes([0]) + bytes(4)
    return {
        "flash_whole": two,
        "flash_three_address_bytes": flash(three=True, size_bytes=2, sector_bytes=200),
        "flash_three_sectors": flash(sectors=3),
        "flash_dfi": flash(dfi=True),
        "flash_listed": flash(sectors=4, start=2, mask=0b10010010),
        "flash_copy_source": flash(copy=True, start=1, mask=0b1010),
        "flash_blocks_of_one": flash(steps=1, sectors=1, sector_bytes=40, block=3),
        "flash_counter_wraps": flash(steps=1, sectors=1, sector_bytes=600, block=4),
        "flash_wire_small": flash(wire=64),
        "flash_wire_too_small": flash(wire=2),
        "flash_pass_of_four": flash(pass_len=4),
        "flash_erase_refused": one + bytes([0, 0, 4, 0x22]),
        "flash_erase_silent": one + bytes([0, 0, 3]),
        "flash_erase_pending": one + bytes([0, 0, 4, 0x40, 0]),
        "flash_erase_pending_then_silent": one + bytes([0, 0, 4, 0x40, 3]),
        "flash_erase_echo_wrong": one + bytes([0, 0, 5]),
        "flash_open_refused": one + bytes([0, 0, 0, 0, 4, 0x70]),
        "flash_open_named_wide": one + bytes([0, 0, 0, 0, 7, 6, 0x74, 0x40, 0, 0, 0x10, 0]),
        "flash_open_named_small": one + bytes([0, 0, 0, 0, 7, 3, 0x74, 0x10, 0x02]),
        "flash_block_again": one + head + bytes([0, 4, 0x41]),
        "flash_block_again_twice": one + head + bytes([0, 4, 0x41, 0, 4, 0x41]),
        "flash_block_paused": one + head + bytes([0, 4, 0x42]),
        "flash_block_paused_busy": one + head + bytes([0, 4, 0x43]),
        "flash_block_refused": one + head + bytes([0, 4, 0x31]),
        "flash_block_counter_wrong": one + head + bytes([0, 5]),
        "flash_block_silent": one + head + bytes([0, 3]),
        "flash_exit_refused": one + head + bytes([0, 0, 0, 4, 0x24]),
        "flash_check_failed": one + head + bytes([0, 0, 0, 0, 0, 0, 5]),
        "flash_check_short": one + head + bytes([0, 0, 0, 0, 0, 0, 6]),
        "flash_cancel_first": one + bytes([0xFF]),
        "flash_cancel_in_block": one + head + bytes([0xFE, 0]),
        "flash_cancel_in_erase": one + bytes([0, 0xFE, 4, 0x40, 0]),
        "flash_helper_first": flash(helper=1),
        "flash_helper_of_blocks": flash(helper=7, block=0x40),
        "flash_helper_opened_wrong": flash(helper=1) + bytes([0xFD]),
        "flash_helper_start_refused": flash(helper=1) + bytes([0, 0, 0, 0xFD]),
    }


SHA = "0123456789abcdef" * 4


def journal(state="writing", written=0, erased=None, ident=(), identity=False,
            restore=None, own=None, recoveries=0, utc=1795000000,
            ended=None, sectors=2, images=1, rx="7E8"):
    t = '{\n  "havne_journal": 1,\n  "state": "%s"' % state
    t += ',\n  "operation": "flash-code",\n  "plugin": "%s"' % ("a" * 64)
    t += ',\n  "rx": "%s",\n  "copy": null' % rx
    if restore is not None:
        t += ',\n  "restore": {"%s": %s}' % (restore[0], json.dumps(restore[1]))
    if own is not None:
        t += ',\n  "own": %s' % ('{"sha256": "%s"}' % own if own else "{}")
    t += ',\n  "utc": %d' % utc
    if ended is not None:
        t += ',\n  "ended": %d' % ended
    t += ',\n  "erased": %d' % (sectors if erased is None else erased)
    if ident:
        t += ',\n  "ident": [' + ",".join(
            '\n    {"did": "%s", "role": "%s", "hex": "%s"}' % d for d in ident) + "\n  ]"
    if identity:
        t += ',\n  "identity": "match"'
    if recoveries:
        t += ',\n  "recoveries": %d' % recoveries
    t += ',\n  "images": [' + ", ".join('"%s"' % SHA for _ in range(images)) + "]"
    t += ',\n  "sectors": ['
    t += ",".join('\n    {"address": "%08X", "bytes": 4096, "written": %s}' %
                  (0x80000 + 0x1000 * i, "true" if i < written else "false")
                  for i in range(sectors))
    t += "\n  ]\n}\n" if sectors else "]\n}\n"
    return t.encode()


def journal_seeds():
    idents = (("F191", "hardware", "48563031"), ("F188", "software", "53573031"),
              ("F1A0", "base", "42"))
    return {
        "journal_ready": journal(state="ready"),
        "journal_done": journal(state="done", written=2, ended=1795000100),
        "journal_writing": journal(),
        "journal_writing_half": journal(written=1, erased=2, sectors=3),
        "journal_nothing_erased": journal(erased=0),
        "journal_idents_matched": journal(ident=idents, identity=True),
        "journal_restore_copy": journal(restore=("copy", "back.havnedump")),
        "journal_restore_raw": journal(restore=("raw", SHA)),
        "journal_own_unnamed": journal(own=""),
        "journal_own_named": journal(own=SHA, recoveries=3),
        "journal_most": journal(sectors=64, written=64, images=64, ident=idents * 2),
        "journal_no_sectors": journal(sectors=0, images=0),
        "journal_second_past_bound": journal(utc=9223372036854775808),
        "journal_written_after_a_gap": journal(written=1).replace(
            b'"written": false', b'"written": true').replace(
            b'"written": true}', b'"written": false}', 1),
        "journal_with_vin": journal().replace(
            b'"rx": "7E8",', b'"vin": "1FAFAKE10M0000001",'
            b'\n  "rx": "7E8",'),
        "journal_other_module": journal(rx="7E9"),
        "journal_state_unknown": journal(state="erasing"),
        "journal_format_2": journal().replace(b'"havne_journal": 1', b'"havne_journal": 2'),
        "journal_name_keyed": b"000007E8.0123456789abcdef.havnejournal",
        "journal_name_bare": b"000007E8.havnejournal",
    }
