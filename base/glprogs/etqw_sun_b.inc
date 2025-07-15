
# the sun
DP3		light.w, fragment.texcoord[0], fragment.texcoord[0];
RSQ		light.w, light.w;
MUL		light.xyz, fragment.texcoord[0], light.w;
DP3_SAT	light.x, light, N;

DP3		spec.w, fragment.texcoord[6], fragment.texcoord[6];
RSQ		spec.w, spec.w;
MUL		spec.xyz, fragment.texcoord[6], spec.w;
# foliage uses the flat surface specular
MAX		light.x, light.x, program.env[58].x;
MOV		R1.x, spec.z;
DP3		spec, spec, N;
LRP		spec, program.env[58].x, R1.x, spec;

# sun lit surfaces add minSpecAmbientColor
# shadows multiply by minSpecShadowColor
MOV		amb, program.env[66];

# sun shadow, offset along the geometric normal
TEMP	ssPos, ssNrm;
MOV		ssPos, fragment.texcoord[2];
MOV		ssNrm.x, fragment.texcoord[3].z;
MOV		ssNrm.y, fragment.texcoord[5].z;
MOV		ssNrm.z, fragment.texcoord[7].z;
DP3		ssNrm.w, ssNrm, ssNrm;
RSQ		ssNrm.w, ssNrm.w;
MUL		ssNrm.xyz, ssNrm, ssNrm.w;
#include "etqw_sunshadow.inc"

# surfaces facing away from the sun are always in shadow
DP3		W.w, ssNrm, program.env[38];
MUL_SAT	W.w, W.w, 8.0;
LRP		W.w, program.env[58].y, W.w, 1.0;
MIN		ssLit.x, ssLit.x, W.w;

# diffuse and specular
TEX		color, fragment.texcoord[4], texture[4], 2D;
MUL		color, color, fragment.color;
MUL		R2, color, program.env[0];
TEX		R1, spec, texture[6], 2D;
MUL		R1, R1, program.env[1];
TEX		spec, fragment.texcoord[4].zwzw, texture[5], 2D;
ADD		spec, spec, spec;
