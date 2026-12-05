// CSOPESY S04-Y2627T1 - GROUP 6
// This file contains the implementation of the Process class: random instruction
// generation, running one CPU tick (memory reads and writes go through the MemoryManager),
// the process-smi text and the parser for the instructions typed with screen -c.
//

#include "Process.h"
#include "MemoryManager.h"
#include <algorithm>
#include <cctype>
#include <ctime>
#include <iomanip>
#include <random>
#include <sstream>
#include <stdexcept>

// trim is defined in OperatingSystem.cpp
std::string trim(const std::string& text);

// variable name pool for generated instructions
static const std::string varNames[] = {"x", "y", "z", "a", "b", "c"};
static const uint64_t varCount = sizeof(varNames) / sizeof(varNames[0]);

// one random number generator for all processes. Every call happens under the scheduler mutex
// https://en.cppreference.com/w/cpp/numeric/random/mersenne_twister_engine
static std::mt19937_64 rng(std::random_device{}());

// random integer in [low, high]
// https://en.cppreference.com/w/cpp/numeric/random/uniform_int_distribution
uint64_t randomBetween(uint64_t low, uint64_t high) {
	std::uniform_int_distribution<uint64_t> dist(low, high);
	return dist(rng);
}

// Helper to get the current local time as text in a put_time format
// https://en.cppreference.com/w/cpp/io/manip/put_time
static std::string localTimeText(const char* format) {
	std::time_t now = std::time(nullptr);
	std::tm local{};
	// https://en.cppreference.com/w/c/chrono/localtime
	localtime_s(&local, &now);
	std::ostringstream out;
	out << std::put_time(&local, format);
	return out.str();
}

// local time as %m/%d/%Y %I:%M:%S%p
static std::string timeNow() {
	return localTimeText("%m/%d/%Y %I:%M:%S%p");
}

// clamp a result into the uint16 range [0, 65535]
static uint16_t clampToUint16(int64_t value) {
	if (value < 0) return 0;
	if (value > 65535) return 65535;
	return static_cast<uint16_t>(value);
}

// random variable operand from the name pool
static Operand randomVarOperand() {
	Operand op;
	op.isVar = true;
	op.name = varNames[randomBetween(0, varCount - 1)];
	return op;
}

// random operand: a variable half of the time, otherwise a literal in [0, 100]
static Operand randomValueOperand() {
	if (randomBetween(0, 1) == 1) {
		return randomVarOperand();
	}
	Operand op;
	op.value = static_cast<uint16_t>(randomBetween(0, 100));
	return op;
}

// random valid address for READ / WRITE: an even address where both bytes fit in the process memory.
// the symbol table takes the first 64 bytes, so the addresses start after it when there is room
static uint32_t randomAddress(uint64_t memorySize) {
	uint64_t low = memorySize > 64 ? 64 : 0;
	return static_cast<uint32_t>(2 * randomBetween(low / 2, (memorySize - 2) / 2));
}

// make one random simple instruction (PRINT, DECLARE, ADD, SUBTRACT, SLEEP, READ or WRITE)
static Instruction randomSimple(uint64_t memorySize) {
	Instruction ins{};
	// SLEEP is rare (1 in 100) and short (1 to 5 ticks) so a process spends most of its time on a core.
	// otherwise one of PRINT, DECLARE, ADD, SUBTRACT, READ or WRITE
	if (randomBetween(1, 100) == 1) {
		ins.type = SLEEP;
	}
	else {
		const InstructionType others[] = {PRINT, DECLARE, ADD, SUBTRACT, READ, WRITE};
		ins.type = others[randomBetween(0, 5)];
	}
	switch (ins.type) {
	case DECLARE:
		ins.a = randomVarOperand();
		ins.b.value = static_cast<uint16_t>(randomBetween(0, 65535));
		break;
	case ADD:
	case SUBTRACT:
		ins.a = randomVarOperand();
		ins.b = randomValueOperand();
		ins.c = randomValueOperand();
		break;
	case SLEEP:
		ins.a.value = static_cast<uint16_t>(randomBetween(1, 5));
		break;
	case READ:
		ins.a = randomVarOperand();
		ins.address = randomAddress(memorySize);
		break;
	case WRITE:
		ins.address = randomAddress(memorySize);
		ins.b = randomValueOperand();
		break;
	default:
		// PRINT has no parts, so it prints the hello message
		break;
	}
	return ins;
}

