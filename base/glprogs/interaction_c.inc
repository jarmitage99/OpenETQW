
# vertex color modulates the diffuse only
MUL		diffuse, diffuse, program.env[0];
MUL		diffuse, diffuse, fragment.color;

DP3		tmp.w, fragment.texcoord[6], fragment.texcoord[6];
RSQ		tmp.w, tmp.w;
MUL		tmp.xyz, fragment.texcoord[6], tmp.w;
DP3		tmp, tmp, bump;
TEX		highlight, tmp, texture[6], 2D;
MUL		highlight, highlight, program.env[1];
MUL		highlight, highlight, gloss;

ADD		diffuse, diffuse, highlight;
MUL		result.color.xyz, diffuse, incoming;

# glare mask, specular luminance
MUL		highlight, highlight, incoming;
DP3_SAT	result.color.w, highlight, { 0.3, 0.59, 0.11, 0 };

END
