// CSOPESY S04-Y2627T1 - GROUP 6
// This header file contains the declarations of the Process class, the instruction types a
// process runs (PRINT, DECLARE, ADD, SUBTRACT, SLEEP, READ, WRITE and FOR) and the parser
// for the instructions typed with screen -c.
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

class MemoryManager;

// instruction types. PRINT to WRITE are generated randomly or read from screen -c, FOR is a loop header
enum InstructionType { PRINT, DECLARE, ADD, SUBTRACT, SLEEP, READ, WRITE, FOR };

// a value used by an instruction: a variable (by name) or a literal.
// for a PRINT part, name is the text (or the variable name when isVar is true)
struct Operand {
	bool isVar = false;
	std::string name;
	uint16_t value = 0;
};

// one flat instruction. For FOR: a.value = repeats, b.value = number of instructions in the body
struct Instruction {
	InstructionType type = PRINT;
	Operand a;
	Operand b;
	Operand c;
	// READ / WRITE: the virtual address
	uint32_t address = 0;
	// PRINT: the text parts and variable parts, in order
	std::vector<Operand> parts;
};

// one active loop. The body is the instructions from startPc to endPc (both included)
// and remaining is the number of iterations still to run
struct LoopFrame {
	std::size_t startPc;
	std::size_t endPc;
	int remaining;
};

// what happened to a process during one CPU tick. TERMINATED = shut down by a memory access violation
enum TickResult { RUNNING, SLEEPING, FINISHED, TERMINATED };

// a process with generated or user instructions. It runs on a core one tick at a time
class Process {
private:
	// process id (1, 2, 3...) and name (p01, screen_01...)
	int id;
	std::string name;
	// creation time formatted as %m/%d/%Y %I:%M:%S%p
	std::string created;
	// core the process is on (-1 when it is not on a core)
	int core;
	// virtual memory size in bytes
	uint64_t memorySize;
	bool exclusiveMemory = false;

	// executed lines so far and the total number of lines the process will run
	uint64_t executedLines;
	uint64_t totalLines;
	// ticks left of the busy-wait before the next instruction (delay-per-exec)
	uint64_t delayLeft;
	// ticks used on the current core (round robin time slice)
	uint64_t quantumUsed;
	// tick at which a sleeping process wakes up
	uint64_t wakeTick;
	// true once the instruction list has been generated (first run on a core)
	bool generated;
	bool finished;
	// access violation: the time (HH:MM:SS) and the address that was invalid
	bool violated;
	std::string violationTime;
	uint32_t violationAddress;

	// frame of each page (-1 = not in memory) and how many pages are in memory
	std::vector<int> pageTable;
	std::size_t residentPages;

	// flat instruction list, program counter and loop stack
	std::vector<Instruction> instructions;
	std::size_t pc;
	std::vector<LoopFrame> loops;
	// variable name -> slot (0 to 31) in the symbol table, freed when the process finishes
	// https://en.cppreference.com/w/cpp/container/map
	std::map<std::string, int> symbols;

	// log lines written by PRINT, e.g. (10/31/2026 09:15:22AM) Core:0 "Hello world from p01!"
	std::vector<std::string> logs;

	// add instructions for `remaining` executed lines (recursive for FOR loops)
	void generate(uint64_t remaining, int depth);
	// slot of a variable. A new name gets the next free slot. False if the table is full
	bool findOrDeclare(const std::string& name, int& slot, bool& isNew);
	// 16 bit little endian word at a virtual address
	uint16_t readWord(MemoryManager& mem, uint32_t address);
	void writeWord(MemoryManager& mem, uint32_t address, uint16_t value);
	// variable value (undeclared names read as 0 and get declared) and assignment
	uint16_t getVar(MemoryManager& mem, const std::string& name);
	void setVar(MemoryManager& mem, const std::string& name, uint16_t value);
	// value of an operand
	uint16_t readOperand(MemoryManager& mem, const Operand& op);

public:
	// constructor for random instructions (the instructions are made on the first run)
	Process(const std::string& name, int id, uint64_t minIns, uint64_t maxIns, uint64_t memorySize, std::size_t numPages, bool exclusiveMemory);
	// constructor for user instructions (screen -c)
	Process(const std::string& name, int id, const std::vector<Instruction>& instructions, uint64_t memorySize, std::size_t numPages);

	// run one CPU tick on the given core and report what happened
	TickResult runTick(int cpu, uint64_t delay, uint64_t tick, MemoryManager& memory);

	// the scheduler puts this process on a core / takes it off
	void enterCore(int cpu);
	void leaveCore();

	// text for process-smi: name, id, memory, logs and progress (or Finished! / the violation)
	std::string smi() const;

	// page table: frame of a page (-1 if not in memory), and the memory manager moves pages
	int getFrame(std::size_t page) const;
	void setFrame(std::size_t page, int frame);

	// getters
	int getId() const;
	std::string getName() const;
	std::string getCreated() const;
	int getCore() const;
	uint64_t getExecutedLines() const;
	uint64_t getTotalLines() const;
	uint64_t getQuantumUsed() const;
	uint64_t getWakeTick() const;
	bool isFinished() const;
	std::size_t getResidentPages() const;
	std::size_t getNumPages() const;
	uint64_t getMemorySize() const;
	bool needsExclusiveMemory() const;
	bool isViolated() const;
	// text for an access violation, e.g. "Process p01 shut down due to memory access violation error ..."
	std::string violationMessage() const;
};

// random integer in [low, high]
uint64_t randomBetween(uint64_t low, uint64_t high);

// parse the ';' separated instructions typed with screen -c. False if they are not valid (1 to 50)
bool parseInstructions(const std::string& text, std::vector<Instruction>& out);