// Process implementation
// process with random instructions. The instructions are made on the first run
Process::Process(const std::string& name, int id, uint64_t minIns, uint64_t maxIns, uint64_t memorySize, std::size_t numPages, bool exclusiveMemory) {
	this->id = id;
	this->name = name;
	this->created = timeNow();
	this->core = -1;
	this->memorySize = memorySize;
	this->exclusiveMemory = exclusiveMemory;

	// pick how many lines this process will run
	this->totalLines = randomBetween(minIns, maxIns);
	this->executedLines = 0;
	this->delayLeft = 0;
	this->quantumUsed = 0;
	this->wakeTick = 0;
	this->generated = false;
	this->finished = false;
	this->violated = false;
	this->violationAddress = 0;
	this->pageTable = std::vector<int>(numPages, -1);
	this->residentPages = 0;
	this->pc = 0;
}

// process with user instructions (screen -c). They are used as they are
Process::Process(const std::string& name, int id, const std::vector<Instruction>& instructions, uint64_t memorySize, std::size_t numPages) {
	this->id = id;
	this->name = name;
	this->created = timeNow();
	this->core = -1;
	this->memorySize = memorySize;

	this->instructions = instructions;
	this->totalLines = instructions.size();
	this->executedLines = 0;
	this->delayLeft = 0;
	this->quantumUsed = 0;
	this->wakeTick = 0;
	this->generated = true;
	this->finished = false;
	this->violated = false;
	this->violationAddress = 0;
	this->pageTable = std::vector<int>(numPages, -1);
	this->residentPages = 0;
	this->pc = 0;
}

// add instructions for `remaining` executed lines. FOR loops are nested at most 3 deep
void Process::generate(uint64_t remaining, int depth) {
	while (remaining > 0) {
		// 1 in 10 chance of a loop (only with room for a body and while nesting is below 3)
		if (depth < 3 && remaining >= 4 && randomBetween(1, 10) == 1) {
			uint64_t repeats = randomBetween(2, 4);
			uint64_t bodyLines = randomBetween(1, std::min<uint64_t>(remaining / repeats, 8));

			// emit the FOR header now and fill in the body length after the body is made
			std::size_t header = this->instructions.size();
			Instruction loop{};
			loop.type = FOR;
			loop.a.value = static_cast<uint16_t>(repeats);
			this->instructions.push_back(loop);

			this->generate(bodyLines, depth + 1);
			this->instructions[header].b.value = static_cast<uint16_t>(this->instructions.size() - header - 1);

			remaining -= repeats * bodyLines;
		}
		else {
			// note: every instruction is stored, so a huge max-ins uses a lot of memory
			this->instructions.push_back(randomSimple(this->memorySize));
			remaining--;
		}
	}
}

// slot of a variable (2 bytes each, up to 64 bytes or the size of the process)
bool Process::findOrDeclare(const std::string& name, int& slot, bool& isNew) {
	std::map<std::string, int>::iterator found = this->symbols.find(name);
	if (found != this->symbols.end()) {
		slot = found->second;
		isNew = false;
		return true;
	}
	if (this->symbols.size() >= std::min<uint64_t>(32, this->memorySize / 2)) return false;
	slot = static_cast<int>(this->symbols.size());
	this->symbols[name] = slot;
	isNew = true;
	return true;
}

// 16 bit little endian read: low byte at address, high byte at address + 1
uint16_t Process::readWord(MemoryManager& mem, uint32_t address) {
	uint16_t low = mem.readByte(*this, address);
	uint16_t high = mem.readByte(*this, address + 1);
	return static_cast<uint16_t>(low | (high << 8));
}

