// CSOPESY S04-Y2627T1 - GROUP 6
// This file contains the implementation of the OperatingSystem class, which manages
// the CLI commands, config.txt, the process screens and the marquee animation.
//
#include "OperatingSystem.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <set>
#include <stdexcept>

// largest value allowed by the config keys that have a 2^32 limit
static const long long maxConfigValue = 4294967296LL;

// Helper to remove leading and trailing whitespace from string
std::string trim(const std::string& text)
{
	const char* WhiteSpace = " \t\v\r\n";
	std::size_t start = text.find_first_not_of(WhiteSpace);
	std::size_t end = text.find_last_not_of(WhiteSpace);
	return start == std::string::npos ? std::string() : text.substr(start, end - start + 1);
}

bool isValidMemorySize(long long size, long long minimum) {
	return size >= minimum && size <= 65536 && (size & (size - 1)) == 0;
}

// Helper to read a number from config text. Returns false if the text is not a number
// https://en.cppreference.com/w/cpp/string/basic_string/stol
static bool parseNumber(const std::string& text, long long& number) {
	try {
		std::size_t parsed = 0;
		number = std::stoll(text, &parsed);
		return parsed == text.size();
	}
	catch (const std::logic_error&) {
		return false;
	}
}

// keep a config number inside [low, high]
static uint64_t clampToRange(long long number, long long low, long long high) {
	if (number < low) number = low;
	if (number > high) number = high;
	return static_cast<uint64_t>(number);
}

// Constructor implementation
OperatingSystem::OperatingSystem() : marquee(30) {
	this->initialized = false;

	// set the supported commands and descriptions
	this->commands = {
		{"help", "Display available commands"},
		{"clear", "Clear the screen"},
		{"exit", "Exit the program"},

		{"initialize", "Initialize the operating system"},
		{"screen -s <name> <memory>", "Create process <name> with <memory> bytes and open its screen"},
		{"screen -c <name> [<memory>] \"<instructions>\"", "Create process <name> from <instructions> (separated by ;)"},
		{"screen -r <name>", "Open the screen of process <name> (finished ones too)"},
		{"screen -ls", "List running and finished processes"},
		{"scheduler-start", "Start the scheduler"},
		{"scheduler-stop", "Stop the scheduler"},
		{"scheduler-test", "Alias of scheduler-start"},
		{"report-util", "Report system utilization"},
		{"process-smi", "Show CPU and memory usage"},
		{"vmstat", "Show memory and CPU tick statistics"},

		// MARQUEE CONTROL COMMANDS
		{"start_marquee", "Start marquee text animation"},
		{"stop_marquee", "Stop marquee text animation"},
		{"set_text <text>", "Set <text> as the text to be displayed in the marquee animation"},
		{"set_speed <speed>", "Set <speed> as the speed of the marquee animation in milliseconds"},
	};

	// marquee is 30 characters wide by default, adjust if need
}

// Getter implementation
std::map<std::string, std::string> OperatingSystem::getCommands() const {
	return this->commands;
}

bool OperatingSystem::isInitialized() const {
	return this->initialized;
}

