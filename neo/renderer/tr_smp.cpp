#include "sys/platform.h"
#include "renderer/tr_local.h"

static thread_local bool threadOwnsContext;

bool R_ThreadOwnsGLContext( void ) {
	return threadOwnsContext;
}

void R_SetThreadOwnsGLContext( bool owns ) {
	threadOwnsContext = owns;
}

void R_RunOnGLThread( const std::function<void()> &work ) {
	if ( threadOwnsContext || !frameData ) {
		work();
		return;
	}
	frameData->glWork->Append( work );
}

void RB_RunFrameGLWork( frameData_t *frame ) {
	if ( !frame || !frame->glWork ) {
		return;
	}
	idList< std::function<void()> > &work = *frame->glWork;
	for ( int i = 0; i < work.Num(); i++ ) {
		work[i]();
	}
	work.SetNum( 0, false );
}

static void RB_ExecuteFrame( frameData_t *frame ) {
	backEnd.atmo = frame->atmosphere;
	RB_RunFrameGLWork( frame );
	RB_ExecuteBackEndCommands( frame->cmdHead );
}

#include <thread>
#include <mutex>
#include <condition_variable>
#include <atomic>

#include "sys/sys_imgui.h"

idCVar r_smp( "r_smp", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL, "run the render back end on its own thread, in parallel with the game and the front end of the next frame" );

static std::thread				renderThread;
static std::mutex				smpMutex;
static std::condition_variable	smpCond;
static bool						smpRunning;
static bool						smpQuit;
static bool						smpBusy;
static bool						smpWantRelease;
static bool						smpRenderOwns;
static frameData_t *			smpPendingFrame;
static int						smpForceSync;
double							r_smpWaitMsec;
double							r_statWaitMsec;
double							r_statFrontMsec;
static std::atomic<long long>	r_statBackUsec;
double							r_statViews;


void R_StatAddBackMsec( double msec ) {
	r_statBackUsec.fetch_add( (long long)( msec * 1000.0 ) );
}

double R_StatBackMsec( void ) {
	return r_statBackUsec.load() * 0.001;
}

static void R_SMP_RenderThread( void ) {
	std::unique_lock<std::mutex> lock( smpMutex );
	while ( 1 ) {
		smpCond.wait( lock, []() { return smpQuit || smpWantRelease || ( smpBusy && smpPendingFrame ); } );
		if ( smpWantRelease || smpQuit ) {
			if ( smpRenderOwns ) {
				GLimp_DeactivateContext();
				smpRenderOwns = false;
				R_SetThreadOwnsGLContext( false );
			}
			smpWantRelease = false;
			smpCond.notify_all();
			if ( smpQuit ) {
				break;
			}
			continue;
		}

		frameData_t *frame = smpPendingFrame;
		smpPendingFrame = NULL;
		lock.unlock();

		if ( !smpRenderOwns ) {
			GLimp_ActivateContext();
			smpRenderOwns = true;
			R_SetThreadOwnsGLContext( true );
		}
		RB_ExecuteFrame( frame );

		lock.lock();
		smpBusy = false;
		smpCond.notify_all();
	}
}

void R_SMP_Init( void ) {
	if ( smpRunning ) {
		return;
	}
	smpQuit = false;
	smpBusy = false;
	smpWantRelease = false;
	smpRenderOwns = false;
	smpPendingFrame = NULL;
	renderThread = std::thread( R_SMP_RenderThread );
	smpRunning = true;
	common->Printf( "render back end thread started\n" );
}

void R_SMP_Shutdown( void ) {
	if ( !smpRunning ) {
		return;
	}
	{
		std::unique_lock<std::mutex> lock( smpMutex );
		smpCond.wait( lock, []() { return !smpBusy; } );
		smpQuit = true;
		smpCond.notify_all();
	}
	renderThread.join();
	smpRunning = false;
	GLimp_ActivateContext();
	R_SetThreadOwnsGLContext( true );
}

void R_SMP_WaitIdle( void ) {
	if ( !smpRunning ) {
		return;
	}
	std::unique_lock<std::mutex> lock( smpMutex );
	smpCond.wait( lock, []() { return !smpBusy; } );
}

void R_SMP_TakeContext( void ) {
	if ( R_ThreadOwnsGLContext() || !smpRunning ) {
		return;
	}
	{
		std::unique_lock<std::mutex> lock( smpMutex );
		smpCond.wait( lock, []() { return !smpBusy; } );
		smpWantRelease = true;
		smpCond.notify_all();
		smpCond.wait( lock, []() { return !smpWantRelease; } );
	}
	GLimp_ActivateContext();
	R_SetThreadOwnsGLContext( true );
}

static bool smpSyncThisFrame;

void R_SMP_SyncThisFrame( void ) {
	smpSyncThisFrame = true;
}

void R_SMP_BeginSync( void ) {
	R_SMP_TakeContext();
	smpForceSync++;
}

void R_SMP_EndSync( void ) {
	smpForceSync--;
}

static bool R_SMP_UseThread( void ) {
	const bool syncThisFrame = smpSyncThisFrame;
	smpSyncThisFrame = false;
	if ( !r_smp.GetBool() || com_editors || smpForceSync > 0 || syncThisFrame || r_showSurfaceInfo.GetBool() || r_showPortals.GetBool() ||
		r_showViewEntitys.GetBool() || r_showOverDraw.GetBool() ) {
		return false;
	}
	if ( globalImages->insideLevelLoad || D3::ImGuiHooks::IsActive() ) {
		return false;
	}
	return true;
}

void R_SMP_ExecuteFrame( void ) {
	const bool useThread = R_SMP_UseThread();
	if ( useThread && !smpRunning ) {
		R_SMP_Init();
	}

	if ( !useThread ) {
		R_SMP_TakeContext();
		RB_ExecuteFrame( frameData );
		return;
	}

	const double waitStart = Sys_MillisecondsPrecise();
	std::unique_lock<std::mutex> lock( smpMutex );
	smpCond.wait( lock, []() { return !smpBusy; } );
	const double waited = Sys_MillisecondsPrecise() - waitStart;
	r_smpWaitMsec += waited;
	r_statWaitMsec += waited;
	if ( R_ThreadOwnsGLContext() ) {
		GLimp_DeactivateContext();
		R_SetThreadOwnsGLContext( false );
	}
	smpPendingFrame = frameData;
	smpBusy = true;
	smpCond.notify_all();
}
