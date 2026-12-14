/*
 * RiotAmbientOcclusion - ambient occlusion from the scene's depth (0.6.58d)
 *
 * Licence: MIT
 */
#ifndef RiotAmbientOcclusionHeader
#define RiotAmbientOcclusionHeader

#define COBJMACROS
#include <d3d9.h>

/* Reads [AdvancedVideo] fAmbientOcclusion (0 = off, up to 3; 1.0 is a start) and fAmbientOcclusionRadius (metres, 0.1 to 5, 0.5 to start with). */
void RiotAmbientOcclusionApply(void);
int RiotAmbientOcclusionOn(void);

/* Frees what is in the default pool (before a device reset). */
void RiotAmbientOcclusionRelease(void);

/* Called inside RiotVolumeFog's pass, where the scene is finished and the interface is not drawn yet, after the pass has put the device in its plain state (no depth buffer, no
 * blending, point sampling, clamped, the FVF of a pretransformed quad). A, B, Sx, Sy are the camera's: view depth w = B / (d - A) for a depth value d. It draws the visibility into a
 * target of half the size, then multiplies the scene (the render target Scene) by it through a 3 x 3 filter, and puts back the states it changed. The caller sets the render target
 * to the scene afterwards anyway. Returns D3D_OK when it did nothing (off, or given up). */
HRESULT RiotAmbientOcclusionDraw(IDirect3DDevice9 *Device, IDirect3DTexture9 *Depth, IDirect3DSurface9 *Scene, unsigned Width, unsigned Height, float A, float B, float Sx, float Sy);

#endif
