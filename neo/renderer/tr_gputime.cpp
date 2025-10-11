#include "sys/platform.h"
#include "renderer/tr_local.h"

static idCVar r_showGPUTimes( "r_showGPUTimes", "0", CVAR_RENDERER | CVAR_BOOL, "print the average GPU time of the back end passes every 60 frames (GL_ARB_timer_query)" );

#ifndef GL_TIMESTAMP
#define GL_TIMESTAMP					0x8E28
#endif
#ifndef GL_QUERY_RESULT
#define GL_QUERY_RESULT					0x8866
#endif
#ifndef GL_QUERY_RESULT_AVAILABLE
#define GL_QUERY_RESULT_AVAILABLE		0x8867
#endif

static const int GT_FRAMES = 4;
static const int GT_MARKS = 32;

static struct {
	bool			init, available;
	GLuint			queries[GT_FRAMES][GT_MARKS];
	const char *	labels[GT_FRAMES][GT_MARKS];
	int				numMarks[GT_FRAMES];
	int				frame;
	const char *	names[GT_MARKS];
	double			total[GT_MARKS];
	int				frames;
} gt;

static bool RB_GPUTime_Init( void ) {
	if ( gt.init ) {
		return gt.available;
	}
	gt.init = true;
	gt.available = etqwGL.timerQueries;
	if ( !gt.available ) {
		common->Printf( "r_showGPUTimes: GL_ARB_timer_query is not available\n" );
		return false;
	}
	for ( int f = 0; f < GT_FRAMES; f++ ) {
		etqwGL.GenQueries( GT_MARKS, gt.queries[f] );
	}
	return true;
}

void RB_GPUTime( const char *label ) {
	if ( !r_showGPUTimes.GetBool() || !RB_GPUTime_Init() ) {
		return;
	}
	const int f = gt.frame % GT_FRAMES;
	if ( gt.numMarks[f] >= GT_MARKS ) {
		return;
	}
	etqwGL.QueryCounter( gt.queries[f][ gt.numMarks[f] ], GL_TIMESTAMP );
	gt.labels[f][ gt.numMarks[f] ] = label;
	gt.numMarks[f]++;
}

void RB_GPUTime_EndFrame( void ) {
	if ( !r_showGPUTimes.GetBool() || !gt.available ) {
		return;
	}
	RB_GPUTime( "end" );
	gt.frame++;
	const int f = gt.frame % GT_FRAMES;
	const int n = gt.numMarks[f];
	gt.numMarks[f] = 0;
	if ( n < 2 ) {
		return;
	}
	GLint ready = 0;
	etqwGL.GetQueryObjectiv( gt.queries[f][n - 1], GL_QUERY_RESULT_AVAILABLE, &ready );
	if ( !ready ) {
		return;
	}
	etqwGLuint64_t prev = 0;
	for ( int i = 0; i < n; i++ ) {
		etqwGLuint64_t t = 0;
		etqwGL.GetQueryObjectui64v( gt.queries[f][i], GL_QUERY_RESULT, &t );
		if ( i > 0 ) {
			int slot;
			for ( slot = 0; slot < GT_MARKS && gt.names[slot] && idStr::Cmp( gt.names[slot], gt.labels[f][i] ); slot++ ) {
			}
			if ( slot < GT_MARKS ) {
				gt.names[slot] = gt.labels[f][i];
				gt.total[slot] += ( t - prev ) * 1e-6;
			}
		}
		prev = t;
	}
	if ( ++gt.frames == 60 ) {
		idStr line = "GPUTIMES";
		double sum = 0.0;
		for ( int i = 0; i < GT_MARKS && gt.names[i]; i++ ) {
			line += va( " %s %.2f", gt.names[i], gt.total[i] / gt.frames );
			sum += gt.total[i];
			gt.total[i] = 0.0;
		}
		common->Printf( "%s = %.2f msec\n", line.c_str(), sum / gt.frames );
		gt.frames = 0;
	}
}
