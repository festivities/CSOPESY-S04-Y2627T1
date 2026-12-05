# Y2627T1 CSOPESY S04 – Group 6: MO2 Multitasking OS

This branch contains **MO2 – Multitasking OS** by **CSOPESY – S04, Group 6**. It extends the MO1 console OS emulator (FCFS / Round Robin scheduler, `screen` processes) with a **demand paging memory manager**. Each process has its own memory and a 64-byte symbol table. Processes can `READ` and `WRITE` memory, and a backing store file holds the pages that are swapped out. `process-smi` and `vmstat` show what is in memory.

Earlier projects are listed under [Previous Projects](#previous-projects). Submitted versions are in our **[Releases/Tags](https://github.com/festivities/CSOPESY-S04-Y2627T1/releases)**.

## Group 6 Members
- Ong, David Zachary
- Ho, Denise Liana
- Valle, Jose Edgardo
- Biacora, Luis Gabriel


## MO2 – Multitasking OS
- Located in the `.\OsEmulator` folder. See `README.txt` under that folder for the full command list and details.  
- **Entry file:** `OsEmulator\main.cpp` (contains `main()`)  
- **Branch:** [mo2/dev/memory](https://github.com/festivities/CSOPESY-S04-Y2627T1/tree/mo2/dev/memory/OsEmulator)  
- **Mock quiz guide:** [docs/MO2_MOCK_QUIZ.md](docs/MO2_MOCK_QUIZ.md) (config, command flow and expected output for each test case)

### Source Files
| File | Purpose |
| :--- | :--- |
| `main.cpp` | Main menu input loop. Recognizes commands (including the `screen` flags) and calls the `OperatingSystem` class |
| `OperatingSystem.h/.cpp` | Command handlers: `initialize` (reads `config.txt`), process screens, `screen -ls`, `report-util`, `process-smi`, `vmstat` |
| `Scheduler.h/.cpp` | Tick-based CPU scheduler thread: ready queue, cores, sleeping and finished processes (FCFS / RR). Only lets a process on a core while there are enough frames |
| `Process.h/.cpp` | Process, its instructions (`PRINT`, `DECLARE`, `ADD`, `SUBTRACT`, `SLEEP`, `READ`, `WRITE`, `FOR`), page table, symbol table, and the `screen -c` parser |
| `MemoryManager.h/.cpp` | Physical frames, page faults, page replacement and the backing store (`csopesy-backing-store.txt`) |
| `Marquee.h/.cpp` | Marquee animation kept from MO3, plus the console mutex |
| `config.txt` | Scheduler, process and memory settings read by `initialize` |

### Commands
- `initialize` – read `config.txt` and start the scheduler. Only `initialize` and `exit` work before this.
- `screen -s <name> <memory>` – create a process with `<memory>` bytes and open its screen (`process-smi` shows it, `exit` returns to the main menu).
- `screen -c <name> [<memory>] "<instructions>"` – create a process that runs 1 to 50 `;`-separated instructions, then stay in the main menu. Without `<memory>` it gets 65536 bytes. Example:
  `screen -c faulty_process "DECLARE varA 10; DECLARE varB 5; ADD varA varA varB; WRITE 0x500 varA; READ varC 0x500; PRINT(\"Result: \" + varC)"`
- `screen -r <name>` – reopen the screen of a process, finished ones too. A process shut down by a memory access violation prints `Process <name> shut down due to memory access violation error that occurred at <HH:MM:SS>. <address> invalid.`
- `screen -ls` – show CPU utilization, cores used/available, running and finished processes.
- `scheduler-start` (or `scheduler-test`) / `scheduler-stop` – start or stop generating dummy processes (`p01`, `p02`, ...).
- `process-smi` – CPU and memory usage, pages paged in/out, and the memory each process holds.
- `vmstat` – total/used/active/inactive/free memory, active/inactive processes, idle/active/total CPU ticks, pages paged in/out.
- `report-util` – save the `screen -ls` report to `csopesy-log.txt`.
- `exit` – close the emulator.

A memory size that is not a power of 2 from 64 to 65536 prints `invalid memory allocation`. Bad `screen -c` instructions print `invalid command`.

### config.txt
Space-separated key and value per line. Example:

```
num-cpu 4
scheduler "rr"
quantum-cycles 5
batch-process-freq 1
min-ins 1000
max-ins 2000
delay-per-exec 0
max-overall-mem 16384
mem-per-frame 256
min-mem-per-proc 1024
max-mem-per-proc 4096
```

| Key | Range | Description |
| :--- | :--- | :--- |
| `num-cpu` | 1 – 128 | Number of CPU cores |
| `scheduler` | `"fcfs"` or `"rr"` | Scheduling algorithm |
| `quantum-cycles` | 1 – 2^32 | Time slice in CPU ticks (RR only) |
| `batch-process-freq` | 1 – 2^32 | A new process is generated every N ticks during `scheduler-start` |
| `min-ins` / `max-ins` | 1 – 2^32 | Range of instructions per process |
| `delay-per-exec` (or `delays-per-exec`) | 0 – 2^32 | CPU ticks per instruction; 0 or 1 runs one instruction per tick |
| `max-overall-mem` | 2^6 – 2^16, power of 2 | Physical memory in bytes |
| `mem-per-frame` | 2 – 65536, power of 2 | Frame (and page) size in bytes. Frames = `max-overall-mem / mem-per-frame` |
| `min-mem-per-proc` / `max-mem-per-proc` | 2 – 65536, power of 2 | Range of memory per generated process (a random power of 2 in between) |

Numbers outside a range are clamped. Memory values must be powers of 2, and `mem-per-frame` can not be larger than `max-overall-mem`. A missing key, a non-numeric value, a bad memory value or an unknown scheduler makes `initialize` fail with an error message. One CPU tick is 10 ms. The MO1 `tick-ms` key is no longer used.

### Memory Model
- **Symbol table:** up to the first 64 bytes of each process. Variable slot `i` is at address `2 * i`, so a process can have up to 32 `uint16` variables, or fewer if its memory is smaller. Extra variables are ignored.
- **READ / WRITE:** read or write a `uint16` (little endian) at a hex address. Both bytes must be inside the process memory. Otherwise the process is shut down (`Terminated` in `screen -ls`).
- **Demand paging:** a page is loaded into a frame when the process first uses it (page fault). If no frame is free, the victim is picked in this order: the oldest frame of a process that is not on a CPU, then the oldest frame of the same process or of a process holding 2 or more frames.
- **Batch admission:** jobs generated by `scheduler-test` stay inactive if they need more frames than RAM provides. A batch job that needs every frame loads all its pages when dispatched and runs alone for its time slice. Named processes still use demand paging even if their virtual memory exceeds RAM.
- **Active memory:** resident pages of runnable processes, including those waiting for their next time slice. Resident pages of sleeping processes are inactive.
- **Backing store:** evicted pages are written to `csopesy-backing-store.txt` (in the working directory) as `0x<address>=<value>` pairs. They are read back on the next page fault. The file is updated every tick it changes and can be opened at any time.


## How to Run
Developed and tested using **Visual Studio 2022** (Platform Toolset v143, ISO C++20 Standard `/std:c++20`).

1. Open `OsEmulator\OsEmulator.sln` in **Visual Studio 2022**.  
2. Ensure the configuration is set to **Debug | x64**.  
3. Build the project (`Build > Build Solution` or press `Ctrl+Shift+B`).  
4. Run the project (`Debug > Start Without Debugging` or press `Ctrl+F5`).  
5. Type `initialize`, then `scheduler-start`, `process-smi` and `vmstat`.

`config.txt` is read from the working directory, which is the `OsEmulator` folder when run from Visual Studio. `csopesy-log.txt` and `csopesy-backing-store.txt` are written to the same folder.

After building, run the timed MO2 cases 4–8 from the repository root with `python OsEmulator/tests/mo2_cases.py OsEmulator/x64/Debug/OsEmulator.exe`. Append `--mock` to run the mock quiz Q3–Q6 instead. The runner uses temporary working directories and takes about 40 seconds per suite. Case 5 verifies one active process and four real pages exchanged per context switch; its screenshot's estimate of more than 1,000 page-outs per generated job is not attainable in 40 seconds at the configured generation rate and 10 ms tick.

For case 6, choose `delay-per-exec 1` and sample `screen -ls` frequently while jobs are still being generated. A 30–45-instruction job can finish before the next one arrives at tick 60, leaving a brief 0% CPU window.

## Previous Projects

### Week 2 Homework – OS Emulator CLI Setup
- Located in the `.\OsEmulator` folder.  
- **Release:** [Week 2 Submission](https://github.com/festivities/CSOPESY-S04-Y2627T1/releases/tag/submission%3Dweek2-os-emulator)

### MO3 – OS Emulator CLI (Marquee)
- Located in the `.\OsEmulator` folder.  
- **Release:** [Week 4 Submission](https://github.com/festivities/CSOPESY-S04-Y2627T1/releases/tag/submission%3Dweek4-mo3)

### MO4 – OS Emulator Desktop GUI (Dear ImGui)
- Located in the `.\DesktopUI` folder. See `README.txt` under that folder for details.  
- **Main Branch:** [DesktopUI](https://github.com/festivities/CSOPESY-S04-Y2627T1/tree/main/DesktopUI)  
- **Release:** [Week 5 Submission](https://github.com/festivities/CSOPESY-S04-Y2627T1/releases/tag/submission%3Dweek5-mo4)

### MO1 – Process Scheduler and CLI
- Located in the `.\OsEmulator` folder. MO2 builds on it.  
- **Branch:** [mo1/dev/scheduler](https://github.com/festivities/CSOPESY-S04-Y2627T1/tree/mo1/dev/scheduler/OsEmulator)