// Command implementations
void OperatingSystem::initialize() {
	// only one initialization per run
	if (this->initialized) {
		std::cout << "Emulator is already initialized." << std::endl;
		return;
	}

	// config.txt is read from the working directory
	std::ifstream in("config.txt");
	if (!in) {
		std::cout << "Error: config.txt not found." << std::endl;
		return;
	}

	// start from the defaults (same values as the sample config.txt)
	SchedulerConfig cfg;

	// read key value pairs.
	// unknown keys ignored but known values must be valid
	std::set<std::string> seenKeys; // track keys
	std::string key;
	std::string value;
	while (in >> key) {
		if (!(in >> value)) {
			std::cout << "Error: missing value for configuration key \"" << key << "\" in config.txt." << std::endl;
			return;
		}

		if (key == "scheduler") {
			// the value may be quoted, e.g. "rr"
			cfg.scheduler.clear();
			for (char ch : value) {
				if (ch != '"') cfg.scheduler += ch;
			}
			seenKeys.insert(key);
			continue;
		}

		const bool isNumericKey = key == "num-cpu"
			|| key == "quantum-cycles"
			|| key == "batch-process-freq"
			|| key == "min-ins"
			|| key == "max-ins"
			|| key == "delays-per-exec"
			|| key == "delay-per-exec"
			|| key == "max-overall-mem"
			|| key == "mem-per-frame"
			|| key == "min-mem-per-proc"
			|| key == "max-mem-per-proc";
		if (!isNumericKey) continue;

		// A frame or generated process can be as small as one 16-bit word.
		const bool isMemoryKey = key == "max-overall-mem" || key == "mem-per-frame"
			|| key == "min-mem-per-proc" || key == "max-mem-per-proc";
		const long long minimumMemory = key == "max-overall-mem" ? 64 : 2;
		long long number = 0;
		const bool isNumber = parseNumber(value, number);
		if (isMemoryKey && !(isNumber && isValidMemorySize(number, minimumMemory))) {
			std::cout << "Error: " << key << " must be a power of 2 between " << minimumMemory << " and 65536." << std::endl;
			return;
		}
		if (!isNumber) {
			std::cout << "Error: invalid value \"" << value
				<< "\" for configuration key in config.txt." << std::endl;
			return;
		}

		if (key == "num-cpu") {
			cfg.numCpu = clampToRange(number, 1, 128);
			seenKeys.insert(key);
		}
		else if (key == "quantum-cycles") {
			cfg.quantumCycles = clampToRange(number, 1, maxConfigValue);
			seenKeys.insert(key);
		}
		else if (key == "batch-process-freq") {
			cfg.batchProcessFreq = clampToRange(number, 1, maxConfigValue);
			seenKeys.insert(key);
		}
		else if (key == "min-ins") {
			cfg.minIns = clampToRange(number, 1, maxConfigValue);
			seenKeys.insert(key);
		}
		else if (key == "max-ins") {
			cfg.maxIns = clampToRange(number, 1, maxConfigValue);
			seenKeys.insert(key);
		}
		else if (key == "delays-per-exec" || key == "delay-per-exec") {
			cfg.delayPerExec = clampToRange(number, 0, maxConfigValue);
			seenKeys.insert("delays-per-exec");
		}
		else if (key == "max-overall-mem") {
			cfg.maxOverallMem = static_cast<uint64_t>(number);
			seenKeys.insert(key);
		}
		else if (key == "mem-per-frame") {
			cfg.memPerFrame = static_cast<uint64_t>(number);
			seenKeys.insert(key);
		}
		else if (key == "min-mem-per-proc") {
			cfg.minMemPerProc = static_cast<uint64_t>(number);
			seenKeys.insert(key);
		}
		else if (key == "max-mem-per-proc") {
			cfg.maxMemPerProc = static_cast<uint64_t>(number);
			seenKeys.insert(key);
		}
	}

	const std::string requiredKeys[] = {
		"num-cpu", "scheduler", "quantum-cycles", "batch-process-freq",
		"min-ins", "max-ins", "delays-per-exec",
		"max-overall-mem", "mem-per-frame", "min-mem-per-proc", "max-mem-per-proc"
	};

	// check all required keys present
	// if missing, prompt error
	for (const std::string& requiredKey : requiredKeys) {
		if (!seenKeys.contains(requiredKey)) {
			std::cout << "Error: missing required configuration key \""
				<< requiredKey << "\" in config.txt." << std::endl;
			return;
		}
	}

	// max-ins can not be smaller than min-ins
	if (cfg.maxIns < cfg.minIns) {
		cfg.maxIns = cfg.minIns;
	}

	if (cfg.scheduler != "fcfs" && cfg.scheduler != "rr") {
		std::cout << "Error: scheduler must be \"fcfs\" or \"rr\"." << std::endl;
		return;
	}

	// max-mem-per-proc can not be smaller than min-mem-per-proc
	if (cfg.maxMemPerProc < cfg.minMemPerProc) {
		cfg.maxMemPerProc = cfg.minMemPerProc;
	}

	// a frame can not be bigger than the whole physical memory
	if (cfg.memPerFrame > cfg.maxOverallMem) {
		std::cout << "Error: mem-per-frame can not be larger than max-overall-mem." << std::endl;
		return;
	}

	// show the loaded values
	std::cout << "num-cpu: " << cfg.numCpu << std::endl
		<< "scheduler: " << cfg.scheduler << std::endl
		<< "quantum-cycles: " << cfg.quantumCycles << std::endl
		<< "batch-process-freq: " << cfg.batchProcessFreq << std::endl
		<< "min-ins: " << cfg.minIns << std::endl
		<< "max-ins: " << cfg.maxIns << std::endl
		<< "delay-per-exec: " << cfg.delayPerExec << std::endl
		<< "max-overall-mem: " << cfg.maxOverallMem << std::endl
		<< "mem-per-frame: " << cfg.memPerFrame << std::endl
		<< "min-mem-per-proc: " << cfg.minMemPerProc << std::endl
		<< "max-mem-per-proc: " << cfg.maxMemPerProc << std::endl;

	// start the scheduler. It keeps running until the program exits
	this->scheduler.start(cfg);
	this->initialized = true;
}