// 16 bit little endian write
void Process::writeWord(MemoryManager& mem, uint32_t address, uint16_t value) {
	mem.writeByte(*this, address, static_cast<uint8_t>(value & 0xFF));
	mem.writeByte(*this, address + 1, static_cast<uint8_t>(value >> 8));
}

// value of a variable. A new variable starts at 0 and a full symbol table reads as 0 without memory access
uint16_t Process::getVar(MemoryManager& mem, const std::string& name) {
	int slot = 0;
	bool isNew = false;
	if (!this->findOrDeclare(name, slot, isNew)) return 0;
	if (isNew) {
		this->writeWord(mem, static_cast<uint32_t>(2 * slot), 0);
		return 0;
	}
	return this->readWord(mem, static_cast<uint32_t>(2 * slot));
}

// assign a variable. A full symbol table drops the value
void Process::setVar(MemoryManager& mem, const std::string& name, uint16_t value) {
	int slot = 0;
	bool isNew = false;
	if (!this->findOrDeclare(name, slot, isNew)) return;
	this->writeWord(mem, static_cast<uint32_t>(2 * slot), value);
}

uint16_t Process::readOperand(MemoryManager& mem, const Operand& op) {
	if (!op.isVar) {
		return op.value;
	}
	return this->getVar(mem, op.name);
}

// run one CPU tick on the given core
TickResult Process::runTick(int cpu, uint64_t delay, uint64_t tick, MemoryManager& memory) {
	this->quantumUsed++;

	// first run on a core: build the instruction list
	if (!this->generated) {
		this->generate(this->totalLines, 0);
		this->generated = true;
	}

	// busy-wait (delay-per-exec): stay on the core and do nothing this tick
	if (this->delayLeft > 0) {
		this->delayLeft--;
		return RUNNING;
	}

	// FOR headers take no tick: push their loop frames and go on to the next instruction
	while (this->pc < this->instructions.size() && this->instructions[this->pc].type == FOR) {
		const Instruction& header = this->instructions[this->pc];
		LoopFrame frame;
		frame.startPc = this->pc + 1;
		frame.endPc = this->pc + header.b.value;
		frame.remaining = header.a.value;
		this->loops.push_back(frame);
		this->pc++;
	}

	// run the instruction at pc. This counts as one executed line
	// (a reference: the list is only cleared after the last use of ins below)
	const Instruction& ins = this->instructions[this->pc];
	this->pc++;
	this->executedLines++;
	// This instruction already used one tick of the configured interval.
	this->delayLeft = delay > 0 ? delay - 1 : 0;

	bool sleeping = false;
	bool violation = false;
	if (ins.type == PRINT) {
		// no parts: a plain hello. Otherwise the text parts and the values of the variable parts
		std::string msg;
		if (ins.parts.empty()) {
			msg = "Hello world from " + this->name + "!";
		}
		else {
			for (const Operand& part : ins.parts) {
				if (part.isVar) {
					msg += std::to_string(this->getVar(memory, part.name));
				}
				else {
					msg += part.name;
				}
			}
		}
		this->logs.push_back("(" + timeNow() + ") Core:" + std::to_string(cpu) + " \"" + msg + "\"");
	}
	else if (ins.type == DECLARE) {
		// DECLARE(a = var, b = value)
		this->setVar(memory, ins.a.name, this->readOperand(memory, ins.b));
	}
	else if (ins.type == ADD) {
		// ADD(a = var, b, c): add in 64 bits, then clamp to uint16
		uint16_t left = this->readOperand(memory, ins.b);
		uint16_t right = this->readOperand(memory, ins.c);
		int64_t sum = static_cast<int64_t>(left) + right;
		this->setVar(memory, ins.a.name, clampToUint16(sum));
	}
	else if (ins.type == SUBTRACT) {
		// SUBTRACT(a = var, b, c): subtract in 64 bits, then clamp to uint16
		uint16_t left = this->readOperand(memory, ins.b);
		uint16_t right = this->readOperand(memory, ins.c);
		int64_t diff = static_cast<int64_t>(left) - right;
		this->setVar(memory, ins.a.name, clampToUint16(diff));
	}
	else if (ins.type == SLEEP) {
		// give up the core for a.value ticks
		sleeping = true;
		this->wakeTick = tick + ins.a.value;
	}
	else if (ins.type == READ || ins.type == WRITE) {
		// both bytes must fit inside the process memory, otherwise access violation
		if (static_cast<uint64_t>(ins.address) + 1 >= this->memorySize) {
			violation = true;
		}
		else if (ins.type == READ) {
			// READ(var, address)
			this->setVar(memory, ins.a.name, this->readWord(memory, ins.address));
		}
		else {
			// WRITE(address, value)
			uint16_t value = this->readOperand(memory, ins.b);
			this->writeWord(memory, ins.address, value);
		}
	}

	// reached the end of a loop body: repeat it, or leave the loop when it is done.
	// nested loops can end on the same instruction, so keep checking the outer loops
	while (!this->loops.empty() && this->pc == this->loops.back().endPc + 1) {
		this->loops.back().remaining--;
		if (this->loops.back().remaining > 0) {
			this->pc = this->loops.back().startPc;
			break;
		}
		this->loops.pop_back();
	}

	// access violation, or ran past the last instruction: the process is done
	if (violation || this->pc >= this->instructions.size()) {
		if (violation) {
			this->violated = true;
			this->violationTime = localTimeText("%H:%M:%S");
			this->violationAddress = ins.address;
		}
		this->finished = true;
		// free what is not needed any more (name, logs and counters stay for process-smi)
		this->instructions.clear();
		this->instructions.shrink_to_fit();
		this->loops.clear();
		this->loops.shrink_to_fit();
		this->symbols.clear();
		return violation ? TERMINATED : FINISHED;
	}

	if (sleeping) {
		return SLEEPING;
	}
	return RUNNING;
}

