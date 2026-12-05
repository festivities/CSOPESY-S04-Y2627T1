// CSOPESY S04-Y2627T1 - GROUP 6
// This file contains the implementation of the MemoryManager class: the physical frames,
// demand paging (page faults, page-out and page-in) and the backing store text.
//

#include "MemoryManager.h"
#include "Process.h"
#include <iomanip>
#include <sstream>

// MemoryManager implementation
MemoryManager::MemoryManager() {
	this->totalMemory = 0;
	this->frameSize = 0;
	this->loadCounter = 0;
	this->storeChanged = false;
	this->pagedIn = 0;
	this->pagedOut = 0;
}

// allocate the physical memory: all frames free and an empty backing store
void MemoryManager::init(uint64_t totalMemory, uint64_t frameSize) {
	this->totalMemory = totalMemory;
	this->frameSize = frameSize;
	this->physical.assign(totalMemory, 0);
	this->frames.assign(totalMemory / frameSize, Frame{nullptr, 0, 0});
	this->loadCounter = 0;
	this->backingStore.clear();
	// the first tick writes the empty backing store file
	this->storeChanged = true;
	this->pagedIn = 0;
	this->pagedOut = 0;
}

// read one byte of proc at a virtual address (page fault first if the page is not in memory)
uint8_t MemoryManager::readByte(Process& proc, uint32_t address) {
	std::size_t frame = this->loadPage(proc, address / this->frameSize);
	return this->physical[frame * this->frameSize + address % this->frameSize];
}

// write one byte of proc at a virtual address (page fault first if the page is not in memory)
void MemoryManager::writeByte(Process& proc, uint32_t address, uint8_t value) {
	std::size_t frame = this->loadPage(proc, address / this->frameSize);
	this->physical[frame * this->frameSize + address % this->frameSize] = value;
}

// Admit a batch process that needs all of physical memory for its time slice.
void MemoryManager::loadProcess(Process& proc) {
	for (std::size_t page = 0; page < proc.getNumPages(); page++) {
		this->loadPage(proc, page);
	}
}

// the process is gone: its frames become free (nothing is written out) and its pages are dropped
void MemoryManager::freeProcess(Process& proc) {
	// free every frame that holds a page of proc
	for (std::size_t i = 0; i < this->frames.size(); i++) {
		if (this->frames[i].owner == &proc) {
			proc.setFrame(this->frames[i].page, -1);
			this->frames[i].owner = nullptr;
		}
	}

	// drop the pages of proc from the backing store
	std::map<std::pair<int, std::size_t>, StoredPage>::iterator it = this->backingStore.begin();
	while (it != this->backingStore.end()) {
		if (it->first.first == proc.getId()) {
			it = this->backingStore.erase(it);
			this->storeChanged = true;
		}
		else {
			++it;
		}
	}
}

uint64_t MemoryManager::getTotalMemory() const {
	return this->totalMemory;
}

uint64_t MemoryManager::getFrameSize() const {
	return this->frameSize;
}

std::size_t MemoryManager::getNumFrames() const {
	return this->frames.size();
}

// frames that have a page in them
std::size_t MemoryManager::getUsedFrames() const {
	std::size_t used = 0;
	for (const Frame& frame : this->frames) {
		if (frame.owner) used++;
	}
	return used;
}

// Resident pages of runnable processes stay active across round-robin time slices.
std::size_t MemoryManager::getActiveFrames(uint64_t tick) const {
	std::size_t active = 0;
	for (const Frame& frame : this->frames) {
		if (frame.owner && frame.owner->getWakeTick() <= tick) active++;
	}
	return active;
}

uint64_t MemoryManager::getPagedIn() const {
	return this->pagedIn;
}

uint64_t MemoryManager::getPagedOut() const {
	return this->pagedOut;
}

bool MemoryManager::takeStoreChanged() {
	bool changed = this->storeChanged;
	this->storeChanged = false;
	return changed;
}

// text for csopesy-backing-store.txt: one line per stored page
std::string MemoryManager::backingStoreText() const {
	std::ostringstream out;
	out << "CSOPESY backing store" << std::endl
		<< "frame size: " << this->frameSize << " bytes, pages stored: " << this->backingStore.size() << std::endl;

	std::map<std::pair<int, std::size_t>, StoredPage>::const_iterator it;
	for (it = this->backingStore.begin(); it != this->backingStore.end(); ++it) {
		out << it->second.processName << " (pid " << it->first.first << ") page " << it->first.second << ": "
			<< (it->second.data.empty() ? "(all zero)" : it->second.data) << std::endl;
	}
	return out.str();
}

