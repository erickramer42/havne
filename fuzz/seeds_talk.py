def talk_seeds():
    """fuzz_conversation's runs. Its first byte: bit 0 the bound (a
    request whole, else one frame), the rest the key's window (50 ms on in
    steps of 50 ms; 0x99 is the bound 60 and a window of 1000 ms). Then
    begin's fault and session byte b (b % 4 == 0 none, b % 4 == 3 b as a
    signed byte, so 0x83 or 0xFF a decline, else the extended one), and
    operations: a zero byte is a pass whose every read of the input (the
    module's poll, a write's failure, a reply's fate) is a zero, so an
    honest one; 0x04 then a level's pick (0 level 01, 1 level 03) is the
    caller's word.

    Inputs the fuzzer found: seed_offered_session_lapsed, a word's seed
    offered as the session lapses past S3, then the module answering
    7F 27 36 and a word after it (the seed never goes);
    late_key_then_busy_word, a key past its window, its seed asked again
    and a word refused as busy while it runs (one seed more, never two);
    late_key_twice_then_busy_word, the same with the second key past its
    window too (no third seed)."""
    window_1s = 0x99
    honest = bytes(40)
    seeds = {}
    for name, cfg, pick in (("unlock_01", window_1s, 0), ("unlock_03", window_1s, 1),
                            ("unlock_01_one_frame", window_1s - 1, 0),
                            ("unlock_01_short_window", 0x01, 0)):
        seeds[name] = bytes([cfg, 0x00, 0x01]) + honest + bytes([0x04, pick]) + honest + honest
    seeds["two_words"] = (bytes([window_1s, 0x00, 0x01]) + honest + bytes([0x04, 0x00, 0x04, 0x01])
                          + honest + bytes([0x04, 0x01]) + honest)
    seeds["declined"] = bytes([window_1s, 0x00, 0x83]) + honest
    seeds["seed_offered_session_lapsed"] = bytes.fromhex(
        "99000300000300000c0c0c0c00000c0c0c0c000001007748e27eda000300000c0c0c"
        "0c000c990c0ce5e5e50c0c0c0c0c0c0c0c0c0c99001d1d1d1d1d03e5e536000000e5"
        "0c0c0c99001d1d1d1d1d03e5e536000000e50004e5e5e5e500005e0000000c0c0100"
        "770c0c0c0c0c0c0ce5e5ec0c0c0c0c0c0c0c0c0c0c990003e5e50000000036000000"
        "e50004e5e5e5e50000000c0c0c0c0c71717171717171710c0c0c0c0c")
    seeds["late_key_then_busy_word"] = bytes.fromhex(
        "01000100000000000000003c0000000c0ce5e5910c0c0c0c0c00340c0c0c991300e5e5000000ff")
    seeds["late_key_twice_then_busy_word"] = bytes.fromhex(
        "01000100000000006cfee29e4dbc0c0ce5df0000000c0c000000010001000010007e000000003c4000"
        "000c0ce5e5910c0c0c2c0c0c00340c0c0c990000e5e5130000ff0000000012000100010000002d2d2d"
        "00000000")
    return seeds