// the scheduler put this process on a core: start a new time slice
void Process::enterCore(int cpu) {
	this->core = cpu;
	this->quantumUsed = 0;
}

void Process::leaveCore() {
	this->core = -1;
}

std::string Process::smi() const {
	std::ostringstream out;
	out << "Process name: " << this->name << std::endl
		<< "ID: " << this->id << std::endl
		<< "Memory: " << this->memorySize << " bytes (" << this->pageTable.size() << " pages, "
		<< this->residentPages << " in memory)" << std::endl
		<< "Logs:" << std::endl;
	for (const std::string& line : this->logs) {
		out << line << std::endl;
	}
	out << std::endl;

	if (this->violated) {
		out << this->violationMessage() << std::endl;
	}
	else if (this->finished) {
		out << "Finished!" << std::endl;
	}
	else {
		out << "Current instruction line: " << this->executedLines << std::endl
			<< "Lines of code: " << this->totalLines << std::endl;
	}
	return out.str();
}

// frame of a page (-1 if it is not in memory)
int Process::getFrame(std::size_t page) const {
	return this->pageTable[page];
}

// the memory manager puts a page in a frame (frame >= 0) or takes it out (frame = -1)
void Process::setFrame(std::size_t page, int frame) {
	// keep the resident page count in step with the page table
	if (this->pageTable[page] < 0 && frame >= 0) {
		this->residentPages++;
	}
	else if (this->pageTable[page] >= 0 && frame < 0) {
		this->residentPages--;
	}
	this->pageTable[page] = frame;
}

// Getter implementations
int Process::getId() const {
	return this->id;
}

std::string Process::getName() const {
	return this->name;
}

std::string Process::getCreated() const {
	return this->created;
}

int Process::getCore() const {
	return this->core;
}

uint64_t Process::getExecutedLines() const {
	return this->executedLines;
}

