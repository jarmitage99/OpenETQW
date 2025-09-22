# texture[0]	_currentRender
# texture[1]	normal map, x in the alpha channel
# env[0]	screen to _currentRender scale
# env[1]	fragment.position to 0..1 scale
# haze		offset scale

TEMP	bump, screen;

TEX		bump, fragment.texcoord[1], texture[1], 2D;
MAD		bump.xy, bump.agbr, 2.0, -1.0;
MUL		bump.xy, bump, haze;
MUL		screen, fragment.position, program.env[1];
MAD_SAT	screen.xy, bump, fragment.texcoord[2], screen;
MUL		screen, screen, program.env[0];
TEX		result.color.xyz, screen, texture[0], 2D;
