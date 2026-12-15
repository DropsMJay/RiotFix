/*
 * RiotLightWire - a wireframe of the flashlight, to see its length and its pool of light
 *
 * 0.6.67f, test. A debugging aid, off by default ([Debug] iLightWireframe = 1, or the key iLightWireKey). It draws over the finished frame:
 *   - the axis of the flashlight, from its light to its reach (the length: 1 / sqrt(falloff), as fFlashlightLength scales it);
 *   - rings across the axis whose radius is where the light gives fLightWireThreshold, using the per-pixel shader's own formula
 *       I = (1 - falloff * a^2) * a^2 * strength / r^2     (a along the axis, r from it; strength as fFlashlightRadius scales it)
 *     so the rings follow the sliders of the live window;
 *   - when the flashlight's shadow map is on, a circle and four lines for the area the map covers (fFlashlightShadowAngle).
 * Nothing in the game's picture is changed while it is off, and nothing is read from the game while it is off.
 *
 * Licence: MIT
 */
#ifndef RiotLightWireHeader
#define RiotLightWireHeader

/* Reads [Debug] iLightWireframe, iLightWireKey and fLightWireThreshold, registers the live settings and watches the device. Call it before the game creates its device. */
void RiotLightWireApply(void);

/* Called for every draw lit by a flashlight spot block: the draw's c0 to c3 (object to clip space, row by row), the light (xyz) with its strength (w) and the
 * direction (xyz) with its falloff (w), both as the pixel shader gets them (with the scales applied). Cheap when the wireframe is off. */
void RiotLightWireNote(const float Matrix[4][4], const float Light[4], const float Direction[4]);

#endif
