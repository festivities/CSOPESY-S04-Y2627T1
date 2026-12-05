// CSOPESY S04-Y2627T1 - GROUP 6
// This file contains the implementation of the Scheduler class. One scheduler thread runs
// a tick loop that moves processes between the ready queue, the cores and the sleep list,
// and keeps the memory manager in step with the cores.
// The scheduler thread never prints to the console.
//

#include "Scheduler.h"
#include <chrono>
#include <fstream>
#include <iomanip>
#include <sstream>

// one CPU tick lasts 10 ms of real time
static const int tickMs = 10;

// random power of 2 between low and high (both are powers of 2). The exponent is picked uniformly
static uint64_t randomPowerOfTwo(uint64_t low, uint64_t high) {
	uint64_t lowExp = 0;
	while ((static_cast<uint64_t>(1) << lowExp) < low) lowExp++;
	uint64_t highExp = 0;
	while ((static_cast<uint64_t>(1) << highExp) < high) highExp++;
	return static_cast<uint64_t>(1) << randomBetween(lowExp, highExp);
}

// Scheduler implementation
Scheduler::Scheduler() {
	this->tick = 0;
	this->genCounter = 0;
	this->generating = false;
	this->nextNameNumber = 1;
	this->activeTicks = 0;
	this->idleTicks = 0;
	this->running = false;
}

Scheduler::~Scheduler() {
	this->stop();
}

void Scheduler::start(const SchedulerConfig& cfg) {
	// if running already, do nothing
	if (this->running.load()) return;

	// one core slot per cpu, all idle
	this->config = cfg;
	this->cores.resize(static_cast<std::size_t>(this->config.numCpu));

	// physical memory with every frame free. The backing store file is written on the first tick
	this->memory.init(this->config.maxOverallMem, this->config.memPerFrame);

	// start the tick loop. It keeps running until the program exits
	this->running.store(true);
	this->schedulerThread = std::thread(&Scheduler::run, this);
}

void Scheduler::stop() {
	if (!this->running.load()) return;
	this->running.store(false);

	// wait for the tick loop to end (it checks the flag every tick)
	// https://en.cppreference.com/w/cpp/thread/thread/join
	if (this->schedulerThread.joinable()) {
		this->schedulerThread.join();
	}
}

bool Scheduler::startGenerating() {
	std::lock_guard<std::mutex> lk(this->mtx);
	if (this->generating) return false;
	this->generating = true;
	return true;
}

bool Scheduler::stopGenerating() {
	std::lock_guard<std::mutex> lk(this->mtx);
	if (!this->generating) return false;
	this->generating = false;
	return true;
}

std::shared_ptr<Process> Scheduler::addNamedProcess(const std::string& name, uint64_t memorySize, const std::vector<Instruction>& instructions) {
	std::lock_guard<std::mutex> lk(this->mtx);
	// a name can be reused only after its process finished
	std::shared_ptr<Process> existing = this->findProcess(name);
	if (existing && !existing->isFinished()) return nullptr;
	return this->makeProcess(name, memorySize, instructions, false);
}

std::shared_ptr<Process> Scheduler::findByName(const std::string& name) {
	std::lock_guard<std::mutex> lk(this->mtx);
	return this->findProcess(name);
}

std::string Scheduler::processSmi(const std::shared_ptr<Process>& proc) {
	std::lock_guard<std::mutex> lk(this->mtx);
	return proc->smi();
}

std::string Scheduler::violationText(const std::shared_ptr<Process>& proc) {
	std::lock_guard<std::mutex> lk(this->mtx);
	if (!proc->isViolated()) return "";
	return proc->violationMessage();
}

// text for process-smi in the main menu: cpu and memory usage and the processes that use memory
std::string Scheduler::processSmiSummary() {
	std::ostringstream out;
	std::lock_guard<std::mutex> lk(this->mtx);

	// cores in use
	std::size_t busy = 0;
	for (const std::shared_ptr<Process>& proc : this->cores) {
		if (proc) busy++;
	}
	std::size_t totalCores = this->cores.size();

	// frames in use and the memory size of one frame
	std::size_t usedFrames = this->memory.getUsedFrames();
	std::size_t numFrames = this->memory.getNumFrames();
	uint64_t frameSize = this->memory.getFrameSize();

	out << "--------------------------------------------" << std::endl
		<< "| PROCESS-SMI V01.00 Driver Version: 01.00 |" << std::endl
		<< "--------------------------------------------" << std::endl
		<< "CPU-Util: " << (busy * 100 / totalCores) << "%" << std::endl
		<< "Memory Usage: " << (usedFrames * frameSize) << "B / " << this->memory.getTotalMemory() << "B" << std::endl
		<< "Memory Util: " << (usedFrames * 100 / numFrames) << "%" << std::endl
		<< "Pages paged in: " << this->memory.getPagedIn() << std::endl
		<< "Pages paged out: " << this->memory.getPagedOut() << std::endl
		<< std::endl
		<< "============================================" << std::endl
		<< "Running processes and memory usage:" << std::endl
		<< "--------------------------------------------" << std::endl;

	// unfinished processes that are on a core or have pages in memory
	for (const std::shared_ptr<Process>& proc : this->all) {
		if (proc->isFinished()) continue;
		if (proc->getCore() < 0 && proc->getResidentPages() == 0) continue;
		out << std::left << std::setw(12) << proc->getName()
			<< (proc->getResidentPages() * frameSize) << "B" << std::endl;
	}
	out << "--------------------------------------------" << std::endl;

	return out.str();
}

