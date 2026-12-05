// CSOPESY S04-Y2627T1 - GROUP 6
// This header file contains the declarations of the Frame and StoredPage structs and the
// MemoryManager class (physical frames, demand paging and the backing store).
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

class Process;

// one physical frame. owner is nullptr when the frame is free
struct Frame {
	Process* owner;
	// page of the owner that is in this frame
	std::size_t page;
	// value of the load counter when the page was brought in (smaller = older)
	uint64_t loadOrder;
};

// a page that was paged out: the owner name and its non-zero words as text
struct StoredPage {
	std::string processName;
	std::string data;
};

// physical memory with demand paging. It is not thread safe on its own:
// the scheduler mutex must be held for every call
class MemoryManager {
private:
	uint64_t totalMemory;
	uint64_t frameSize;
	// the bytes of physical memory
	std::vector<uint8_t> physical;
	std::vector<Frame> frames;
	uint64_t loadCounter;
	// pages that are not in memory, key = (process id, page number)
	// https://en.cppreference.com/w/cpp/container/map
	std::map<std::pair<int, std::size_t>, StoredPage> backingStore;
	// true when the backing store changed since the last time it was written to the file
	bool storeChanged;
	uint64_t pagedIn;
	uint64_t pagedOut;

	// frame that holds a page of proc (a page fault brings the page in)
	std::size_t loadPage(Process& proc, std::size_t page);
	// frame to use for a page fault of proc
	std::size_t pickFrame(Process& proc);
	// save the page in a frame to the backing store and free the frame
	void pageOut(std::size_t frame);
	// bring a page of proc into a frame
	void pageIn(Process& proc, std::size_t page, std::size_t frame);

public:
	// constructor
	MemoryManager();

	// allocate the physical memory (all frames free, empty backing store)
	void init(uint64_t totalMemory, uint64_t frameSize);

	// read and write one byte of the process virtual memory
	uint8_t readByte(Process& proc, uint32_t address);
	void writeByte(Process& proc, uint32_t address, uint8_t value);

	void loadProcess(Process& proc);
	// the process finished: free its frames and drop its pages from the backing store
	void freeProcess(Process& proc);

	// getters
	uint64_t getTotalMemory() const;
	uint64_t getFrameSize() const;
	std::size_t getNumFrames() const;
	std::size_t getUsedFrames() const;
	std::size_t getActiveFrames(uint64_t tick) const;
	uint64_t getPagedIn() const;
	uint64_t getPagedOut() const;

	// returns the store changed flag and clears it
	bool takeStoreChanged();
	// text for the backing store file
	std::string backingStoreText() const;
};
