// SPDX-License-Identifier: GPL-3.0-or-later
// lighting=enhanced (docs/GRAPHICS.md): what a renderer needs to light a triangle per pixel with the
// original's formulas (ambient + directional + point lights with a linear fall-off, the vertex
// colour added, at most 1), and to draw the gloss layer per pixel with a highlight and a
// reflection. Everything is in the mesh's own space, where the original lights its vertices.
#ifndef RENDER_LIGHTING_H
#define RENDER_LIGHTING_H

namespace Render {

/** The light of a mesh */
struct Lighting {
	int lights = 0;                  ///< 0..2
	float lightPos[2][4] = {};       ///< a position (w = 1: point light) or a direction (w = 0)
	float lightColour[2][3] = {};
	float lightK[2][2] = {};         ///< a point light's k1 (intensity) and k2 (intensity / range)
	float eye[3] = {};               ///< the camera
	float toWorld[9] = {};           ///< object to world rotation, column-major (for the reflections)
	bool gloss = false;              ///< the gloss layer (else the diffuse light)
	float glossLight[3] = {};        ///< gloss: pow(N.L, glossParams[0]) * [1], at most [2]
	float glossParams[3] = {};
	/**
	 * The soft shadow under the car: drawn right after the clear, opaque, its corners' colour the
	 * cleared background (as stored), u and v -1..1 across it, darkened at the centre by the
	 * corners' reflect value and dithered into RGB565
	 */
	bool shadow = false;

	bool operator==(const Lighting &o) const {
		const float *a = &lightPos[0][0], *b = &o.lightPos[0][0];
		for (int i = 0; i < 8; i++)
			if (a[i] != b[i])
				return false;
		for (int i = 0; i < 6; i++)
			if ((&lightColour[0][0])[i] != (&o.lightColour[0][0])[i])
				return false;
		for (int i = 0; i < 4; i++)
			if ((&lightK[0][0])[i] != (&o.lightK[0][0])[i])
				return false;
		for (int i = 0; i < 9; i++)
			if (toWorld[i] != o.toWorld[i])
				return false;
		for (int i = 0; i < 3; i++)
			if (eye[i] != o.eye[i] || glossLight[i] != o.glossLight[i] || glossParams[i] != o.glossParams[i])
				return false;
		return lights == o.lights && gloss == o.gloss && shadow == o.shadow;
	}
};

/** A triangle corner's part of the per-pixel lighting */
struct LitVertex {
	float px, py, pz;  ///< object space
	float nx, ny, nz;
	float er, eg, eb;  ///< added before the lights: the vertex colour, plus the ambient where lit
	float reflect;     ///< gloss: the reflectance at normal incidence (0: neither a highlight nor a reflection)
	float metal;       ///< gloss: 1 tints the reflection with the vertex colour (chrome)
};

} // namespace Render

#endif