// text for vmstat: memory and cpu tick counters (vmstat -s style)
std::string Scheduler::vmstat() {
	std::ostringstream out;
	std::lock_guard<std::mutex> lk(this->mtx);

	uint64_t frameSize = this->memory.getFrameSize();
	uint64_t total = this->memory.getTotalMemory();
	uint64_t used = this->memory.getUsedFrames() * frameSize;
	uint64_t active = this->memory.getActiveFrames(this->tick) * frameSize;

	// processes on a core, and unfinished processes that are not on a core
	uint64_t onCore = 0;
	for (const std::shared_ptr<Process>& proc : this->cores) {
		if (proc) onCore++;
	}
	uint64_t inactive = 0;
	for (const std::shared_ptr<Process>& proc : this->all) {
		if (!proc->isFinished() && proc->getCore() < 0) inactive++;
	}

	out << std::setw(12) << total << " B total memory" << std::endl
		<< std::setw(12) << used << " B used memory" << std::endl
		<< std::setw(12) << active << " B active memory" << std::endl
		<< std::setw(12) << (used - active) << " B inactive memory" << std::endl
		<< std::setw(12) << (total - used) << " B free memory" << std::endl
		<< std::setw(12) << onCore << " active processes" << std::endl
		<< std::setw(12) << inactive << " inactive processes" << std::endl
		<< std::setw(12) << this->idleTicks << " idle cpu ticks" << std::endl
		<< std::setw(12) << this->activeTicks << " active cpu ticks" << std::endl
		<< std::setw(12) << (this->idleTicks + this->activeTicks) << " total cpu ticks" << std::endl
		<< std::setw(12) << this->memory.getPagedIn() << " pages paged in" << std::endl
		<< std::setw(12) << this->memory.getPagedOut() << " pages paged out" << std::endl;

	return out.str();
}

// Tick loop: one pass of the loop is one CPU tick
void Scheduler::run() {
	while (this->running.load()) {
		// backing store text, written to the file after the lock is released
		std::string storeText;
		bool writeStore = false;
		{
			std::lock_guard<std::mutex> lk(this->mtx);

			// 1. sleeping processes whose wake-up tick has come go to the back of the ready queue
			std::vector<std::shared_ptr<Process>> stillSleeping;
			for (const std::shared_ptr<Process>& proc : this->sleeping) {
				if (proc->getWakeTick() <= this->tick) {
					this->readyQueue.push(proc);
				}
				else {
					stillSleeping.push_back(proc);
				}
			}
			this->sleeping = stillSleeping;

			// 2. while generating, make a new process every batch-process-freq ticks
			if (this->generating) {
				this->genCounter++;
				if (this->genCounter % this->config.batchProcessFreq == 0) {
					uint64_t memorySize = randomPowerOfTwo(this->config.minMemPerProc, this->config.maxMemPerProc);
					this->makeProcess(this->nextAutoName(), memorySize, std::vector<Instruction>(), true);
				}
			}

			// 3. every core runs one tick of its process (idle cores are counted too)
			for (std::size_t i = 0; i < this->cores.size(); i++) {
				std::shared_ptr<Process> proc = this->cores[i];
				if (!proc) {
					this->idleTicks++;
					continue;
				}
				this->activeTicks++;

				TickResult result = proc->runTick(static_cast<int>(i), this->config.delayPerExec, this->tick, this->memory);
				// round robin: the process gives up the core when its time slice is used up
				bool timeUp = this->config.scheduler == "rr" && proc->getQuantumUsed() >= this->config.quantumCycles;

				if (result == FINISHED || result == TERMINATED) {
					// the process is done: its frames are freed and nothing is written out
					this->memory.freeProcess(*proc);
					this->finished.push_back(proc);
				}
				else if (result == SLEEPING) {
					this->sleeping.push_back(proc);
				}
				else if (timeUp) {
					this->readyQueue.push(proc);
				}
				else {
					// still running, keeps the core
					continue;
				}

				// the process left the core
				proc->leaveCore();
				this->cores[i] = nullptr;
			}

			// 4. every idle core (lowest id first) takes the next process in the ready queue.
			// Demand-paged jobs need at least one frame each; full-memory batch jobs run alone.
			std::size_t availableFrames = this->memory.getNumFrames();
			for (const std::shared_ptr<Process>& proc : this->cores) {
				if (proc) availableFrames -= proc->needsExclusiveMemory() ? proc->getNumPages() : 1;
			}
			for (std::size_t i = 0; i < this->cores.size() && !this->readyQueue.empty(); i++) {
				if (this->cores[i]) continue;
				std::shared_ptr<Process> proc = this->readyQueue.front();
				std::size_t needed = proc->needsExclusiveMemory() ? proc->getNumPages() : 1;
				if (needed > availableFrames) break;
				this->readyQueue.pop();
				proc->enterCore(static_cast<int>(i));
				if (proc->needsExclusiveMemory()) this->memory.loadProcess(*proc);
				this->cores[i] = proc;
				availableFrames -= needed;
			}

			// 5. backing store changed: take its text now and write it below
			if (this->memory.takeStoreChanged()) {
				storeText = this->memory.backingStoreText();
				writeStore = true;
			}

			// 6. next tick
			this->tick++;
		}

		// write the backing store file without holding the lock. If it can not be opened, skip it
		if (writeStore) {
			std::ofstream out("csopesy-backing-store.txt", std::ios::trunc);
			if (out) {
				out << storeText;
			}
		}

		// one CPU tick lasts tickMs milliseconds (10 ms)
		std::this_thread::sleep_for(std::chrono::milliseconds(tickMs));
	}
}

