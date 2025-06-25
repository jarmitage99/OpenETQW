
DP3		worldNormal.x, fragment.texcoord[2], localNormal;
DP3		worldNormal.y, fragment.texcoord[3], localNormal;
DP3		worldNormal.z, fragment.texcoord[6], localNormal;

TEX		light, worldNormal, texture[0], CUBE;

TEX		color, fragment.texcoord[4], texture[4], 2D;
