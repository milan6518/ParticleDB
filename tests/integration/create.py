import json
import subprocess
import sys
import tempfile
from pathlib import Path

exe = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
    def run(*args, code=0, data=None):
        result = subprocess.run([exe, "--db", tmp, *args], input=data, encoding="utf-8",
                                capture_output=True, timeout=10)
        assert result.returncode == code, result
        return result.stdout

    sql = "CREATE TABLE Events FROM 'examples/events.csv';"
    assert json.loads(run("--sql", sql, "--format", "json")) == {"table": "Events", "rows": 8}
    path = Path(tmp) / "events.pdb"
    before = path.read_bytes()
    run("--sql", sql, code=2)
    run("--sql", "create table absent from 'nonexistent.csv'", code=3)
    assert "M DOUBLE" in run(data="broken;\n.schema EVENTS\n.quit\n")
    assert before == path.read_bytes()
    assert list(Path(tmp).iterdir()) == [path]