// frame that holds a page of proc. A page fault picks a frame, pages out its old page and pages in this one
std::size_t MemoryManager::loadPage(Process& proc, std::size_t page) {
	// hit: the page is already in a frame
	int hit = proc.getFrame(page);
	if (hit >= 0) return static_cast<std::size_t>(hit);

	// page fault
	std::size_t frame = this->pickFrame(proc);
	if (this->frames[frame].owner) this->pageOut(frame);
	this->pageIn(proc, page, frame);
	return frame;
}

// replacement policy, in this order:
// 1. lowest-index free frame
// 2. oldest frame whose owner is not on a core
// 3. oldest frame of proc itself or of a process with 2 or more frames (never the last frame of another process)
// 4. oldest frame overall (should never happen)
std::size_t MemoryManager::pickFrame(Process& proc) {
	// 1. free frame
	for (std::size_t i = 0; i < this->frames.size(); i++) {
		if (!this->frames[i].owner) return i;
	}

	// 2. oldest frame whose owner is not on a core (frames.size() means none found yet)
	std::size_t best = this->frames.size();
	for (std::size_t i = 0; i < this->frames.size(); i++) {
		if (this->frames[i].owner->getCore() >= 0) continue;
		if (best == this->frames.size() || this->frames[i].loadOrder < this->frames[best].loadOrder) best = i;
	}
	if (best < this->frames.size()) return best;

	// 3. oldest frame of proc or of a process that has at least 2 frames
	for (std::size_t i = 0; i < this->frames.size(); i++) {
		Process* owner = this->frames[i].owner;
		if (owner != &proc && owner->getResidentPages() < 2) continue;
		if (best == this->frames.size() || this->frames[i].loadOrder < this->frames[best].loadOrder) best = i;
	}
	if (best < this->frames.size()) return best;

	// 4. oldest frame overall
	for (std::size_t i = 0; i < this->frames.size(); i++) {
		if (best == this->frames.size() || this->frames[i].loadOrder < this->frames[best].loadOrder) best = i;
	}
	return best;
}

// save the page in a frame to the backing store and free the frame
void MemoryManager::pageOut(std::size_t frame) {
	Process* owner = this->frames[frame].owner;
	std::size_t page = this->frames[frame].page;
	std::size_t base = frame * this->frameSize;

	// every non-zero word becomes a token 0x<virtual address>=<value>, separated by spaces
	std::string data;
	for (std::size_t off = 0; off < this->frameSize; off += 2) {
		uint16_t word = static_cast<uint16_t>(this->physical[base + off] | (this->physical[base + off + 1] << 8));
		if (word == 0) continue;
		uint64_t address = page * this->frameSize + off;
		std::ostringstream token;
		token << "0x" << std::uppercase << std::hex << address << std::dec << "=" << word;
		if (!data.empty()) data += " ";
		data += token.str();
	}

	// the page leaves memory and goes to the backing store
	this->backingStore[std::make_pair(owner->getId(), page)] = StoredPage{owner->getName(), data};
	owner->setFrame(page, -1);
	this->frames[frame].owner = nullptr;
	this->pagedOut++;
	this->storeChanged = true;
}

// bring a page of proc into a frame. The frame starts at zero, then the saved words are put back
void MemoryManager::pageIn(Process& proc, std::size_t page, std::size_t frame) {
	std::size_t base = frame * this->frameSize;
	for (std::size_t i = 0; i < this->frameSize; i++) {
		this->physical[base + i] = 0;
	}

	// the page was paged out before: restore its words and drop it from the backing store
	std::map<std::pair<int, std::size_t>, StoredPage>::iterator saved = this->backingStore.find(std::make_pair(proc.getId(), page));
	if (saved != this->backingStore.end()) {
		// token is 0x<virtual address>=<value>
		// https://en.cppreference.com/w/cpp/string/basic_string/stoul
		std::istringstream in(saved->second.data);
		std::string token;
		while (in >> token) {
			std::size_t eq = token.find('=');
			uint64_t address = std::stoull(token.substr(0, eq), nullptr, 16);
			uint16_t word = static_cast<uint16_t>(std::stoul(token.substr(eq + 1)));
			std::size_t offset = static_cast<std::size_t>(address - page * this->frameSize);
			this->physical[base + offset] = static_cast<uint8_t>(word & 0xFF);
			this->physical[base + offset + 1] = static_cast<uint8_t>(word >> 8);
		}
		this->backingStore.erase(saved);
		this->storeChanged = true;
	}

	// the frame now holds this page
	this->frames[frame] = Frame{&proc, page, ++this->loadCounter};
	proc.setFrame(page, static_cast<int>(frame));
	this->pagedIn++;
}
