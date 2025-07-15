!!ARBvp1.0 OPTION ARB_position_invariant ;

# sun and ambient cube in one pass, see tr_sunshadow.cpp
#
# attrib[8] texcoord, attrib[9] tangent[0], attrib[10] tangent[1], attrib[11] normal
# env[4]    light origin
# env[5]    view origin
# env[10..15] bump, diffuse and specular texture matrices
# env[16..17] vertex color modulate / add
# env[28..30] model to world rows
#
# texcoord 0      vector to the light, texture space
# texcoord 1      bump map coordinates
# texcoord 2      world position
# texcoord 3,5,7  rows of the texture to world rotation
# texcoord 4      diffuse (xy) and specular (zw) coordinates
# texcoord 6      half angle, texture space

TEMP	R0, R1, R2;

PARAM	defaultTexCoord = { 0, 0.5, 0, 1 };

SUB		R0, program.env[4], vertex.position;
DP3		result.texcoord[0].x, vertex.attrib[9], R0;
DP3		result.texcoord[0].y, vertex.attrib[10], R0;
DP3		result.texcoord[0].z, vertex.attrib[11], R0;

MOV		result.texcoord[1], defaultTexCoord;
DP4		result.texcoord[1].x, vertex.attrib[8], program.env[10];
DP4		result.texcoord[1].y, vertex.attrib[8], program.env[11];

DP4		result.texcoord[4].x, vertex.attrib[8], program.env[12];
DP4		result.texcoord[4].y, vertex.attrib[8], program.env[13];
DP4		result.texcoord[4].z, vertex.attrib[8], program.env[14];
DP4		result.texcoord[4].w, vertex.attrib[8], program.env[15];

# world position
DP4		result.texcoord[2].x, program.env[28], vertex.position;
DP4		result.texcoord[2].y, program.env[29], vertex.position;
DP4		result.texcoord[2].z, program.env[30], vertex.position;
MOV		result.texcoord[2].w, 1.0;

# texture space to world
DP3		R2.x, program.env[28], vertex.attrib[9];
DP3		R2.y, program.env[28], vertex.attrib[10];
DP3		R2.z, program.env[28], vertex.attrib[11];
MOV		result.texcoord[3], R2;
DP3		R2.x, program.env[29], vertex.attrib[9];
DP3		R2.y, program.env[29], vertex.attrib[10];
DP3		R2.z, program.env[29], vertex.attrib[11];
MOV		result.texcoord[5], R2;
DP3		R2.x, program.env[30], vertex.attrib[9];
DP3		R2.y, program.env[30], vertex.attrib[10];
DP3		R2.z, program.env[30], vertex.attrib[11];
MOV		result.texcoord[7], R2;

# half angle
SUB		R0, program.env[4], vertex.position;
DP3		R1, R0, R0;
RSQ		R1, R1.x;
MUL		R0, R0, R1.x;
SUB		R1, program.env[5], vertex.position;
DP3		R2, R1, R1;
RSQ		R2, R2.x;
MUL		R1, R1, R2.x;
ADD		R0, R0, R1;
DP3		result.texcoord[6].x, vertex.attrib[9], R0;
DP3		result.texcoord[6].y, vertex.attrib[10], R0;
DP3		result.texcoord[6].z, vertex.attrib[11], R0;

MAD		result.color, vertex.color, program.env[16], program.env[17];

END

!!ARBfp1.0
OPTION ARB_fragment_program_shadow;

# texture 0  ambient cube
# texture 1  bump map
# texture 4  diffuse map
# texture 5  specular map
# texture 3  projection of the sun material (cloud shadows)
# texture 6  specular lookup table
# texture 7  sun shadow atlas (depth compare)
#
# env[0]      diffuse modifier (sun color)
# env[1]      specular modifier
# env[66]     flat ambient, env[67] shadow color
# env[38]     direction towards the sun
# env[41..57] the sun shadow maps, see etqw_sunshadow.inc
# env[58]     x = 1: foliage (no N.L), y = 1: casts sun shadows

TEMP	light, N, W, color, R1, R2, spec, amb;

PARAM	subOne = { -1, -1, -1, -1 };
PARAM	scaleTwo = { 2, 2, 2, 2 };

# texture space normal
TEX		N, fragment.texcoord[1], texture[1], 2D;
MOV		N.x, N.a;
MAD		N, N, scaleTwo, subOne;
