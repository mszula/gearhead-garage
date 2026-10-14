// SPDX-License-Identifier: GPL-3.0-or-later
// Transitional compatibility layer (see common/scummsys.h)
#ifndef COMPAT_COMMON_RECT_H
#define COMPAT_COMMON_RECT_H

#include "common/scummsys.h"

namespace Common {

struct Point {
	int16 x = 0, y = 0;

	Point() {}
	Point(int16 x1, int16 y1) : x(x1), y(y1) {}
	bool operator==(const Point &p) const { return x == p.x && y == p.y; }
	bool operator!=(const Point &p) const { return !(*this == p); }
	Point operator+(const Point &d) const { return Point(x + d.x, y + d.y); }
	Point operator-(const Point &d) const { return Point(x - d.x, y - d.y); }
	Point &operator+=(const Point &d) { x += d.x; y += d.y; return *this; }
	Point &operator-=(const Point &d) { x -= d.x; y -= d.y; return *this; }
	uint sqrDist(const Point &p) const {
		const int dx = x - p.x, dy = y - p.y;
		return (uint)(dx * dx + dy * dy);
	}
};

/** A rectangle; the bottom and right edges are exclusive */
struct Rect {
	int16 top = 0, left = 0, bottom = 0, right = 0;

	Rect() {}
	Rect(int16 w, int16 h) : top(0), left(0), bottom(h), right(w) {}
	Rect(int16 x1, int16 y1, int16 x2, int16 y2) : top(y1), left(x1), bottom(y2), right(x2) {}
	Rect(const Point &topLeft, const Point &bottomRight)
		: top(topLeft.y), left(topLeft.x), bottom(bottomRight.y), right(bottomRight.x) {}
	Rect(const Point &topLeft, int16 w, int16 h)
		: top(topLeft.y), left(topLeft.x), bottom(topLeft.y + h), right(topLeft.x + w) {}

	int16 width() const { return right - left; }
	int16 height() const { return bottom - top; }
	void setWidth(int16 w) { right = left + w; }
	void setHeight(int16 h) { bottom = top + h; }
	Point origin() const { return Point(left, top); }

	bool contains(int16 x, int16 y) const { return left <= x && x < right && top <= y && y < bottom; }
	bool contains(const Point &p) const { return contains(p.x, p.y); }
	bool contains(const Rect &r) const {
		return left <= r.left && r.right <= right && top <= r.top && r.bottom <= bottom;
	}
	bool operator==(const Rect &r) const {
		return top == r.top && left == r.left && bottom == r.bottom && right == r.right;
	}
	bool operator!=(const Rect &r) const { return !(*this == r); }
	bool equals(const Rect &r) const { return *this == r; }
	bool intersects(const Rect &r) const {
		return left < r.right && r.left < right && top < r.bottom && r.top < bottom;
	}
	Rect findIntersectingRect(const Rect &r) const {
		if (!intersects(r))
			return Rect();
		return Rect(MAX(r.left, left), MAX(r.top, top), MIN(r.right, right), MIN(r.bottom, bottom));
	}
	/** Shrinks the rect to its part inside @p r */
	void clip(const Rect &r) {
		if (top < r.top)
			top = r.top;
		else if (top > r.bottom)
			top = r.bottom;
		if (left < r.left)
			left = r.left;
		else if (left > r.right)
			left = r.right;
		if (bottom > r.bottom)
			bottom = r.bottom;
		else if (bottom < r.top)
			bottom = r.top;
		if (right > r.right)
			right = r.right;
		else if (right < r.left)
			right = r.left;
	}
	void clip(int16 maxw, int16 maxh) { clip(Rect(0, 0, maxw, maxh)); }
	/** Grows the rect to contain @p r */
	void extend(const Rect &r) {
		left = MIN(left, r.left);
		right = MAX(right, r.right);
		top = MIN(top, r.top);
		bottom = MAX(bottom, r.bottom);
	}
	void grow(int16 offset) {
		top -= offset;
		left -= offset;
		bottom += offset;
		right += offset;
	}
	bool isEmpty() const { return left >= right || top >= bottom; }
	bool isValidRect() const { return left <= right && top <= bottom; }
	void translate(int16 dx, int16 dy) {
		left += dx;
		right += dx;
		top += dy;
		bottom += dy;
	}
	void moveTo(int16 x, int16 y) {
		bottom += y - top;
		right += x - left;
		top = y;
		left = x;
	}
	void moveTo(const Point &p) { moveTo(p.x, p.y); }
};

} // namespace Common

#endif
