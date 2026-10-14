// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_FUNC_H
#define COMPAT_COMMON_FUNC_H

namespace Common {

template<class Res>
struct Functor0 {
	virtual ~Functor0() {}
	virtual Res operator()() const = 0;
};

template<class Res, class T>
class Functor0Mem : public Functor0<Res> {
public:
	typedef Res (T::*FuncType)();
	Functor0Mem(T *t, FuncType func) : _t(t), _func(func) {}
	Res operator()() const override { return (_t->*_func)(); }

private:
	T *_t;
	FuncType _func;
};

template<class Arg, class Res>
struct Functor1 {
	virtual ~Functor1() {}
	virtual Res operator()(Arg) const = 0;
};

template<class Arg, class Res, class T>
class Functor1Mem : public Functor1<Arg, Res> {
public:
	typedef Res (T::*FuncType)(Arg);
	Functor1Mem(T *t, FuncType func) : _t(t), _func(func) {}
	Res operator()(Arg v) const override { return (_t->*_func)(v); }

private:
	T *_t;
	FuncType _func;
};

} // namespace Common

#endif
