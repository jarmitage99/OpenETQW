# sun shadow lookup, see tr_sunshadow.cpp
# four cascades in a 2x2 atlas on texture 7, four PCF taps
# a noise threshold picks the cascade where two overlap
#
# in:   ssPos     world position, w = 1
#       ssNrm     geometric world normal, normalized
# out:  ssLit.x   1 = lit by the sun, 0 = in its shadow
#       ssDbg     cascade colors for r_sunShadowDebug, else 1
#
# env[38]       direction towards the sun
# env[41..43]   world -> light space rows
# env[44..51]   per cascade: light space -> atlas scale (w = texel size) and offset
# env[52..53]   view depth -> cascade transitions (xyz) and fade (w): scale, bias
# env[54]       view forward plane
# env[55..56]   the offsets of the four taps
# env[57]       xy: normal offset in texels = x + y * N.L, z: 1 = shadows on, w: debug colors

TEMP	ssL, ssN, ssB, ssS, ssO, ssA, ssP, ssT, ssLit, ssDbg;
PARAM	ssColor0 = { 1.0, 0.35, 0.35, 1 };
PARAM	ssColor1 = { 0.35, 1.0, 0.35, 1 };
PARAM	ssColor2 = { 0.35, 0.35, 1.0, 1 };
PARAM	ssColor3 = { 1.0, 1.0, 0.35, 1 };

# light space position and normal
DP3		ssL.x, program.env[41], ssPos;
DP3		ssL.y, program.env[42], ssPos;
DP3		ssL.z, program.env[43], ssPos;
DP3		ssN.x, program.env[41], ssNrm;
DP3		ssN.y, program.env[42], ssNrm;
DP3		ssN.z, program.env[43], ssNrm;

# normal offset in texels
DP3_SAT	ssN.w, ssNrm, program.env[38];
MAD		ssN.w, ssN.w, program.env[57].y, program.env[57].x;

# cascade transitions, >= 0 past the start of the next one
DP4		ssB.w, program.env[54], ssPos;
MAD		ssB, ssB.w, program.env[52], program.env[53];

# blend weight of cascade A (0 or 2) against B (1 or 3)
MOV_SAT	ssS.xyz, ssB;
SUB		ssS.w, ssS.y, ssS.z;
ADD		ssA.w, -ssS.x, 1.0;
CMP		ssLit.w, ssB.y, ssA.w, ssS.w;

# interleaved gradient noise (Jimenez 2014)
MUL		ssT.xy, fragment.position, { 0.06711056, 0.00583715, 0, 0 };
ADD		ssT.x, ssT.x, ssT.y;
FRC		ssT.x, ssT.x;
MUL		ssT.x, ssT.x, 52.9829189;
FRC		ssT.x, ssT.x;
MAD		ssT.x, ssT.x, 0.998, 0.001;
SUB		ssT.w, ssLit.w, ssT.x;

# parameters of A, B and the one taken
CMP		ssS, ssB.y, program.env[44], program.env[48];
CMP		ssO, ssB.y, program.env[45], program.env[49];
CMP		ssA, ssB.z, program.env[46], program.env[50];
CMP		ssP, ssB.z, program.env[47], program.env[51];
CMP		ssS, ssT.w, ssA, ssS;
CMP		ssO, ssT.w, ssP, ssO;

MUL		ssA.w, ssS.w, ssN.w;
MAD		ssA.xyz, ssN, ssA.w, ssL;
MAD		ssA.xyz, ssA, ssS, ssO;
MOV		ssP, ssA;
ADD		ssP.xy, ssA, program.env[55];
TEX		ssT.x, ssP, texture[7], SHADOW2D;
ADD		ssP.xy, ssA, program.env[55].zwzw;
TEX		ssT.y, ssP, texture[7], SHADOW2D;
ADD		ssP.xy, ssA, program.env[56];
TEX		ssT.z, ssP, texture[7], SHADOW2D;
ADD		ssP.xy, ssA, program.env[56].zwzw;
TEX		ssP.x, ssP, texture[7], SHADOW2D;
DP3		ssLit.x, ssT, 0.25;
MAD		ssLit.x, ssP.x, 0.25, ssLit.x;

# fade out after the last cascade, no shadows on the view weapon
MUL_SAT	ssB.w, ssB.w, program.env[57].z;
LRP		ssLit.x, ssB.w, ssLit.x, 1.0;

# debug colors
CMP		ssT, ssB.y, ssColor0, ssColor2;
CMP		ssP, ssB.z, ssColor1, ssColor3;
SUB		ssA.w, ssLit.w, 0.5;
CMP		ssDbg, ssA.w, ssP, ssT;
LRP		ssDbg, program.env[57].w, ssDbg, 1.0;
