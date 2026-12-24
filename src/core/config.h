// SPDX-License-Identifier: GPL-3.0-or-later
// Settings: defaults, the configuration file (key=value lines) and command-line overrides
#ifndef CORE_CONFIG_H
#define CORE_CONFIG_H

#include <map>
#include <string>

namespace Core {

class Config {
public:
	void registerDefault(const std::string &key, const std::string &value);
	/** (Without it a string literal would pick the bool overload) */
	void registerDefault(const std::string &key, const char *value) { registerDefault(key, std::string(value)); }
	void registerDefault(const std::string &key, bool value) { registerDefault(key, std::string(value ? "true" : "false")); }
	void registerDefault(const std::string &key, int value) { registerDefault(key, std::to_string(value)); }

	/** Set in the file or on the command line (defaults do not count) */
	bool hasKey(const std::string &key) const;
	std::string get(const std::string &key) const;
	int getInt(const std::string &key) const;
	bool getBool(const std::string &key) const;

	/** Stored in the file by save(); from here on it counts instead of an override of the same key */
	void set(const std::string &key, const std::string &value);
	void setBool(const std::string &key, bool value) { set(key, value ? "true" : "false"); }
	void setInt(const std::string &key, int value) { set(key, std::to_string(value)); }
	/** For this run only (command line) and until set() changes it, not saved */
	void setOverride(const std::string &key, const std::string &value);

	/** Reads @p path (missing is not an error) and remembers it for save() */
	bool load(const std::string &path);
	bool save() const;
	/** Saving off: runs with a throwaway configuration (automation) */
	void setReadOnly(bool readOnly) { _readOnly = readOnly; }

private:
	std::map<std::string, std::string> _defaults, _file, _overrides;
	std::string _path;
	bool _readOnly = false;
};

Config &config();

} // namespace Core

#endif
