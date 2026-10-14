// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_ARRAY_H
#define COMPAT_COMMON_ARRAY_H

#include <initializer_list>
#include <type_traits>
#include <utility>
#include <vector>

#include "common/scummsys.h"

namespace Common {

namespace ArrayDetail {
/** Array<bool> must hand out bool references and pointers, which std::vector<bool> cannot */
struct BoolSlot {
	bool b;
	BoolSlot() : b(false) {}
	BoolSlot(bool x) : b(x) {}
	bool operator==(const BoolSlot &o) const { return b == o.b; }
	bool operator!=(const BoolSlot &o) const { return b != o.b; }
};
static_assert(sizeof(BoolSlot) == sizeof(bool), "BoolSlot must have the layout of bool");
} // namespace ArrayDetail

/** std::vector with the interface of ScummVM's Common::Array (uint sizes, remove_at, insert_at) */
template<class T>
class Array {
	typedef typename std::conditional<std::is_same<T, bool>::value, ArrayDetail::BoolSlot, T>::type Elem;

public:
	typedef T *iterator;
	typedef const T *const_iterator;
	typedef uint size_type;
	typedef T value_type;

	Array() {}
	explicit Array(size_type count) : _v(count) {}
	Array(size_type count, const T &value) : _v(count, value) {}
	Array(std::initializer_list<T> list) : _v(list.begin(), list.end()) {}
	template<class It>
	Array(It first, It last) : _v(first, last) {}

	size_type size() const { return (size_type)_v.size(); }
	bool empty() const { return _v.empty(); }
	void clear() { _v.clear(); }
	void reserve(size_type n) { _v.reserve(n); }
	void resize(size_type n) { _v.resize(n); }
	void resize(size_type n, const T &value) { _v.resize(n, value); }

	T &operator[](size_type i) { return data()[i]; }
	const T &operator[](size_type i) const { return data()[i]; }
	T &front() { return data()[0]; }
	const T &front() const { return data()[0]; }
	T &back() { return data()[_v.size() - 1]; }
	const T &back() const { return data()[_v.size() - 1]; }
	T *data() { return reinterpret_cast<T *>(_v.data()); }
	const T *data() const { return reinterpret_cast<const T *>(_v.data()); }

	iterator begin() { return data(); }
	iterator end() { return data() + _v.size(); }
	const_iterator begin() const { return data(); }
	const_iterator end() const { return data() + _v.size(); }

	void push_back(const T &x) { _v.push_back(x); }
	void push_back(T &&x) { _v.push_back(std::move(x)); }
	void push_back(const Array<T> &a) { _v.insert(_v.end(), a._v.begin(), a._v.end()); }
	template<class... Args>
	void emplace_back(Args &&...args) { _v.emplace_back(std::forward<Args>(args)...); }
	void pop_back() { _v.pop_back(); }
	void insert_at(size_type i, const T &x) { _v.insert(_v.begin() + i, x); }
	T remove_at(size_type i) {
		T x = std::move(data()[i]);
		_v.erase(_v.begin() + i);
		return x;
	}
	iterator erase(iterator pos) {
		const size_t i = pos - begin();
		_v.erase(_v.begin() + i);
		return begin() + i;
	}
	iterator insert(iterator pos, const T &x) {
		const size_t i = pos - begin();
		_v.insert(_v.begin() + i, x);
		return begin() + i;
	}
	void swap(Array &a) { _v.swap(a._v); }

	bool operator==(const Array &a) const { return _v == a._v; }
	bool operator!=(const Array &a) const { return _v != a._v; }

private:
	std::vector<Elem> _v;
};

} // namespace Common

#endif
