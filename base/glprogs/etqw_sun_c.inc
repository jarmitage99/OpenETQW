MUL		R1, R1, spec;
ADD		R2, R2, R1;
MUL		R2, R2, light.x;
# cloud shadows
TEMP	proj;
DP4		proj.x, program.env[68], fragment.texcoord[2];
DP4		proj.y, program.env[69], fragment.texcoord[2];
TEX		proj, proj, texture[3], 2D;
MUL		R2.xyz, R2, proj;
# glare mask, specular luminance or 1 on foliage
MUL		R1, R1, light.x;
DP3_SAT	R1.w, R1, { 0.3, 0.59, 0.11, 0 };
MAX		R1.w, R1.w, program.env[58].x;

# add the flat ambient, then darken by the shadow
MAD		R2, color, amb, R2;
LRP		W.xyz, ssLit.x, 1.0, program.env[67];
MUL		R2.xyz, R2, W;

MUL		result.color.xyz, R2, ssDbg;
MOV		result.color.w, R1.w;

END
