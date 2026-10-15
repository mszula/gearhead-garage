// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_CONSOLE_H
#define GEARHEAD_CONSOLE_H

#include <map>
#include <string>

#include "game/base.h"

namespace Gearhead {

/**
 * The developer console: the mechanic's state, a few cheats and the dumps of
 * the screens. Commands come from the terminal (--console) or the automation
 * script; the output goes to stdout.
 */
class Console {
public:
	Console();

	/** Runs one command line; false when the command is unknown */
	bool runLine(const std::string &line);

	/** The output of a command */
	void print(const char *format, ...) GHG_PRINTF(2, 3);

	/** The names of the commands, for "help" */
	std::string commandList() const;

	/** Reads command lines from stdin (in a thread) */
	void startTerminal();
	/** Runs the lines typed since the last call (main loop) */
	void pollTerminal();

private:
	typedef bool (Console::*Command)(int argc, const char **argv);
	void registerCmd(const char *name, Command cmd) { _commands[name] = cmd; }

	bool cmdHelp(int argc, const char **argv);
	bool cmdCash(int argc, const char **argv);
	bool cmdSkill(int argc, const char **argv);
	bool cmdJobs(int argc, const char **argv);
	bool cmdJob(int argc, const char **argv);
	bool cmdCompleteJob(int argc, const char **argv);
	bool cmdGiveCar(int argc, const char **argv);
	bool cmdBuyPart(int argc, const char **argv);
	bool cmdMechanics(int argc, const char **argv);
	bool cmdDump(int argc, const char **argv);
	bool cmdPerf(int argc, const char **argv);
	bool cmdVersion(int argc, const char **argv);
	bool cmdGenJob(int argc, const char **argv);

	std::map<std::string, Command> _commands;
};

/** A line of a dump, to the log */
void dumpLine(const char *format, ...) GHG_PRINTF(1, 2);

} // End of namespace Gearhead

#endif // GEARHEAD_CONSOLE_H