// screen -s <name> <memory>: create a process with random instructions and open its screen
void OperatingSystem::screenCreate(const std::string& name, uint64_t memorySize) {
	std::shared_ptr<Process> proc = this->scheduler.addNamedProcess(name, memorySize, std::vector<Instruction>());
	if (!proc) {
		std::cout << "Process " << name << " already exists." << std::endl;
		return;
	}
	this->processScreen(proc);
}

// screen -c <name> [<memory>] "<instructions>": create a process with the given instructions.
// stays in the main menu
void OperatingSystem::screenCreateProgram(const std::string& name, uint64_t memorySize, const std::vector<Instruction>& instructions) {
	std::shared_ptr<Process> proc = this->scheduler.addNamedProcess(name, memorySize, instructions);
	if (!proc) {
		std::cout << "Process " << name << " already exists." << std::endl;
		return;
	}
	std::cout << "Process " << name << " created with " << memorySize << " bytes of memory." << std::endl;
}

// screen -r <name>: open the screen of a process (finished ones too). A process shut down
// by a memory access violation prints why instead
void OperatingSystem::screenAttach(const std::string& name) {
	std::shared_ptr<Process> proc = this->scheduler.findByName(name);
	if (!proc) {
		std::cout << "Process " << name << " not found." << std::endl;
		return;
	}
	std::string violation = this->scheduler.violationText(proc);
	if (!violation.empty()) {
		std::cout << violation << std::endl;
		return;
	}
	this->processScreen(proc);
}

// process screen: process-smi shows the process, exit goes back to the main menu
void OperatingSystem::processScreen(const std::shared_ptr<Process>& proc) {
	std::system("cls");

	// show the process once when the screen opens
	std::string text = this->scheduler.processSmi(proc);
	{
		std::lock_guard<std::mutex> lk(Marquee::ConsoleMutex());
		std::cout << text << std::endl;
	}

	std::string line;
	while (true) {
		// prompt (lock console while doing so)
		{
			std::lock_guard<std::mutex> lk(Marquee::ConsoleMutex());
			std::cout << "root:\\> " << std::flush;
		}
		// end of input leaves the screen
		if (!std::getline(std::cin, line)) return;

		line = trim(line);
		if (line == "process-smi") {
			text = this->scheduler.processSmi(proc);
			std::lock_guard<std::mutex> lk(Marquee::ConsoleMutex());
			std::cout << text << std::endl;
		}
		else if (line == "exit") {
			// back to the main menu
			this->clearScreen();
			return;
		}
		else {
			std::cout << "Command \"" << line << "\" not recognized." << std::endl;
		}
	}
}

