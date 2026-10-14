// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_HASHMAP_H
#define COMPAT_COMMON_HASHMAP_H

#include <functional>
#include <unordered_map>

#include "common/scummsys.h"
#include "common/str.h"

namespace Common {

template<class T>
struct Hash {
	size_t operator()(const T &x) const { return std::hash<T>()(x); }
};

template<>
struct Hash<String> {
	size_t operator()(const String &x) const { return std::hash<std::string>()(x.str()); }
};

template<class T>
struct EqualTo {
	bool operator()(const T &a, const T &b) const { return a == b; }
};

/**
 * std::unordered_map with the interface of ScummVM's Common::HashMap: the
 * iterators point to nodes with _key and _value. The iteration order is
 * unspecified (as in ScummVM); the engine never depends on it.
 */
template<class Key, class Val, class HashFunc = Hash<Key>, class EqualFunc = EqualTo<Key>>
class HashMap {
public:
	struct Node {
		Key _key;
		Val _value;
	};

private:
	struct KeyHash {
		size_t operator()(const Key &k) const { return (size_t)HashFunc()(k); }
	};
	struct KeyEq {
		bool operator()(const Key &a, const Key &b) const { return EqualFunc()(a, b); }
	};
	typedef std::unordered_map<Key, Node, KeyHash, KeyEq> Map;

public:
	class const_iterator;
	class iterator {
	public:
		iterator() {}
		explicit iterator(typename Map::iterator it) : _it(it) {}
		Node &operator*() const { return _it->second; }
		Node *operator->() const { return &_it->second; }
		iterator &operator++() { ++_it; return *this; }
		iterator operator++(int) { iterator r = *this; ++_it; return r; }
		bool operator==(const iterator &o) const { return _it == o._it; }
		bool operator!=(const iterator &o) const { return _it != o._it; }
	private:
		friend class HashMap;
		friend class const_iterator;
		typename Map::iterator _it;
	};
	class const_iterator {
	public:
		const_iterator() {}
		explicit const_iterator(typename Map::const_iterator it) : _it(it) {}
		const_iterator(const iterator &it) : _it(it._it) {}
		const Node &operator*() const { return _it->second; }
		const Node *operator->() const { return &_it->second; }
		const_iterator &operator++() { ++_it; return *this; }
		const_iterator operator++(int) { const_iterator r = *this; ++_it; return r; }
		bool operator==(const const_iterator &o) const { return _it == o._it; }
		bool operator!=(const const_iterator &o) const { return _it != o._it; }
	private:
		typename Map::const_iterator _it;
	};

	iterator begin() { return iterator(_map.begin()); }
	iterator end() { return iterator(_map.end()); }
	const_iterator begin() const { return const_iterator(_map.begin()); }
	const_iterator end() const { return const_iterator(_map.end()); }

	iterator find(const Key &k) { return iterator(_map.find(k)); }
	const_iterator find(const Key &k) const { return const_iterator(_map.find(k)); }
	bool contains(const Key &k) const { return _map.find(k) != _map.end(); }

	Val &operator[](const Key &k) {
		typename Map::iterator it = _map.find(k);
		if (it == _map.end())
			it = _map.emplace(k, Node{k, Val()}).first;
		return it->second._value;
	}
	const Val &operator[](const Key &k) const { return getVal(k); }
	const Val &getVal(const Key &k) const {
		static const Val kDefault = Val();
		typename Map::const_iterator it = _map.find(k);
		return it == _map.end() ? kDefault : it->second._value;
	}
	Val getValOrDefault(const Key &k, const Val &def = Val()) const {
		typename Map::const_iterator it = _map.find(k);
		return it == _map.end() ? def : it->second._value;
	}
	void setVal(const Key &k, const Val &v) { (*this)[k] = v; }

	void erase(const Key &k) { _map.erase(k); }
	void erase(iterator it) { _map.erase(it._it); }
	void clear() { _map.clear(); }
	uint size() const { return (uint)_map.size(); }
	bool empty() const { return _map.empty(); }

private:
	Map _map;
};

} // namespace Common

#endif
