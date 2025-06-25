!!ARBvp1.0 OPTION ARB_position_invariant ;

# directional ambient light
#
# texture 0  ambient cube map
# texture 1  bump map
# texture 4  diffuse map
#
# env[10..13] bump and diffuse texture matrices
# env[16..17] vertex color modulate / add
# env[28..30] rows of the model to world rotation
#
# texcoord 2, 3, 6  tangent to world rows

TEMP	R0;

PARAM	defaultTexCoord = { 0, 0.5, 0, 1 };

MOV		result.texcoord[1], defaultTexCoord;
DP4		result.texcoord[1].x, vertex.attrib[8], program.env[10];
DP4		result.texcoord[1].y, vertex.attrib[8], program.env[11];

MOV		result.texcoord[4], defaultTexCoord;
DP4		result.texcoord[4].x, vertex.attrib[8], program.env[12];
DP4		result.texcoord[4].y, vertex.attrib[8], program.env[13];

# attrib 9, 10 tangents, attrib 11 normal
DP3		R0.x, program.env[28], vertex.attrib[9];
DP3		R0.y, program.env[28], vertex.attrib[10];
DP3		R0.z, program.env[28], vertex.attrib[11];
MOV		result.texcoord[2], R0;
DP3		R0.x, program.env[29], vertex.attrib[9];
DP3		R0.y, program.env[29], vertex.attrib[10];
DP3		R0.z, program.env[29], vertex.attrib[11];
MOV		result.texcoord[3], R0;
DP3		R0.x, program.env[30], vertex.attrib[9];
DP3		R0.y, program.env[30], vertex.attrib[10];
DP3		R0.z, program.env[30], vertex.attrib[11];
MOV		result.texcoord[6], R0;

MAD		result.color, vertex.color, program.env[16], program.env[17];

END

!!ARBfp1.0
OPTION ARB_precision_hint_fastest;

# env[0]  light color * stage color

TEMP	localNormal, worldNormal, light, color;

PARAM	subOne = { -1, -1, -1, -1 };
PARAM	scaleTwo = { 2, 2, 2, 2 };

TEX		localNormal, fragment.texcoord[1], texture[1], 2D;
MOV		localNormal.x, localNormal.a;
MAD		localNormal, localNormal, scaleTwo, subOne;
