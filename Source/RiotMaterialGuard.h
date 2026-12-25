/*
 * RiotMaterialGuard - a crash guard for Ties That Bind (0.6.78a, test)
 *
 * Skips the draw of one model instance when a material of its material table is missing, instead of reading through a null pointer.
 * [General] iMaterialGuard = 1 (the default; 0 = the game's own behaviour). Ties That Bind only.
 *
 * Licence: MIT
 */
#ifndef RiotMaterialGuardHeader
#define RiotMaterialGuardHeader

void RiotMaterialGuardApply(void);

#endif