uint64_t Process::getTotalLines() const {
	return this->totalLines;
}

uint64_t Process::getQuantumUsed() const {
	return this->quantumUsed;
}

uint64_t Process::getWakeTick() const {
	return this->wakeTick;
}

bool Process::isFinished() const {
	return this->finished;
}

std::size_t Process::getResidentPages() const {
	return this->residentPages;
}

std::size_t Process::getNumPages() const {
	return this->pageTable.size();
}

uint64_t Process::getMemorySize() const {
	return this->memorySize;
}

bool Process::needsExclusiveMemory() const {
	return this->exclusiveMemory;
}

bool Process::isViolated() const {
	return this->violated;
}

// text shown when the process was shut down by a memory access violation
std::string Process::violationMessage() const {
	std::ostringstream out;
	out << "Process " << this->name << " shut down due to memory access violation error that occurred at "
		<< this->violationTime << ". 0x" << std::uppercase << std::hex << this->violationAddress << " invalid.";
	return out.str();
}

// ---- screen -c instruction parser ----

// split text on sep, but not on a sep inside double quotes
static std::vector<std::string> splitOutsideQuotes(const std::string& text, char sep) {
	std::vector<std::string> pieces;
	std::string current;
	bool inQuotes = false;
	for (char ch : text) {
		if (ch == '"') inQuotes = !inQuotes;
		if (ch == sep && !inQuotes) {
			pieces.push_back(current);
			current.clear();
		}
		else {
			current += ch;
		}
	}
	pieces.push_back(current);
	return pieces;
}

// true if the text is only digits (and not empty)
static bool isAllDigits(const std::string& text) {
	if (text.empty()) return false;
	for (char ch : text) {
		if (!std::isdigit(static_cast<unsigned char>(ch))) return false;
	}
	return true;
}

// identifier: a letter or '_' first, then letters, digits or '_'
static bool isIdentifier(const std::string& text) {
	if (text.empty()) return false;
	if (!std::isalpha(static_cast<unsigned char>(text[0])) && text[0] != '_') return false;
	for (char ch : text) {
		if (!std::isalnum(static_cast<unsigned char>(ch)) && ch != '_') return false;
	}
	return true;
}

// number token clamped to the uint16 range (a huge number is 65535)
// https://en.cppreference.com/w/cpp/string/basic_string/stol
static uint16_t parseLiteral(const std::string& digits) {
	try {
		return clampToUint16(std::stoll(digits));
	}
	catch (const std::out_of_range&) {
		return 65535;
	}
}

// address token: hex with an optional 0x / 0X prefix, at most 0xFFFFFFFF
static bool parseAddress(const std::string& token, uint32_t& address) {
	std::string digits = token;
	if (digits.size() > 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) {
		digits = digits.substr(2);
	}
	if (digits.empty()) return false;
	for (char ch : digits) {
		if (!std::isxdigit(static_cast<unsigned char>(ch))) return false;
	}
	try {
		unsigned long long value = std::stoull(digits, nullptr, 16);
		if (value > 0xFFFFFFFFULL) return false;
		address = static_cast<uint32_t>(value);
		return true;
	}
	catch (const std::out_of_range&) {
		return false;
	}
}

// operand token: all digits is a literal, an identifier is a variable
static bool parseOperand(const std::string& token, Operand& op) {
	if (isAllDigits(token)) {
		op.isVar = false;
		op.value = parseLiteral(token);
		return true;
	}
	if (isIdentifier(token)) {
		op.isVar = true;
		op.name = token;
		return true;
	}
	return false;
}

