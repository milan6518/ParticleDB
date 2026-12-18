import subprocess
import sys
import tempfile
from pathlib import Path

exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    for args, code in [(["--help"], 0), (["--version"], 0), (["--threads", "0"], 2),
                       (["--sql", "x", "--file", "f"], 2), (["--batch-rows", "1048577"], 2)]:
        p = subprocess.run([exe, *args], cwd=tmp, capture_output=True, timeout=10)
        assert p.returncode == code, (args, p)
        assert (p.stdout and not p.stderr) if not code else (p.stderr and not p.stdout)
    assert not list(Path(tmp).iterdir())
