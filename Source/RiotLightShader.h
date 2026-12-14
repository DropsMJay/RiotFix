#ifndef RiotLightShaderHeader
#define RiotLightShaderHeader

/* The pixel shaders of the per-pixel lighting (0.6.48l), made for the list of lights of each vertex shader the game has, when the game makes it.
 * Order = the lights in the vertex shader's order, one letter each: 'D' directional, 'P' point, 'G' point lit on one side of a plane only
 * (at most 3 'D', then at most 8 of 'P' and 'G', so at most 11 lights). The shader's constants:
 *   c(2i) = direction or position (range in w), c(2i+1) = colour, for light i;   with B = 2 * lights:
 *   c(B) = (half scale, gain of the second stage, 0, 1)   c(B+1) = ceiling of the vertex colour, in the half scale
 *   c(B+2) = (alpha from texture, alpha from vertex colour, the texture factor's alpha (1 when the stages do not use it), the most one point light gives)
 *   c(B+3) = not read any more (0.6.48n: the 'G' lights' gates come from the vertex shader)            c(B+4) = (1,1,1,1) to keep the vertex colour, (0,0,0,1) to drop it
 * Inputs: t0 = texture coordinates, t1 = object-space normal, t2 = object-space position (only when there is a 'P' or 'G'), v0 = the vertex colour
 * without the lights, t3.xyzw = the gates of the first four 'G' lights and v1.xyzw those of the next four (0 or 1 for each vertex, blended by the triangle). How many constants it needs: RiotLightShaderConstants(Order). */

/* The text of the shader (ps_2_x assembly); 0 when Order is not a list this makes, else the length. */
unsigned RiotLightShaderText(const char *Order, char *Text, unsigned Size);

/* The text above, assembled to Direct3D 9 shader tokens; 0 when it is not valid or does not fit in Capacity DWORDs, else how many it wrote. */
unsigned RiotLightShaderBuild(const char *Order, unsigned long *Out, unsigned Capacity);

/* The assembler on its own, for any text of the subset (see RiotLightShader.c); 0 on an error. */
unsigned RiotLightShaderAssemble(const char *Text, unsigned long *Out, unsigned Capacity);

/* 0.6.48o: the lights of Order as a piece of the flashlight's pixel shader (the flashlight's vertex shader has a spot and these lights). Body = the instructions that add each light to
 * r5 (the flashlight's colour so far; r1 to r4 and r6 are scratch), without a version or end token; Dcl = the extra input declarations (t3 and v1 for the gates), DclCount tokens.
 * Returns the number of tokens in Body, 0 on an error. Constants: c(Base + 2i) = direction or position (range in w), c(Base + 2i + 1) = colour, and with B = Base + 2 * lights,
 * c(B) = (half scale, the most one point light gives, 0, 0). Inputs as the flashlight shader has them: t1 = position, t2 = normal, t3.xyzw and v1.xyzw the gates. */
unsigned RiotLightShaderFragment(const char *Order, int Base, unsigned long *Dcl, unsigned *DclCount, unsigned long *Body, unsigned Capacity);
unsigned RiotLightShaderFragmentText(const char *Order, int Base, char *Dcl, unsigned DclSize, char *Text, unsigned Size);

#endif
