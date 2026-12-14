import argparse
import filecmp
import os
import sys
import tempfile

sys.dont_write_bytecode = True
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "packaging", "python"))

import check_wheel  # noqa: E402
import make_wheel  # noqa: E402


def main(argv):
    p = argparse.ArgumentParser()
    p.add_argument("--library", required=True)
    p.add_argument("--surrogate-x86")
    p.add_argument("--surrogate-x64")
    p.add_argument("--surrogate")
    p.add_argument("--fake-dll")
    p.add_argument("--fake-dll-x86")
    args = p.parse_args(argv)
    version = make_wheel.package_version(os.path.join(ROOT, "python", "havne"))
    surrogates = {k: v for k, v in (("x86", args.surrogate_x86), ("x64", args.surrogate_x64),
                                   ("native", args.surrogate)) if v}

    with tempfile.TemporaryDirectory(prefix="havne-wheel-") as tmp:
        wheels = [make_wheel.build(version, args.library, os.path.join(tmp, d),
                                   surrogates=surrogates or None, epoch=1767225600,
                                   missing_surrogates_ok=True)
                  for d in ("a", "b")]
        if not filecmp.cmp(wheels[0], wheels[1], shallow=False):
            print("FAIL  two builds of the wheel differ")
            return 1
        print("built", os.path.basename(wheels[0]), "twice, the same bytes")
        fakes = [args.fake_dll] if args.fake_dll else []
        if args.fake_dll_x86 and args.surrogate_x86:
            fakes.append(args.fake_dll_x86)
        return check_wheel.check(wheels[0], fakes)


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
