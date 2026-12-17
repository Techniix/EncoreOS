from encoreos.oracle import profile


def test_parse_stat_handles_spaces_and_parens_in_comm():
    line = "123 (qemu (vcpu) 0) S 1 2 3 4 5 6 7 8 9 10 250 50 0 0 20 0 1 0"
    comm, cpu = profile.parse_stat(line, 100)
    assert comm == "qemu (vcpu) 0"
    assert cpu == 3.0


def test_parse_switches_adds_both_kinds():
    status = "Name:\tx\nvoluntary_ctxt_switches:\t10\nnonvoluntary_ctxt_switches:\t5\n"
    assert profile.parse_switches(status) == 15


def test_window_delta_per_thread_and_total():
    a = {1: profile.ThreadStat(1, "main", 1.0, 100), 2: profile.ThreadStat(2, "cpu", 2.0, 10)}
    b = {1: profile.ThreadStat(1, "main", 1.5, 1100), 2: profile.ThreadStat(2, "cpu", 3.0, 30),
         3: profile.ThreadStat(3, "new", 0.5, 5)}
    w = profile.window_delta(a, b, 10.0)
    assert w.cpu_percent == 20.0
    by = {t["name"]: t for t in w.threads}
    assert by["main"]["wakeups_per_s"] == 100.0 and by["cpu"]["cpu_percent"] == 10.0
    assert w.threads[0]["name"] == "cpu"          # sorted by CPU


def test_parse_perf_report():
    text = """# Overhead  Symbol
#
     9.96%  [.] qht_lookup_custom
     8.35%  [k] finish_task_switch.isra.0
"""
    rows = profile.parse_perf_report(text)
    assert rows[0] == {"percent": 9.96, "kernel": False, "symbol": "qht_lookup_custom"}
    assert rows[1]["kernel"]


def test_parse_benchmarks_from_cpubench_output():
    text = "call       235.95 Mops/s  (0.085 s)  check=1\nloop 3\nxfrag 59.17 Mops/s (0.169 s)\n"
    rows = profile.parse_benchmarks(text)
    assert rows["call"] == {"value": 235.95, "unit": "Mops/s"}
    assert "xfrag" in rows


def test_markdown_and_json(tmp_path):
    p = profile.Profile("t", "q", "m", profile.Window(10, [{"tid": 1, "name": "x",
                        "cpu_percent": 5.0, "wakeups_per_s": 2.0}], 5.0))
    p.benchmarks["cpubench.out"] = {"call": {"value": 1.0, "unit": "Mops/s"}}
    profile.write(p, tmp_path)
    md = (tmp_path / "profile.md").read_text()
    assert "| x | 1 | 5.0 | 2.0 |" in md and "cpubench.out" in md
    assert (tmp_path / "profile.json").exists()
