# MO2 Mock Quiz – Test Case Guide (Q3 to Q6)

Run guide for the AnimoSpace quiz **"MOCKUP QUIZ - MO2 - Multi-tasking OS"**. It covers the four video test cases. For each one it gives the exact `config.txt`, the exact command flow, and the expected output. Each expected output has the quiz's own wording plus what our emulator prints.

Q1 (source code link) and Q2 (PPT technical report) are uploads with no test run. The deck for Q2 is `MO4requirements\deliverables\CSOPESY-MO2-Group6-Technical-Report.pptx` (outside this repo).

---

## Video rules (from the quiz page, apply to every question)

- **2 hours** to submit once the quiz starts (the countdown starts immediately). **5 attempts.**
- Upload **MP4 only**. **480p minimum, 720p maximum.** **1 GB maximum.**
- The video must be **one continuous take** (no cuts).
- Make the IDE/console font **large enough to read** on video.
- **Show `config.txt` being edited** (Visual Studio or Notepad++) to the question's parameters **before** building/running.
- **Show yourself pressing Run/Debug** in the IDE. That starts the program.
- While the program runs you may **not** open or change the source code, and you may **not** exit to change code. Only `config.txt` may change, and only before the run.
- Not following the upload instructions invalidates the submission.

### Recording checklist (every question)

1. Start recording (480p–720p, MP4).
2. Open `OsEmulator\config.txt` in Visual Studio or Notepad++, replace its contents with the question's config block, save. Keep it visible for a moment.
3. Press **Run** (Local Windows Debugger / Ctrl+F5) on `OsEmulator.sln` (x64 Debug, working directory = the `OsEmulator` folder so `config.txt` is found).
4. Type the commands in the order given below. Pause about 1 second after each output so it is readable.
5. Stop recording. Don't exit the program mid-flow.

> `config.txt` is read **once** by `initialize`. To change parameters, close the program, edit `config.txt`, and press Run again. In the video, that means a new take per question.
> One CPU tick = 10 ms. `tick-ms` is no longer a config key.

---

## Q3 – Two processes, memory for only one (FCFS, constant swapping)

### config.txt

```
num-cpu 2
scheduler "fcfs"
quantum-cycles 0
batch-process-freq 1
min-ins 4000
max-ins 4000
delay-per-exec 0
max-overall-mem 512
mem-per-frame 256
min-mem-per-proc 512
max-mem-per-proc 512
```

(`quantum-cycles 0` is accepted. It is clamped to 1 and FCFS ignores it. 512 / 256 = **2 frames**, and each process needs **2 pages**.)

### Quiz steps

> Create **two processes** using the "screen" command. Wait for 5 seconds. Type the "screen -ls" command. Type the "process-smi" command.

### Exact command flow

```
initialize
screen -s proc1 512
exit
screen -s proc2 512
exit
        (wait 5 seconds)
screen -ls
process-smi
```

- `screen -s` **needs a memory size**. Use `512` to match the config.
- `screen -s` opens the process screen. Type `exit` to get back to the main menu before creating the next process.

### Expected output (quiz)

> The expected output should allow 2nd process to run, but it will result in very high page-ins and page-outs because only 1 process can fit in the main memory. The system will be in a constant state of swapping pages to and from the backing store.

### What our emulator shows

- `screen -ls`: **CPU utilization 100%, Cores used: 2**, with **both** `proc1` and `proc2` under *Running processes*, each progressing toward `4000`.
- `process-smi`: **Memory Usage 512B / 512B (100%)**. *Pages paged in / paged out* are in the hundreds and grow every time you type it. Each process holds one 256 B frame.

```
root:\> screen -ls
CPU utilization: 100%
Cores used: 2
Cores available: 0

--------------------------------------
Running processes:
proc1       (12/01/2026 07:07:11PM)   Core: 0    279 / 4000
proc2       (12/01/2026 07:07:12PM)   Core: 1    219 / 4000

Finished processes:
--------------------------------------
root:\> process-smi
--------------------------------------------
| PROCESS-SMI V01.00 Driver Version: 01.00 |
--------------------------------------------
CPU-Util: 100%
Memory Usage: 512B / 512B
Memory Util: 100%
Pages paged in: 667
Pages paged out: 665

============================================
Running processes and memory usage:
--------------------------------------------
proc1       256B
proc2       256B
--------------------------------------------
```