// create a process with the next id and put it in the ready queue.
// no instructions means random instructions (minIns / maxIns lines)
std::shared_ptr<Process> Scheduler::makeProcess(const std::string& name, uint64_t memorySize, const std::vector<Instruction>& instructions, bool batch) {
	int id = static_cast<int>(this->all.size()) + 1;
	// pages needed to hold the memory size (rounded up)
	std::size_t numPages = static_cast<std::size_t>((memorySize + this->memory.getFrameSize() - 1) / this->memory.getFrameSize());

	std::shared_ptr<Process> proc;
	if (instructions.empty()) {
		const bool exclusive = batch && numPages == this->memory.getNumFrames();
		proc = std::make_shared<Process>(name, id, this->config.minIns, this->config.maxIns, memorySize, numPages, exclusive);
	}
	else {
		proc = std::make_shared<Process>(name, id, instructions, memorySize, numPages);
	}
	this->all.push_back(proc);
	// A batch job larger than RAM cannot be admitted; named processes still use virtual memory.
	if (!batch || numPages <= this->memory.getNumFrames()) this->readyQueue.push(proc);
	return proc;
}

// newest process with this name (nullptr if there is none)
std::shared_ptr<Process> Scheduler::findProcess(const std::string& name) {
	std::shared_ptr<Process> found;
	for (const std::shared_ptr<Process>& proc : this->all) {
		if (proc->getName() == name) {
			found = proc;
		}
	}
	return found;
}

// next generated name (p01, p02, ... p100, ...), skipping names that are already in use
std::string Scheduler::nextAutoName() {
	while (true) {
		std::string number = std::to_string(this->nextNameNumber);
		this->nextNameNumber++;
		if (number.size() < 2) {
			number = "0" + number;
		}
		std::string name = "p" + number;
		if (!this->findProcess(name)) {
			return name;
		}
	}
}

// text for screen -ls and report-util
std::string Scheduler::report() {
	std::ostringstream out;
	std::string line(38, '-');
	std::lock_guard<std::mutex> lk(this->mtx);

	// cores in use and the utilization
	std::size_t used = 0;
	for (const std::shared_ptr<Process>& proc : this->cores) {
		if (proc) used++;
	}
	std::size_t total = this->cores.size();
	out << "CPU utilization: " << (used * 100 / total) << "%" << std::endl
		<< "Cores used: " << used << std::endl
		<< "Cores available: " << (total - used) << std::endl
		<< std::endl << line << std::endl;

	// running processes, ordered by core id
	out << std::left << "Running processes:" << std::endl;
	for (const std::shared_ptr<Process>& proc : this->cores) {
		if (!proc) continue;
		out << std::setw(12) << proc->getName()
			<< "(" << proc->getCreated() << ")   "
			<< std::setw(11) << ("Core: " + std::to_string(proc->getCore()))
			<< proc->getExecutedLines() << " / " << proc->getTotalLines() << std::endl;
	}

	// finished processes, in completion order (terminated ones are marked)
	out << std::endl << "Finished processes:" << std::endl;
	for (const std::shared_ptr<Process>& proc : this->finished) {
		out << std::setw(12) << proc->getName()
			<< "(" << proc->getCreated() << ")   "
			<< std::setw(11) << (proc->isViolated() ? "Terminated" : "Finished")
			<< proc->getExecutedLines() << " / " << proc->getTotalLines() << std::endl;
	}
	out << line << std::endl;

	return out.str();
}
