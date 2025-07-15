
# light
DP3		incoming.w, fragment.texcoord[0], fragment.texcoord[0];
RSQ		incoming.w, incoming.w;
MUL		tmp.xyz, fragment.texcoord[0], incoming.w;
DP3		incoming, tmp, bump;
TXP		tmp, fragment.texcoord[3], texture[3], 2D;
MUL		incoming, incoming, tmp;
TEX		tmp, fragment.texcoord[2], texture[2], 2D;
MUL		incoming, incoming, tmp;

TEX		diffuse, fragment.texcoord[4], texture[4], 2D;
TEX		gloss, fragment.texcoord[5], texture[5], 2D;
ADD		gloss, gloss, gloss;
