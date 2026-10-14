// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "common/stream.h"
#include "core/config.h"
#include "platform/fs.h"

namespace Core {

Config &config() {
	static Config c;
	return c;
}

void Config::registerDefault(const std::string &key, const std::string &value) {
	_defaults[key] = value;
}

bool Config::hasKey(const std::string &key) const {
	return _overrides.count(key) || _file.count(key);
}

std::string Config::get(const std::string &key) const {
	std::map<std::string, std::string>::const_iterator it = _overrides.find(key);
	if (it != _overrides.end())
		return it->second;
	it = _file.find(key);
	if (it != _file.end())
		return it->second;
	it = _defaults.find(key);
	return it != _defaults.end() ? it->second : std::string();
}

int Config::getInt(const std::string &key) const {
	const std::string v = get(key);
	return v.empty() ? 0 : (int)std::strtol(v.c_str(), nullptr, 0);
}

bool Config::getBool(const std::string &key) const {
	const std::string v = get(key);
	return v == "true" || v == "yes" || v == "1" || v == "on";
}

void Config::set(const std::string &key, const std::string &value) {
	_file[key] = value;
}

void Config::setOverride(const std::string &key, const std::string &value) {
	_overrides[key] = value;
}

bool Config::load(const std::string &path) {
	_path = path;
	std::unique_ptr<Common::SeekableReadStream> s(Platform::openFile(path));
	if (!s)
		return false;
	while (!s->eos()) {
		Common::String line = s->readLine();
		line.trim();
		if (line.empty() || line.firstChar() == '#' || line.firstChar() == ';' || line.firstChar() == '[')
			continue;
		const size_t eq = line.findFirstOf('=');
		if (eq == Common::String::npos)
			continue;
		Common::String key = line.substr(0, eq), value = line.substr(eq + 1);
		key.trim();
		value.trim();
		_file[key.c_str()] = value.c_str();
	}
	return true;
}

bool Config::save() const {
	if (_readOnly || _path.empty())
		return true;
	std::unique_ptr<Common::WriteStream> w(Platform::createFile(_path));
	if (!w)
		return false;
	w->writeString("# Gearhead Garage settings\n");
	for (const auto &kv : _file)
		w->writeString(Common::String::format("%s=%s\n", kv.first.c_str(), kv.second.c_str()));
	w->finalize();
	return !w->err();
}

} // namespace Core
