"""Run screenshot cases 4–8 or --mock (the mock quiz's Q3–Q6) against OsEmulator.exe."""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
from time import sleep


def run(exe, config, steps):
    with TemporaryDirectory(prefix="mo2-") as directory:
        directory = Path(directory)
        (directory / "config.txt").write_text(config, encoding="ascii")
        with (directory / "output.txt").open("w+b") as output:
            with subprocess.Popen(
                [exe], cwd=directory, stdin=subprocess.PIPE, stdout=output,
                stderr=subprocess.STDOUT,
            ) as emulator:
                try:
                    for delay, command in steps:
                        sleep(delay)
                        emulator.stdin.write((command + "\n").encode("ascii"))
                        emulator.stdin.flush()
                    emulator.stdin.close()
                    assert emulator.wait(timeout=10) == 0
                finally:
                    if emulator.poll() is None:
                        emulator.kill()
            output.seek(0)
            text = output.read().decode("ascii", errors="replace").replace("\r", "")
        store = directory / "csopesy-backing-store.txt"
        return text, store.read_text(encoding="ascii") if store.exists() else ""


def config(cpu, quantum, freq, min_ins, max_ins, delay, total, frame, min_mem, max_mem):
    return f"""num-cpu {cpu}
scheduler "rr"
quantum-cycles {quantum}
batch-process-freq {freq}
min-ins {min_ins}
max-ins {max_ins}
delay-per-exec {delay}
max-overall-mem {total}
mem-per-frame {frame}
min-mem-per-proc {min_mem}
max-mem-per-proc {max_mem}
"""


def values(text, field):
    return [int(n) for n in re.findall(r"^ *(\d+) " + field + r"$", text.replace("root:\\> ", ""), re.M)]


def case(exe, number):
    start = [(0, "initialize"), (0, "scheduler-test")]
    if number == 4:
        text, _ = run(exe, config(4, 4, 1, 1000, 2000, 0, 32768, 32, 8, 8),
                      start + [(2, "process-smi"), (0, "screen -ls"), (0, "vmstat")]
                      + [(1, "vmstat")] * 9)
        assert re.findall(r"CPU utilization: (\d+)%", text) == ["100"], text
        active = values(text, "B active memory")
        used = values(text, "B used memory")
        free = values(text, "B free memory")
        assert values(text, "B total memory") == [32768] * 10, text
        assert len(active) == len(used) == len(free) == 10, text
        assert all(0 < a <= u and u + f == 32768 for a, u, f in zip(active, used, free)), text
        assert active[-1] > active[0], f"active memory: {active}"
        return f"100% CPU; active memory {active[0]} → {active[-1]} B"
    if number == 5:
        text, store = run(exe, config(8, 1, 1, 1000, 1000, 0, 1024, 256, 1024, 1024),
                          start + [(10, "scheduler-stop"), (0, "vmstat"), (30, "vmstat")])
        page_ins = values(text, "pages paged in")
        page_outs = values(text, "pages paged out")
        active = values(text, "active processes")
        waiting = values(text, "inactive processes")
        assert len(page_ins) == len(page_outs) == len(active) == len(waiting) == 2, text
        assert active == [1, 1], f"active processes: {active}; in/out: {page_ins}/{page_outs}"
        assert values(text, "B used memory") == [1024, 1024], text
        before, after = values(text, "active cpu ticks")
        # Four physical frames are exchanged at each one-tick context switch.
        assert page_ins[1] - page_ins[0] == page_outs[1] - page_outs[0] == 4 * (after - before) > 0, text
        assert re.search(r"\(pid \d+\) page \d+:", store), store
        return f"one active process; {page_ins[1]}/{page_outs[1]} pages in/out; {active[1] + waiting[1]} jobs"
    if number == 6:
        text, _ = run(exe, config(1, 10, 60, 30, 45, 1, 4096, 64, 512, 512),
                      start + [(0.1, "screen -ls")] * 70 + [(0, "vmstat")])
        reports = text.split("CPU utilization: ")[1:]
        utilization = [report.split("%", 1)[0] for report in reports]
        # Require a sustained idle gap after a job finished, not just startup or SLEEP.
        assert any(report.startswith("0%") and "\nFinished processes:\np" in report
                   and utilization[i + 1] == "0" and "100" in utilization[:i]
                   and "100" in utilization[i + 2:]
                   for i, report in enumerate(reports[:-1])), f"no idle gap between jobs: {utilization}"
        assert values(text, "active cpu ticks")[0] > 0, text
        return "100% → 0% between finished jobs → 100%, with generation still running (delay 1)"
    if number == 7:
        text, store = run(exe, config(16, 5, 1, 5000, 5000, 1, 4096, 64, 128, 512),
                          start + [(20, "screen -ls")] + [(5, "screen -ls")] * 4
                          + [(0, "scheduler-stop"), (0, "vmstat")])
        utilization = [int(n) for n in re.findall(r"CPU utilization: (\d+)%", text)]
        assert len(utilization) == 5 and min(utilization) > 50, text
        page_in, = values(text, "pages paged in")
        page_out, = values(text, "pages paged out")
        assert page_in > 0 and page_out > 0, text
        assert re.search(r"\(pid \d+\) page \d+:", store), store
        return f"CPU {utilization}%; {page_in}/{page_out} pages in/out (delay 1)"
    text, _ = run(exe, config(8, 4, 1, 10000, 10000, 0, 16384, 8, 32768, 32768),
                  start + [(5, "scheduler-stop")] + [(2, "process-smi")] * 5 + [(0, "vmstat")])
    assert re.findall(r"CPU-Util: (\d+)%", text) == ["0"] * 5, text
    assert values(text, "active cpu ticks") == [0] and values(text, "inactive processes")[0] > 0, text
    return "0% CPU in all five samples; no process executed; CLI responsive"