(Numbers vary per run. `csopesy-backing-store.txt` in the `OsEmulator` folder shows the swapped-out pages and can be opened at any time.)

---

## Q4 – One 32 KB frame, 16 CPUs (RR): only one process can run

### config.txt

```
num-cpu 16
scheduler "rr"
quantum-cycles 5
batch-process-freq 1
min-ins 1000
max-ins 2000
delay-per-exec 1
max-overall-mem 32768
mem-per-frame 32768
min-mem-per-proc 32768
max-mem-per-proc 32768
```

(32768 / 32768 = **1 frame**. A process only gets a core while busy cores < frames, so at most **1 of 16** cores is busy.)

### Quiz steps

> Execute "scheduler-test" command. Wait for 5 seconds. Type the "process-smi" command. Type the "screen -ls" command. Type the "vmstat" command.

### Exact command flow

```
initialize
scheduler-test
        (wait 5 seconds)
process-smi
screen -ls
vmstat
```

(`scheduler-test` is an alias of `scheduler-start`.)

### Expected output (quiz)

> For screen-ls, it should show < 100% CPU utilization printed in the screen-ls command, as only one process is allowed to run due to memory limits.
>
> For vmstat, It should show the following information such as total memory, used memory, and free memory. Used memory = 32768KB Free memory = 0KB.

### What our emulator shows

- `screen -ls`: **CPU utilization: 6%**, **Cores used: 1**, **Cores available: 15**, and exactly one running process.
- `vmstat`: **32768 B used memory** and **0 B free memory**. The quiz writes "KB", but the number is the same: our sizes are in bytes, matching `config.txt`.
- `process-smi`: CPU-Util 6%, Memory Usage 32768B / 32768B, one process holding the 32768 B frame. Page-ins/outs grow as RR swaps processes in and out of the single frame.

```
root:\> screen -ls
CPU utilization: 6%
Cores used: 1
Cores available: 15

--------------------------------------
Running processes:
p85         (12/01/2026 07:07:31PM)   Core: 0    2 / 1251

Finished processes:
--------------------------------------
root:\> vmstat
       32768 B total memory
       32768 B used memory
           0 B active memory
       32768 B inactive memory
           0 B free memory
           1 active processes
         533 inactive processes
        8443 idle cpu ticks
         533 active cpu ticks
        8976 total cpu ticks
         105 pages paged in
         104 pages paged out
```

---

## Q5 – User-defined instructions with `screen -c` (values survive paging)

### config.txt

```
num-cpu 1
scheduler "rr"
quantum-cycles 10
batch-process-freq 1
min-ins 1000
max-ins 1000
delay-per-exec 0
max-overall-mem 256
mem-per-frame 256
min-mem-per-proc 256
max-mem-per-proc 256
```

### Quiz steps

> Execute the `screen -c faulty_process ...` command. Type the "screen -ls" command. Type the "screen -r" command to access faulty_process.

### Exact command flow

Type (or paste) the first line **exactly**, including the backslash-escaped quotes:

```
initialize
screen -c faulty_process "DECLARE varA 10; DECLARE varB 5; ADD varA varA varB; WRITE 0x500 varA; READ varC 0x500; PRINT(\"Variable A: \" + varA); PRINT(\"Result: \" + varC)"
screen -ls
screen -r faulty_process
exit
```

- With no memory size, `screen -c` gives the process **65536 bytes**, so address `0x500` is valid. `screen -c` stays in the main menu and does not open the screen.
- `screen -r` also opens **finished** processes and shows their logs. The final `exit` just leaves the process screen.

### Expected output (quiz)

> The correct variables, A and C are printed in the console.

### What our emulator shows

There is only **one 256 B frame**, so the symbol table page (page 0) and the page holding `0x500` (page 5) evict each other through the backing store. The values still come back correctly:

```
root:\> screen -c faulty_process "DECLARE varA 10; ... PRINT(\"Result: \" + varC)"
Process faulty_process created with 65536 bytes of memory.
root:\> screen -ls
CPU utilization: 0%
Cores used: 0
Cores available: 1

--------------------------------------
Running processes:

Finished processes:
faulty_process(12/01/2026 07:07:37PM)   Finished   7 / 7
--------------------------------------
root:\> screen -r faulty_process
Process name: faulty_process
ID: 1
Memory: 65536 bytes (256 pages, 0 in memory)
Logs:
(12/01/2026 07:07:37PM) Core:0 "Variable A: 15"
(12/01/2026 07:07:37PM) Core:0 "Result: 15"

Finished!
```

**Variable A = 15** and **varC (Result) = 15**.

---

## Q6 – Stress test (32 CPUs, FCFS, 64 frames)

### config.txt

```
num-cpu 32
scheduler "fcfs"
quantum-cycles 5
batch-process-freq 1
min-ins 100
max-ins 100
delay-per-exec 0
max-overall-mem 4096
mem-per-frame 64
min-mem-per-proc 512
max-mem-per-proc 512
```

(4096 / 64 = **64 frames**. Each process needs 512 / 64 = **8 pages**, so 32 running processes can never all fit.)

### Quiz steps

> Run the "scheduler-start" command. Wait for 20 seconds. At every 2-second interval, type the "process-smi" command, and then type the "vmstat" command. Repeat this process for 20 seconds.

### Exact command flow

```
initialize
scheduler-start
        (wait 20 seconds)
process-smi
vmstat
        (wait 2 seconds)
process-smi
vmstat
        ... repeat every 2 seconds, 10 rounds in total (20 seconds) ...
screen -ls          (optional, last: shows the finished-processes list)
```

The step order reads as "wait 20 s, then 10 rounds of process-smi + vmstat every 2 s". If you read it as "do the rounds during the first 20 s", the output is the same: memory is already full after about a second.

### Expected output (quiz)

> No deadlock occurs.
> The vmstat should clearly indicate a full memory, and the number of paged in/outs are continously increasing.
> If possible, the processes are moving to the "finished processes" list as they have short instructions.

### What our emulator shows

- **No deadlock:** every command answers immediately, round after round.
- `vmstat`: **4096 B used memory / 0 B free memory** every round. It can briefly show 64–128 B free at the exact moment a process finishes and frees its frames. *pages paged in / paged out* rise every round (thousands).
- `process-smi`: CPU-Util 100%, Memory Usage 4096B / 4096B, and the running processes with their frames (64–192 B each).
- `screen -ls` (optional last step): hundreds of processes under *Finished processes* (100 instructions each finish in about a second).

```
root:\> process-smi
--------------------------------------------
| PROCESS-SMI V01.00 Driver Version: 01.00 |
--------------------------------------------
CPU-Util: 100%
Memory Usage: 4096B / 4096B
Memory Util: 100%
Pages paged in: 2143
Pages paged out: 2026
...
root:\> vmstat
        4096 B total memory
        4096 B used memory
        4096 B active memory
           0 B inactive memory
           0 B free memory
          32 active processes
        1310 inactive processes
        1403 idle cpu ticks
       56869 active cpu ticks
       58272 total cpu ticks
       22987 pages paged in
       21949 pages paged out
```

In our 20-second run, paged-in went from about **2,100 → 20,700** across the 10 rounds, and about **450** processes finished.

---

## Quick troubleshooting

| Symptom | Cause / fix |
| --- | --- |
| `Please run "initialize" first.` | Type `initialize` before any other command. |
| `Error: missing required configuration key ...` | `config.txt` is missing a key. Paste the whole config block. |
| `Error: <key> must be a power of 2 between 64 and 65536.` | A memory value is not 64, 128, …, 65536. |
| `Error: config.txt not found.` | The working directory is not the `OsEmulator` folder. |
| `invalid memory allocation` | The `screen -s` / `screen -c` size is not a power of 2 in [64, 65536]. |
| `invalid command` | `screen -c` instructions are not in quotes, have 0 or more than 50 instructions, or contain a syntax error. |
| `Usage: screen -s <name> <memory> ...` | Wrong number of `screen` arguments (e.g. `screen -s proc1` without a size). |
