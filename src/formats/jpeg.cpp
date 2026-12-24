// SPDX-License-Identifier: GPL-3.0-or-later
// Baseline / extended sequential JPEG decoder. Chroma upsampling ("fancy",
// triangle filter) and the YCbCr conversion follow libjpeg's defaults, which
// the original game was decoded with.
#include <cmath>
#include <cstring>

#include "formats/image.h"

namespace Formats {

namespace {

const int kZigzag[64] = {
	0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
	12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
	35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
	58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

struct HuffTable {
	bool defined = false;
	int mincode[17], maxcode[18], valptr[17];
	std::uint8_t values[256];
};

struct Component {
	int id = 0, h = 1, v = 1, tq = 0;
	int td = 0, ta = 0;
	int dcPred = 0;
	int bw = 0, bh = 0; ///< size in blocks (padded to whole MCUs)
	bool scanned = false;
	std::vector<std::uint8_t> plane;
};

class Decoder {
public:
	Decoder(const std::uint8_t *data, std::size_t size) : _d(data), _size(size) {}

	bool run(Image &out) {
		if (_size < 4 || _d[0] != 0xFF || _d[1] != 0xD8)
			return false;
		_pos = 2;
		bool frame = false;
		for (;;) {
			int marker = nextMarker();
			if (marker < 0)
				return false;
			if (marker == 0xD9)
				break;
			if (marker >= 0xD0 && marker <= 0xD7)
				continue;
			if (_pos + 2 > _size)
				return false;
			const std::size_t len = (std::size_t)(_d[_pos] << 8 | _d[_pos + 1]);
			if (len < 2 || _pos + len > _size)
				return false;
			const std::uint8_t *seg = _d + _pos + 2;
			const std::size_t segLen = len - 2;
			_pos += len;
			switch (marker) {
			case 0xC0:
			case 0xC1:
				if (frame || !readFrame(seg, segLen))
					return false;
				frame = true;
				break;
			case 0xC2: case 0xC3: case 0xC5: case 0xC6: case 0xC7:
			case 0xC9: case 0xCA: case 0xCB: case 0xCD: case 0xCE: case 0xCF:
				return false; // progressive, lossless or arithmetic coding
			case 0xC4:
				if (!readHuffman(seg, segLen))
					return false;
				break;
			case 0xDB:
				if (!readQuant(seg, segLen))
					return false;
				break;
			case 0xDD:
				if (segLen < 2)
					return false;
				_restart = seg[0] << 8 | seg[1];
				break;
			case 0xDA:
				if (!frame || !readScan(seg, segLen))
					return false;
				break;
			default:
				break; // APPn, COM
			}
		}
		if (!frame)
			return false;
		return output(out);
	}

private:
	int nextMarker() {
		while (_pos + 1 < _size) {
			if (_d[_pos] != 0xFF) {
				_pos++;
				continue;
			}
			while (_pos < _size && _d[_pos] == 0xFF)
				_pos++;
			if (_pos >= _size)
				return -1;
			const int m = _d[_pos++];
			if (m != 0)
				return m;
		}
		return -1;
	}

	bool readFrame(const std::uint8_t *s, std::size_t n) {
		if (n < 6 || s[0] != 8)
			return false;
		_h = s[1] << 8 | s[2];
		_w = s[3] << 8 | s[4];
		const int nc = s[5];
		if (_w <= 0 || _h <= 0 || _w > kMaxImageSize || _h > kMaxImageSize || (nc != 1 && nc != 3) || n < 6 + (std::size_t)nc * 3)
			return false;
		_comps.resize(nc);
		_hmax = _vmax = 1;
		for (int i = 0; i < nc; i++) {
			Component &c = _comps[i];
			c.id = s[6 + i * 3];
			c.h = s[7 + i * 3] >> 4;
			c.v = s[7 + i * 3] & 15;
			c.tq = s[8 + i * 3] & 3;
			if (c.h < 1 || c.h > 2 || c.v < 1 || c.v > 2)
				return false;
			_hmax = c.h > _hmax ? c.h : _hmax;
			_vmax = c.v > _vmax ? c.v : _vmax;
		}
		_mcuX = (_w + 8 * _hmax - 1) / (8 * _hmax);
		_mcuY = (_h + 8 * _vmax - 1) / (8 * _vmax);
		for (Component &c : _comps) {
			c.bw = _mcuX * c.h;
			c.bh = _mcuY * c.v;
			c.plane.assign((std::size_t)c.bw * 8 * c.bh * 8, 0);
		}
		return true;
	}

	bool readHuffman(const std::uint8_t *s, std::size_t n) {
		std::size_t p = 0;
		while (p + 17 <= n) {
			const int tc = s[p] >> 4, th = s[p] & 15;
			if (tc > 1 || th > 3)
				return false;
			HuffTable &t = _huff[tc][th];
			int counts[17];
			int total = 0;
			for (int i = 1; i <= 16; i++) {
				counts[i] = s[p + i];
				total += counts[i];
			}
			p += 17;
			if (total > 256 || p + total > n)
				return false;
			std::memcpy(t.values, s + p, total);
			p += total;
			// A DC value is the number of bits of a difference
			for (int i = 0; i < total && tc == 0; i++)
				if (t.values[i] > 15)
					return false;
			// JPEG F.2.2.3: canonical codes by length
			int code = 0, k = 0;
			for (int len = 1; len <= 16; len++) {
				t.valptr[len] = k;
				t.mincode[len] = code;
				code += counts[len];
				k += counts[len];
				t.maxcode[len] = counts[len] ? code - 1 : -1;
				code <<= 1;
			}
			t.maxcode[17] = 0x7FFFFFFF;
			t.defined = true;
		}
		return p == n;
	}

	bool readQuant(const std::uint8_t *s, std::size_t n) {
		std::size_t p = 0;
		while (p < n) {
			const int pq = s[p] >> 4, tq = s[p] & 3;
			p++;
			for (int i = 0; i < 64; i++) {
				if (pq) {
					if (p + 2 > n)
						return false;
					_quant[tq][kZigzag[i]] = s[p] << 8 | s[p + 1];
					p += 2;
				} else {
					if (p >= n)
						return false;
					_quant[tq][kZigzag[i]] = s[p++];
				}
			}
		}
		return true;
	}

	// ---- entropy-coded data

	int bit() {
		if (_bitCnt == 0) {
			int b = 0;
			if (!_marker && _pos < _size) {
				b = _d[_pos];
				if (b == 0xFF) {
					const int next = _pos + 1 < _size ? _d[_pos + 1] : 0xD9;
					if (next == 0) {
						_pos += 2;
					} else {
						// A marker ends the segment: zeros from here on
						_marker = true;
						b = 0;
					}
				} else {
					_pos++;
				}
			}
			_bits = b;
			_bitCnt = 8;
		}
		_bitCnt--;
		return (_bits >> _bitCnt) & 1;
	}

	int receive(int n) {
		int v = 0;
		for (int i = 0; i < n; i++)
			v = v << 1 | bit();
		return v;
	}

	static int extend(int v, int n) {
		return n && v < (1 << (n - 1)) ? v - (1 << n) + 1 : v;
	}

	int decode(const HuffTable &t) {
		int code = bit();
		int len = 1;
		while (len <= 16 && code > t.maxcode[len]) {
			code = code << 1 | bit();
			len++;
		}
		if (len > 16)
			return 0;
		return t.values[t.valptr[len] + code - t.mincode[len]];
	}

	bool readScan(const std::uint8_t *s, std::size_t n) {
		if (n < 1)
			return false;
		const int ns = s[0];
		if (ns < 1 || ns > 3 || n < 1 + (std::size_t)ns * 2 + 3)
			return false;
		std::vector<Component *> scan;
		for (int i = 0; i < ns; i++) {
			Component *c = nullptr;
			for (Component &k : _comps)
				if (k.id == s[1 + i * 2])
					c = &k;
			// Once each: a small file with many scans would keep the decoder busy for hours
			if (!c || c->scanned)
				return false;
			c->scanned = true;
			c->td = s[2 + i * 2] >> 4;
			c->ta = s[2 + i * 2] & 15;
			if (c->td > 3 || c->ta > 3 || !_huff[0][c->td].defined || !_huff[1][c->ta].defined)
				return false;
			c->dcPred = 0;
			scan.push_back(c);
		}
		_bitCnt = 0;
		_marker = false;

		// A single-component scan is not interleaved: its own block grid
		const bool single = scan.size() == 1;
		int mx = _mcuX, my = _mcuY;
		if (single) {
			const Component &c = *scan[0];
			mx = (_w * c.h / _hmax + 7) / 8;
			my = (_h * c.v / _vmax + 7) / 8;
		}
		int sinceRestart = 0;
		for (int y = 0; y < my; y++) {
			for (int x = 0; x < mx; x++) {
				if (_restart && sinceRestart == _restart) {
					restart(scan);
					sinceRestart = 0;
				}
				sinceRestart++;
				if (single) {
					block(*scan[0], x, y);
					continue;
				}
				for (Component *c : scan)
					for (int by = 0; by < c->v; by++)
						for (int bx = 0; bx < c->h; bx++)
							block(*c, x * c->h + bx, y * c->v + by);
			}
		}
		// Skip to the next marker
		while (_pos < _size && !(_d[_pos] == 0xFF && _pos + 1 < _size && _d[_pos + 1] != 0))
			_pos++;
		return true;
	}

	void restart(std::vector<Component *> &scan) {
		_bitCnt = 0;
		_marker = false;
		// Expect RSTn
		while (_pos + 1 < _size && !(_d[_pos] == 0xFF && _d[_pos + 1] >= 0xD0 && _d[_pos + 1] <= 0xD7))
			_pos++;
		if (_pos + 1 < _size)
			_pos += 2;
		for (Component *c : scan)
			c->dcPred = 0;
	}

	void block(Component &c, int bx, int by) {
		int coef[64] = { 0 };
		const int t = decode(_huff[0][c.td]);
		const int diff = t ? extend(receive(t), t) : 0;
		// 16 bits like libjpeg's coefficients (damaged data adds up to more)
		c.dcPred = (std::int16_t)(c.dcPred + diff);
		coef[0] = c.dcPred * _quant[c.tq][0];
		for (int k = 1; k < 64;) {
			const int rs = decode(_huff[1][c.ta]);
			const int r = rs >> 4, sz = rs & 15;
			if (sz == 0) {
				if (r != 15)
					break;
				k += 16;
				continue;
			}
			k += r;
			if (k > 63)
				break;
			coef[kZigzag[k]] = extend(receive(sz), sz) * _quant[c.tq][kZigzag[k]];
			k++;
		}
		if (bx >= c.bw || by >= c.bh)
			return;
		idct(coef, &c.plane[(std::size_t)by * 8 * c.bw * 8 + (std::size_t)bx * 8], c.bw * 8);
	}

	void idct(const int *in, std::uint8_t *out, int stride) {
		if (!_cosReady) {
			for (int x = 0; x < 8; x++)
				for (int u = 0; u < 8; u++)
					_cos[x][u] = (u ? 1.0 : std::sqrt(0.5)) * std::cos((2 * x + 1) * u * 3.14159265358979323846 / 16) / 2;
			_cosReady = true;
		}
		double tmp[64];
		for (int v = 0; v < 8; v++)
			for (int x = 0; x < 8; x++) {
				double s = 0;
				for (int u = 0; u < 8; u++)
					s += _cos[x][u] * in[v * 8 + u];
				tmp[v * 8 + x] = s;
			}
		for (int y = 0; y < 8; y++)
			for (int x = 0; x < 8; x++) {
				double s = 0;
				for (int v = 0; v < 8; v++)
					s += _cos[y][v] * tmp[v * 8 + x];
				const double px = std::floor(s + 128.5);
				out[y * stride + x] = (std::uint8_t)(px < 0 ? 0 : (px > 255 ? 255 : px));
			}
	}

	// ---- output

	/** Component samples at full resolution: libjpeg's h2v1 / h2v2 fancy upsampling */
	std::vector<std::uint8_t> upsample(const Component &c) const {
		const int pw = c.bw * 8;
		const int cw = (_w * c.h + _hmax - 1) / _hmax, ch = (_h * c.v + _vmax - 1) / _vmax;
		std::vector<std::uint8_t> full((std::size_t)_w * _h);
		auto at = [&](int x, int y) -> int {
			x = x < 0 ? 0 : (x >= cw ? cw - 1 : x);
			y = y < 0 ? 0 : (y >= ch ? ch - 1 : y);
			return c.plane[(std::size_t)y * pw + x];
		};
		const int sx = _hmax / c.h, sy = _vmax / c.v;
		for (int y = 0; y < _h; y++) {
			for (int x = 0; x < _w; x++) {
				int v;
				if (sx == 1 && sy == 1) {
					v = at(x, y);
				} else if (sx == 2 && sy == 1) {
					const int i = x / 2;
					if (x & 1)
						v = i == cw - 1 ? at(i, y) : (at(i, y) * 3 + at(i + 1, y) + 2) >> 2;
					else
						v = i == 0 ? at(i, y) : (at(i, y) * 3 + at(i - 1, y) + 1) >> 2;
				} else if (sx == 2 && sy == 2) {
					const int i = x / 2, j = y / 2;
					const int jn = (y & 1) ? j + 1 : j - 1; // the nearer neighbour row
					auto colsum = [&](int k) { return at(k, j) * 3 + at(k, jn); };
					const int thiscol = colsum(i);
					if (x & 1)
						v = i == cw - 1 ? (thiscol * 4 + 7) >> 4 : (thiscol * 3 + colsum(i + 1) + 7) >> 4;
					else
						v = i == 0 ? (thiscol * 4 + 8) >> 4 : (thiscol * 3 + colsum(i - 1) + 8) >> 4;
				} else {
					v = at(x / sx, y / sy);
				}
				full[(std::size_t)y * _w + x] = (std::uint8_t)v;
			}
		}
		return full;
	}

	bool output(Image &out) {
		out.w = _w;
		out.h = _h;
		out.rgba.resize((std::size_t)_w * _h * 4);
		std::vector<std::uint8_t> planes[3];
		for (std::size_t i = 0; i < _comps.size(); i++)
			planes[i] = upsample(_comps[i]);
		// jdcolor.c: fixed point with 16 fraction bits
		auto fix = [](double x) { return (int)(x * 65536.0 + 0.5); };
		for (std::size_t p = 0; p < (std::size_t)_w * _h; p++) {
			std::uint8_t *o = &out.rgba[p * 4];
			const int y = planes[0][p];
			if (_comps.size() == 1) {
				o[0] = o[1] = o[2] = (std::uint8_t)y;
			} else {
				const int cb = planes[1][p] - 128, cr = planes[2][p] - 128;
				const int r = y + ((fix(1.40200) * cr + 32768) >> 16);
				const int g = y + ((-fix(0.34414) * cb - fix(0.71414) * cr + 32768) >> 16);
				const int b = y + ((fix(1.77200) * cb + 32768) >> 16);
				o[0] = (std::uint8_t)(r < 0 ? 0 : (r > 255 ? 255 : r));
				o[1] = (std::uint8_t)(g < 0 ? 0 : (g > 255 ? 255 : g));
				o[2] = (std::uint8_t)(b < 0 ? 0 : (b > 255 ? 255 : b));
			}
			o[3] = 255;
		}
		return true;
	}

	const std::uint8_t *_d;
	std::size_t _size, _pos = 0;
	int _w = 0, _h = 0, _hmax = 1, _vmax = 1, _mcuX = 0, _mcuY = 0, _restart = 0;
	std::vector<Component> _comps;
	HuffTable _huff[2][4];
	int _quant[4][64] = {};
	int _bits = 0, _bitCnt = 0;
	bool _marker = false;
	double _cos[8][8];
	bool _cosReady = false;
};

} // namespace

bool decodeJPEG(const std::uint8_t *data, std::size_t size, Image &out) {
	Decoder d(data, size);
	return d.run(out);
}

} // namespace Formats