def mock_case(exe, number):
    initialize = [(0, "initialize")]
    start = initialize + [(0, "scheduler-test")]
    if number == 3:
        cfg = config(2, 0, 1, 4000, 4000, 0, 512, 256, 512, 512).replace('"rr"', '"fcfs"')
        text, _ = run(exe, cfg, initialize + [(0, "screen -s proc1 512"), (0, "exit"),
                                             (0, "screen -s proc2 512"), (0, "exit"),
                                             (5, "screen -ls"), (0, "process-smi")]
                      + [(0.05, "screen -ls")] * 2)
        # A generated SLEEP can briefly leave one core idle.
        reports = text.split("CPU utilization: ")[1:]
        assert any(report.startswith("100%") and
                   len(re.findall(r"\(.*\) +Core: \d+ +[1-9]\d* / 4000", report)) == 2
                   for report in reports), text
        assert "Memory Usage: 512B / 512B" in text, text
        page_out = re.search(r"Pages paged out: (\d+)", text)
        assert page_out and int(page_out[1]) > 100, text
        return "both FCFS processes progressed and repeatedly swapped in 512 B RAM"
    if number == 4:
        text, _ = run(exe, config(16, 5, 1, 1000, 2000, 1, 32768, 32768, 32768, 32768),
                      start + [(5, "process-smi"), (0, "screen -ls"), (0, "vmstat")])
        assert "Cores used: 1" in text and "CPU utilization: 6%" in text, text
        assert values(text, "B used memory") == [32768] and values(text, "B free memory") == [0], text
        assert values(text, "pages paged out")[0] > 0, text
        return "one busy core (6%); 32768 B used and 0 B free"
    if number == 5:
        program = (r'screen -c faulty_process "DECLARE varA 10; DECLARE varB 5; ADD varA varA varB; '
                   r'WRITE 0x500 varA; READ varC 0x500; PRINT(\"Variable A: \" + varA); PRINT(\"Result: \" + varC)"')
        text, _ = run(exe, config(1, 10, 1, 1000, 1000, 0, 256, 256, 256, 256),
                      initialize + [(0, program), (0.5, "screen -ls"), (0, "screen -r faulty_process"),
                                    (0, "exit"), (0, "vmstat")])
        assert '"Variable A: 15"' in text and '"Result: 15"' in text and 'Finished!' in text, text
        assert values(text, "pages paged out")[0] > 0, text
        return "both variables printed as 15 after one-frame paging"
    cfg = config(32, 5, 1, 100, 100, 0, 4096, 64, 512, 512).replace('"rr"', '"fcfs"')
    text, _ = run(exe, cfg, initialize + [(0, "scheduler-start"), (20, "process-smi"), (0, "vmstat")]
                  + [(2, "process-smi"), (0, "vmstat")] * 9 + [(0, "screen -ls")])
    used = values(text, "B used memory")
    # Completing processes can briefly free frames between demand faults.
    assert len(used) == 10 and used.count(4096) > 5, f"used memory samples: {used}"
    for field in ("pages paged in", "pages paged out"):
        counts = values(text, field)
        assert len(counts) == 10 and all(a < b for a, b in zip(counts, counts[1:])), counts
    finished = text.count("Finished   ")
    assert finished > 100, f"finished processes: {finished}"
    return f"full RAM in {used.count(4096)}/10 samples; paging increased each round; {finished} finished"


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve(strict=True)
    mock = sys.argv[2:] == ["--mock"]
    numbers = range(3, 7) if mock else ([int(n) for n in sys.argv[2:]] or range(4, 9))
    if not mock and any(n not in range(4, 9) for n in numbers):
        sys.exit("Choose case numbers 4 through 8 or --mock.")
    check = mock_case if mock else case
    label = "Mock Q" if mock else "Case "
    failed = False
    with ThreadPoolExecutor() as pool:
        for number, result in zip(numbers, [pool.submit(check, exe, n) for n in numbers]):
            try:
                print(f"{label}{number}: PASS - {result.result()}", flush=True)
            except (AssertionError, ValueError, IndexError, subprocess.SubprocessError, OSError) as error:
                print(f"{label}{number}: FAIL - {error}", flush=True)
                failed = True
    sys.exit(failed)
