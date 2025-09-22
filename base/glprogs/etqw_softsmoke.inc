# soft smoke: saturate( ( scene - smoke ) * 0.06 ), not over the sky
#
# in:  softCoord.xy  _currentDepth coordinates
# out: soft.x        fade
# texture[3]  _currentDepth
# env[81]     distance = y / ( 2 * depth + x ), z = 1 disables the fade

TEMP	soft, softScene, softSmoke;
TEX		softScene, softCoord, texture[3], 2D;
SGE		soft.y, softScene.x, 0.9995;
MAD		softScene.x, softScene.x, 2.0, program.env[81].x;
RCP		softScene.x, softScene.x;
MUL		softScene.x, softScene.x, program.env[81].y;
MAD		softSmoke.x, fragment.position.z, 2.0, program.env[81].x;
RCP		softSmoke.x, softSmoke.x;
MUL		softSmoke.x, softSmoke.x, program.env[81].y;
SUB		soft.x, softScene.x, softSmoke.x;
MUL_SAT	soft.x, soft.x, 0.06;
ADD_SAT	soft.x, soft.x, soft.y;
ADD_SAT	soft.x, soft.x, program.env[81].z;
