# local[1]	deform magnitude
# texcoord[2]	screen offset, limited close to the view

PARAM	one = { 1, 1, 1, 1 };
TEMP	view, size;

DP4		view.z, state.matrix.modelview.row[2], vertex.position;
MAD		size.w, state.matrix.projection.row[3].z, view.z, state.matrix.projection.row[3].w;
MAD		size.x, state.matrix.projection.row[0].z, view.z, state.matrix.projection.row[0].x;
ADD		size.x, size.x, state.matrix.projection.row[0].w;
MAX		size.w, size.w, one;
RCP		size.w, size.w;
MUL		size.x, size.x, size.w;
MIN		size.x, size.x, 0.02;
MUL		result.texcoord[2], size.x, program.local[1];
