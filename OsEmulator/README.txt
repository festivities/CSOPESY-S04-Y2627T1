### Y2627T1 CSOPESY S04

### Group 6 Members:
- Ong, David Zachary
- Ho, Denise Liana
- Valle, Jose Edgardo
- Biacora, Luis Gabriel

Program is a console OS emulator.



### Entry file:
- main.cpp (contains main())



### How to run:
1. Open OsEmulator.sln (in this OsEmulator folder) in Visual Studio 2022
2. Set x64 Debug
3. Set the working directory to the `OsEmulator` folder so that `config.txt` can be found
4. Build the solution
5. Run without debugging or press F5



### How to use:
1. Run `initialize` first. It reads `config.txt` from the working directory (this OsEmulator folder when run from Visual Studio). Until it runs, only `initialize` and `exit` are recognized. If configuration validation fails, the program will fail to initialize. The required keys are:
   - `num-cpu` (1-128): number of CPU cores
   - `scheduler`: `"fcfs"` or `"rr"`
   - `quantum-cycles`: time slice per core for `rr`
   - `batch-process-freq`: CPU ticks between generated processes
   - `min-ins` / `max-ins`: range of lines per generated process
   - `delay-per-exec` (or `delays-per-exec`): CPU ticks per instruction (0 or 1 runs one instruction per tick)
   - `max-overall-mem`: size of the physical memory in bytes
   - `mem-per-frame`: size of one frame in bytes
   - `min-mem-per-proc` / `max-mem-per-proc`: range of the memory size in bytes of generated processes

   All memory keys must be powers of 2 up to 65536 bytes. `max-overall-mem` must be at least 64 bytes; frames and generated processes may be as small as 2 bytes. `mem-per-frame` can not be larger than `max-overall-mem`. `max-mem-per-proc` can not be smaller than `min-mem-per-proc` (it is set to the same value). One CPU tick lasts 10 ms. Unknown keys (like the old `tick-ms`) are ignored.
2. Commands:
   - `initialize`, `exit`, `clear`, `help`
   - `screen -s <name> <memory>`: create a process with random instructions and open its screen (`process-smi` shows it, `exit` goes back to the main menu)
   - `screen -c <name> [<memory>] "<instructions>"`: create a process from typed instructions and stay in the main menu. `<memory>` is optional (default 65536 bytes)
   - `screen -r <name>`: open the screen of a process (finished ones too)
   - `screen -ls`: list running and finished processes
   - `scheduler-start` / `scheduler-stop`: start or stop generating dummy processes (p01, p02, ...). `scheduler-test` is an alias of `scheduler-start`
   - `report-util`: save the CPU utilization report to `csopesy-log.txt` in the working directory
   - `process-smi`: CPU and memory usage summary
   - `vmstat`: memory and CPU tick counters
   - `start_marquee`, `stop_marquee`, `set_text <text>`, `set_speed <speed>`


Example configuration:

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




### Main console commands
- `initialize`: load `config.txt` and start the scheduler.
- `exit`: terminate the emulator.
- `help`: display available commands.
- `clear`: clear the console.
- `scheduler-start` (or `scheduler-test`): continuously generate dummy processes.
- `scheduler-stop`: stop generating new dummy processes. Existing processes continue executing.
- `report-util`: write the CPU utilization and process report to `csopesy-log.txt`.
- `process-smi`: CPU utilization, memory usage, pages paged in and out, and the processes that are on a core or have pages in memory.
- `vmstat`: total, used, active, inactive and free memory, active and inactive processes, idle, active and total CPU ticks, and pages paged in and out.



### Screen commands
- `screen -s <name> <memory>`: create a named process with random instructions and enter its process screen. `<memory>` is the virtual memory of the process in bytes (a power of 2 between 64 and 65536). Any other value prints `invalid memory allocation`.
- `screen -c <name> [<memory>] "<instructions>"`: create a named process from typed instructions and stay in the main menu. Instructions are separated by `;` (1 to 50 of them) and the whole list is inside double quotes. A quote inside the instructions is written as `\"`. Without `<memory>` the process gets 65536 bytes. Example:
  `screen -c faulty_process "DECLARE varA 10; DECLARE varB 5; ADD varA varA varB; WRITE 0x500 varA; READ varC 0x500; PRINT(\"Variable A: \" + varA); PRINT(\"Result: \" + varC)"`
- `screen -r <name>`: open the screen of a process. A finished process shows its logs and `Finished!`. A process that was shut down by a memory access violation prints that error instead.
- `screen -ls`: display CPU utilization, core usage, running processes, and finished processes. A finished process that was shut down by a memory access violation shows `Terminated`.

Inside a process screen:

- `process-smi`: display the process name, ID, memory size, instruction progress, and PRINT logs. A completed process displays `Finished!`, and a process shut down by a memory access violation displays the error.
- `exit`: return to the main console.

If a process does not exist, `screen -r <name>` displays "Process <name> not found."

Generated processes get random instructions that are not typed by the user. The instruction types are `PRINT`, `DECLARE`, `ADD`, `SUBTRACT`, `SLEEP`, `READ`, `WRITE` and nested `FOR` loops (`FOR` is only generated). `screen -c` accepts `PRINT("text" + var)`, `DECLARE var value`, `ADD var a b`, `SUBTRACT var a b`, `SLEEP n`, `READ var address` and `WRITE address value`. Values are 0 to 65535 and addresses are hex, like `0x500`.



### Memory model
- The physical memory is `max-overall-mem` bytes, split into frames of `mem-per-frame` bytes. Each process has its own virtual memory of its own size (from `screen -s` or `screen -c`, or a random size between `min-mem-per-proc` and `max-mem-per-proc` for generated processes).
- Up to the first 64 bytes of a process are its symbol table. Variable slot `i` is at address `2 * i`, so up to 32 variables, or fewer if the process is smaller. Values are 16 bit, stored little endian. An undeclared variable reads as 0.
- `READ var address` and `WRITE address value` access 2 bytes at a hex address. Both bytes must be inside the process memory. Otherwise it is a memory access violation: the process is shut down at once (status `Terminated`) and `screen -r` shows the address.
- Demand paging: a page is loaded into a frame the first time the process uses it (a page fault). When no frame is free, the frame is picked in this order: (1) the lowest free frame, (2) the oldest frame whose owner is not on a core, (3) the oldest frame of the same process or of a process with at least 2 frames, (4) the oldest frame overall. The old page of that frame is written to the backing store first.
- Dispatch rule: reserve at least one frame per busy core. Batch jobs that need every frame load all their pages at dispatch and run alone; larger batch jobs remain inactive. Named processes still use demand paging even if their virtual memory exceeds RAM.
- Active memory in `vmstat` counts resident pages of runnable processes, even between time slices. Resident pages of sleeping processes are inactive.
- The backing store is written to `csopesy-backing-store.txt` in the working directory. It lists every page that is not in memory, with its non-zero words as `0x<address>=<value>`.



### Optional marquee commands
The marquee feature was retained from a previous project:

- `start_marquee`: start the marquee animation.
- `stop_marquee`: stop the marquee animation.
- `set_text <text>`: change the marquee text.
- `set_speed <speed>`: set the marquee speed in milliseconds. The value must be a positive integer.