void OperatingSystem::schedulerStart() {
	if (this->scheduler.startGenerating()) {
		std::cout << "Scheduler started generating processes." << std::endl;
	}
	else {
		std::cout << "Scheduler is already running." << std::endl;
	}
}

void OperatingSystem::schedulerStop() {
	if (this->scheduler.stopGenerating()) {
		std::cout << "Scheduler stopped generating processes." << std::endl;
	}
	else {
		std::cout << "Scheduler is not running." << std::endl;
	}
}

// report-util: save the report to csopesy-log.txt (overwritten every time)
void OperatingSystem::reportUtil() {
	std::string text = this->scheduler.report();

	std::ofstream out("csopesy-log.txt", std::ios::trunc);
	if (!out) {
		std::cout << "Error: could not write csopesy-log.txt." << std::endl;
		return;
	}
	out << text;
	out.close();

	std::lock_guard<std::mutex> lk(Marquee::ConsoleMutex());
	std::cout << "Report generated at " << std::filesystem::absolute("csopesy-log.txt").string() << "!" << std::endl;
}

// process-smi (main menu): cpu and memory usage
void OperatingSystem::processSmi() {
	std::string text = this->scheduler.processSmiSummary();
	std::lock_guard<std::mutex> lk(Marquee::ConsoleMutex());
	std::cout << text << std::flush;
}

// vmstat: memory and cpu tick counters
void OperatingSystem::vmstat() {
	std::string text = this->scheduler.vmstat();
	std::lock_guard<std::mutex> lk(Marquee::ConsoleMutex());
	std::cout << text << std::flush;
}

void OperatingSystem::clearScreen() const {
	if (this->marquee.getRunning()) {
		// clear but keep marquee running
		std::lock_guard<std::mutex> lk(Marquee::ConsoleMutex());
		std::cout << "\033[2J\033[2;1H" << std::flush;

	}
	else {
		// print main menu if marquee not running
		std::system("cls");
		OperatingSystem::printMainMenu();
	}
}

// Display menu header
void OperatingSystem::printMainMenu() const {
	std::cout << R"(   ___________ ____  ____  _____________  __
  / ____/ ___// __ \/ __ \/ ____/ ___/\ \/ /
 / /    \__ \/ / / / /_/ / __/  \__ \  \  /
/ /___ ___/ / /_/ / ____/ /___ ___/ /  / /
\____//____/\____/_/   /_____//____/  /_/
)" << std::endl;

	std::cout << "Welcome to CSOPESY OS Emulator!" << std::endl << std::endl;
	std::cout << "Group developer:" << std::endl;
	std::cout << "Ong, David Zachary" << std::endl;
	std::cout << "Ho, Denise Liana" << std::endl;
	std::cout << "Valle, Jose Edgardo" << std::endl;
	std::cout << "Biacora, Luis Gabriel" << std::endl << std::endl;
	std::cout << "Version date:" << std::endl;
	std::cout << "12/02/2026" << std::endl;
}

// Display commands
void OperatingSystem::printCommands() const {
	std::cout << "Available commands:" << std::endl;
	for (const auto& [command, description] : this->commands) {
		std::cout << "  "
			<< std::left << std::setw(20) << command // left align cmd names and set width = 20
			<< ": " << description << std::endl;
	}
}

// Marquee control
void OperatingSystem::startMarquee() {
	this->marquee.start();
}

void OperatingSystem::stopMarquee() {
	this->marquee.stop();
	std::cout << "Marquee animation stopped." << std::endl;

	this->clearScreen();
}

void OperatingSystem::setMarqueeText(const std::string& text) {
	this->marquee.setText(text);
	std::cout << "Marquee text set to: \"" << text << "\"" << std::endl;
}

void OperatingSystem::setMarqueeSpeed(int speed) {
	this->marquee.setSpeed(speed);
	std::cout << "Marquee speed set to: " << speed << " ms" << std::endl;
}

// screen -ls: print the report
void OperatingSystem::screenList() {
	std::string text = this->scheduler.report();
	std::lock_guard<std::mutex> lk(Marquee::ConsoleMutex());
	std::cout << text << std::flush;
}
