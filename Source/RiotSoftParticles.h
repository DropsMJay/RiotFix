/*
 * RiotSoftParticles - the game's sprites fade where the scene touches them (0.6.56l)
 *
 * Licence: MIT
 */
#ifndef RiotSoftParticlesHeader
#define RiotSoftParticlesHeader

/* Reads [Particles] iSoftParticles (0 off, 1 on, 2 shows the softness as colour), fSoftParticlesRange and fSoftParticlesMinSize and, when it is on, asks for the INTZ depth
 * texture and watches the device's sprite draws. Call it after RiotVolumeFogApply and before the game makes its device. */
void RiotSoftParticlesApply(void);

#endif
