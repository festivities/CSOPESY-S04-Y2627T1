// CSOPESY S04-Y2627T1 - GROUP 6
// This file contains the 'main' function. This holds the main loop
// for the CLI, which maps input to appropriate commands for the OperatingSystem
// and Marquee classes.
//

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "Marquee.h"
#include "OperatingSystem.h"

// memory size argument: a power of 2 between 64 and 65536. Returns 0 if it is not valid
static uint64_t parseMemory(const std::string& text) {
	try {
		std::size_t parsed = 0;
		long long size = std::stoll(text, &parsed);
		if (parsed != text.size() || !isValidMemorySize(size)) return 0;
		return static_cast<uint64_t>(size);
	}
	catch (const std::logic_error&) {
		// not a number
		return 0;
	}
}

// screen -ls, screen -s <name> <memory>, screen -c <name> [<memory>] "<instructions>" and screen -r <name>
static void handleScreen(OperatingSystem& os, const std::string& command) {
	const std::string usage = "Usage: screen -s <name> <memory> | screen -c <name> [<memory>] \"<instructions>\" | screen -r <name> | screen -ls";

	std::istringstream args(command.substr(6));
	std::string flag;
	args >> flag;
	std::string name;
	std::string extra;

	if (flag == "-ls") {
		// no more arguments
		if (args >> extra) {
			std::cout << usage << std::endl;
		}
		else {
			os.screenList();
		}
	}
	else if (flag == "-s") {
		// exactly a name and a memory size
		std::string memoryText;
		if (!(args >> name >> memoryText) || (args >> extra)) {
			std::cout << usage << std::endl;
			return;
		}
		uint64_t memory = parseMemory(memoryText);
		if (memory == 0) {
			std::cout << "invalid memory allocation" << std::endl;
			return;
		}
		os.screenCreate(name, memory);
	}
	else if (flag == "-r") {
		// exactly one name
		if (!(args >> name) || (args >> extra)) {
			std::cout << usage << std::endl;
			return;
		}
		os.screenAttach(name);
	}
	else if (flag == "-c") {
		// name, then an optional memory token, then the instructions in double quotes
		if (!(args >> name)) {
			std::cout << usage << std::endl;
			return;
		}
		std::string rest;
		std::getline(args, rest);
		rest = trim(rest);

		std::string memoryText;
		if (!rest.empty() && rest[0] != '"') {
			// the memory token ends at the first space
			std::size_t space = rest.find_first_of(" \t");
			memoryText = rest.substr(0, space);
			rest = space == std::string::npos ? std::string() : trim(rest.substr(space));
		}

		// the instructions must start and end with a double quote
		if (rest.size() < 2 || rest.front() != '"' || rest.back() != '"') {
			std::cout << "invalid command" << std::endl;
			return;
		}

		// no memory given: the largest size
		uint64_t memory = 65536;
		if (!memoryText.empty()) {
			memory = parseMemory(memoryText);
			if (memory == 0) {
				std::cout << "invalid memory allocation" << std::endl;
				return;
			}
		}

		// text between the outer quotes, with \" turned into "
		std::string inner = rest.substr(1, rest.size() - 2);
		std::string text;
		for (std::size_t i = 0; i < inner.size(); i++) {
			if (inner[i] == '\\' && i + 1 < inner.size() && inner[i + 1] == '"') {
				text += '"';
				i++;
			}
			else {
				text += inner[i];
			}
		}

		std::vector<Instruction> instructions;
		if (!parseInstructions(text, instructions)) {
			std::cout << "invalid command" << std::endl;
			return;
		}
		os.screenCreateProgram(name, memory, instructions);
	}
	else {
		std::cout << usage << std::endl;
	}
}

int main() {
    OperatingSystem os;
    os.printMainMenu();

	// command input loop
    while (true) {
		std::string command;

		// prompt user input (lock console while doing so)
		{
			std::lock_guard<std::mutex> lk(Marquee::ConsoleMutex());
			std::cout << "root:\\> ";
		}
		// exit the program if input fails or reaches end of input
		if (!std::getline(std::cin, command)) {
			return 0;
		}

		command = trim(command); // trim whitespace

		// before initialize only "initialize" and "exit" are recognized
		if (command != "exit" && command != "initialize" && !os.isInitialized()) {
			std::cout << "Please run \"initialize\" first." << std::endl;
			continue;
		}

		if (command == "exit") {
			// immediately exit (destructors stop the marquee and scheduler threads)
			return 0;
		} else if (command == "clear") {
			//  clear the console
			os.clearScreen();
		}
		else if (command == "initialize") {
			// read config.txt and start the operating system
			os.initialize();
		} else if (command == "screen" || command.starts_with("screen ")) {
			// screen -ls, -s, -c or -r
			handleScreen(os, command);
		} else if (command == "scheduler-start" || command == "scheduler-test") {
			// start generating processes
			os.schedulerStart();
		} else if (command == "scheduler-stop") {
			// stop generating processes
			os.schedulerStop();
		} else if (command == "report-util") {
			// report utilization
			os.reportUtil();
		}
		else if (command == "process-smi") {
			// cpu and memory usage
			os.processSmi();
		}
		else if (command == "vmstat") {
			// memory and cpu tick statistics
			os.vmstat();
		}
		else if (command == "help") {
			// display available commands
			os.printCommands();
		}
		else if (command == "start_marquee") {
			// start marquee animation
			os.startMarquee();
		}
		else if (command == "stop_marquee") {
			// stop marquee animation
			os.stopMarquee();
		}
		else if (command == "set_text" || command.starts_with("set_text ")) {
			// set marquee text

			// extract text and trim whitespace
			std::string t = command.substr(std::string("set_text").size());
			t = trim(t);

			// check if no text provided
			if (t.empty()) {
				std::cout << "Usage: set_text <text>" << std::endl;
				continue;
			}

			// set if valid
			os.setMarqueeText(std::string(t));
		}
		else if (command == "set_speed" || command.starts_with("set_speed ")) {
			// set marquee speed

			std::string sp = trim(command.substr(std::string("set_speed").size()));

			// check if speed is empty
			if (sp.empty()) {
				std::cout << "Usage: set_speed <speed>" << std::endl;
				continue;
			}

			// convert speed to integer and set it
			try {
				std::size_t parsed = 0;
				long long speedValue = std::stoll(sp, &parsed);
				if (parsed != sp.size()
					|| speedValue <= 0
					|| speedValue > std::numeric_limits<int>::max()) {
					throw std::invalid_argument("invalid marquee speed");
				}
				int speed = static_cast<int>(speedValue);
				os.setMarqueeSpeed(speed);
			}
			catch (const std::invalid_argument&) {
				// not convertable to integer
				std::cout << "Provided speed is not a valid integer." << std::endl;
			}
			catch (const std::out_of_range&) {
				std::cout << "Provided speed is not a valid integer." << std::endl;
			}
		}
		else {
			// unrecognized command
			std::cout << "Command \"" << command << "\" not recognized." << std::endl;
		}
	}

	return 0;
}