// PRINT parts: "text", a number or a variable, joined with +. rest is the text after the keyword
static bool parsePrint(const std::string& rest, std::vector<Operand>& parts) {
	// the text between the first '(' and the last ')', or the whole rest when there are no brackets
	std::string inner = rest;
	std::size_t open = rest.find('(');
	if (open != std::string::npos) {
		std::size_t close = rest.rfind(')');
		if (close == std::string::npos || close < open) return false;
		inner = rest.substr(open + 1, close - open - 1);
	}

	for (const std::string& piece : splitOutsideQuotes(inner, '+')) {
		std::string part = trim(piece);
		Operand op;
		if (part.size() >= 2 && part.front() == '"' && part.back() == '"') {
			// quoted text without the quotes
			op.name = part.substr(1, part.size() - 2);
		}
		else if (isAllDigits(part)) {
			// a number is printed as text
			op.name = part;
		}
		else if (isIdentifier(part)) {
			op.isVar = true;
			op.name = part;
		}
		else {
			return false;
		}
		parts.push_back(op);
	}
	return !parts.empty();
}

// tokens of the rest of an instruction. '(' ')' and ',' count as spaces
static std::vector<std::string> tokenize(const std::string& rest) {
	std::string clean = rest;
	for (char& ch : clean) {
		if (ch == '(' || ch == ')' || ch == ',') ch = ' ';
	}
	std::vector<std::string> tokens;
	std::istringstream in(clean);
	std::string token;
	while (in >> token) {
		tokens.push_back(token);
	}
	return tokens;
}

// one instruction from one piece of the text. False if it is not valid
static bool parseOne(const std::string& piece, Instruction& ins) {
	// keyword: the leading letters (case sensitive)
	std::size_t end = 0;
	while (end < piece.size() && std::isalpha(static_cast<unsigned char>(piece[end]))) {
		end++;
	}
	std::string keyword = piece.substr(0, end);
	std::string rest = piece.substr(end);

	if (keyword == "PRINT") {
		ins.type = PRINT;
		return parsePrint(rest, ins.parts);
	}

	std::vector<std::string> tokens = tokenize(rest);
	if (keyword == "DECLARE") {
		// DECLARE var value
		if (tokens.size() != 2 || !isIdentifier(tokens[0])) return false;
		ins.type = DECLARE;
		ins.a.isVar = true;
		ins.a.name = tokens[0];
		return parseOperand(tokens[1], ins.b);
	}
	if (keyword == "ADD" || keyword == "SUBTRACT") {
		// ADD var op op
		if (tokens.size() != 3 || !isIdentifier(tokens[0])) return false;
		ins.type = keyword == "ADD" ? ADD : SUBTRACT;
		ins.a.isVar = true;
		ins.a.name = tokens[0];
		return parseOperand(tokens[1], ins.b) && parseOperand(tokens[2], ins.c);
	}
	if (keyword == "SLEEP") {
		// SLEEP n
		if (tokens.size() != 1 || !isAllDigits(tokens[0])) return false;
		ins.type = SLEEP;
		ins.a.value = parseLiteral(tokens[0]);
		return true;
	}
	if (keyword == "READ") {
		// READ var addr
		if (tokens.size() != 2 || !isIdentifier(tokens[0])) return false;
		ins.type = READ;
		ins.a.isVar = true;
		ins.a.name = tokens[0];
		return parseAddress(tokens[1], ins.address);
	}
	if (keyword == "WRITE") {
		// WRITE addr op
		if (tokens.size() != 2) return false;
		ins.type = WRITE;
		return parseAddress(tokens[0], ins.address) && parseOperand(tokens[1], ins.b);
	}

	// anything else (FOR is not allowed in screen -c)
	return false;
}

// parse the instructions of screen -c: ';' separated, 1 to 50 of them
bool parseInstructions(const std::string& text, std::vector<Instruction>& out) {
	std::vector<Instruction> result;
	for (const std::string& raw : splitOutsideQuotes(text, ';')) {
		std::string piece = trim(raw);
		// empty pieces (like a trailing ;) are skipped
		if (piece.empty()) continue;
		Instruction ins;
		if (!parseOne(piece, ins)) return false;
		result.push_back(ins);
	}

	if (result.empty() || result.size() > 50) return false;
	out = result;
	return true;
}
