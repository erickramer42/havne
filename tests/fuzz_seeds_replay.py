import subprocess
import sys
import tempfile
import os


def main(argv):
    seeds, harness, program = argv[1:4]
    with tempfile.TemporaryDirectory() as out:
        subprocess.run([sys.executable, "-B", seeds, out], check=True)
        return subprocess.run([program, os.path.join(out, harness)]).returncode


if __name__ == "__main__":
    sys.exit(main(sys.argv))
