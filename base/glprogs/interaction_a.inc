!!ARBvp1.0
OPTION ARB_position_invariant;

# light interaction
# attrib[8]		texture coordinates
# attrib[9-11]	tangents and normal
# env[4]		light origin in model space
# env[5]		eye position in model space
# env[6-8]		light projection s, t, q
# env[9]		light falloff s
# env[10-15]	texture matrix rows: bump s, t, diffuse s, t, specular s, t
# env[16-17]	scale and bias of the vertex color

ATTRIB	st = vertex.attrib[8];
ATTRIB	tangentS = vertex.attrib[9];
ATTRIB	tangentT = vertex.attrib[10];
ATTRIB	normal = vertex.attrib[11];
PARAM	texMatrix[6] = { program.env[10..15] };
PARAM	center = { 0.5, 0.5, 0, 1 };
TEMP	toLight, toEye, halfway;

# texcoord[0]	direction to the light in tangent space
SUB		toLight, program.env[4], vertex.position;
DP3		result.texcoord[0].x, tangentS, toLight;
DP3		result.texcoord[0].y, tangentT, toLight;
DP3		result.texcoord[0].z, normal, toLight;

# texcoord[6]	half angle in tangent space
SUB		toEye, program.env[5], vertex.position;
DP3		toLight.w, toLight, toLight;
RSQ		toLight.w, toLight.w;
DP3		toEye.w, toEye, toEye;
RSQ		toEye.w, toEye.w;
MUL		halfway.xyz, toLight, toLight.w;
MAD		halfway.xyz, toEye, toEye.w, halfway;
DP3		result.texcoord[6].x, tangentS, halfway;
DP3		result.texcoord[6].y, tangentT, halfway;
DP3		result.texcoord[6].z, normal, halfway;

# texcoord[1]	bump map
MOV		result.texcoord[1], center;
DP4		result.texcoord[1].x, texMatrix[0], st;
DP4		result.texcoord[1].y, texMatrix[1], st;

# texcoord[2]	light falloff
MOV		result.texcoord[2], center;
DP4		result.texcoord[2].x, program.env[9], vertex.position;

# texcoord[3]	light projection
MOV		result.texcoord[3], center;
DP4		result.texcoord[3].x, program.env[6], vertex.position;
DP4		result.texcoord[3].y, program.env[7], vertex.position;
DP4		result.texcoord[3].w, program.env[8], vertex.position;

# texcoord[4]	diffuse map
MOV		result.texcoord[4], center;
DP4		result.texcoord[4].x, texMatrix[2], st;
DP4		result.texcoord[4].y, texMatrix[3], st;

# texcoord[5]	specular map
MOV		result.texcoord[5], center;
DP4		result.texcoord[5].x, texMatrix[4], st;
DP4		result.texcoord[5].y, texMatrix[5], st;

MAD		result.color, vertex.color, program.env[16], program.env[17];

END

!!ARBfp1.0
OPTION ARB_precision_hint_fastest;

# texture[1]	bump map, x in the alpha channel
# texture[2]	light falloff
# texture[3]	light projection
# texture[4]	diffuse map
# texture[5]	specular map
# texture[6]	specular lookup table
# env[0]		diffuse color
# env[1]		specular color

TEMP	bump, incoming, highlight, diffuse, gloss, tmp;

TEX		bump, fragment.texcoord[1], texture[1], 2D;
MAD		bump.xyz, bump.agbr, 2.0, -1.0;
