#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/DeviceContext.h"
#include "etqw/ui/UiMain.h"
#include "etqw/ui/UiGame.h"
#include "renderer/Model.h"
#include "renderer/Material.h"

class sdSurfaceGui : public idUserInterface {
public:
							sdSurfaceGui( idEntity* entity, int guiNum, const char* name, guiHandle_t handle );
	virtual					~sdSurfaceGui( void );

	virtual const char*		Name() const { return name.c_str(); }
	virtual const char*		Comment() const { return ""; }
	virtual bool			IsInteractive() const { return false; }
	virtual bool			IsUniqued() const { return true; }
	virtual void			SetUniqued( bool b ) {}
	virtual bool			InitFromFile( const char* qpath, bool rebuild = true, bool cache = true ) { return false; }
	virtual const char*		HandleEvent( const sysEvent_t* event, int time, bool* updateVisuals = NULL ) { return ""; }
	virtual void			HandleNamedEvent( const char* eventName ) {}
	virtual void			Redraw( int time );
	virtual void			DrawCursor() {}
	virtual const idDict&	State() const { return state; }
	virtual void			DeleteStateVar( const char* varName ) {}
	virtual void			SetStateString( const char* varName, const char* value ) {}
	virtual void			SetStateBool( const char* varName, const bool value ) {}
	virtual void			SetStateInt( const char* varName, const int value ) {}
	virtual void			SetStateFloat( const char* varName, const float value ) {}
	virtual const char*		GetStateString( const char* varName, const char* defaultString = "" ) const { return state.GetString( varName, defaultString ); }
	virtual bool			GetStateBool( const char* varName, const char* defaultString = "0" ) const { return state.GetBool( varName, defaultString ); }
	virtual int				GetStateInt( const char* varName, const char* defaultString = "0" ) const { return state.GetInt( varName, defaultString ); }
	virtual float			GetStateFloat( const char* varName, const char* defaultString = "0" ) const { return state.GetFloat( varName, defaultString ); }
	virtual void			StateChanged( int time, bool redraw = false ) {}
	virtual const char*		Activate( bool activate, int time ) { return ""; }
	virtual void			Trigger( int time ) {}
	virtual void			ReadFromDemoFile( idDemoFile* f ) {}
	virtual void			WriteToDemoFile( idDemoFile* f ) {}
	virtual bool			WriteToSaveGame( idFile* savefile ) const { return false; }
	virtual bool			ReadFromSaveGame( idFile* savefile ) { return false; }
	virtual void			SetKeyBindingNames( void ) {}
	virtual void			SetCursor( float x, float y ) {}
	virtual float			CursorX() { return 0.0f; }
	virtual float			CursorY() { return 0.0f; }

	idEntity*				entity;
	int						guiNum;
	idStr					name;
	guiHandle_t				handle;
	idDict					state;
};

static idList< sdSurfaceGui* > surfaceGuis;

sdSurfaceGui::sdSurfaceGui( idEntity* entity, int guiNum, const char* name, guiHandle_t handle ) {
	this->entity = entity;
	this->guiNum = guiNum;
	this->name = name;
	this->handle = handle;
}

sdSurfaceGui::~sdSurfaceGui( void ) {
	uiGame.FreeUserInterface( handle );
}

void sdSurfaceGui::Redraw( int time ) {
	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( handle );
	if ( ui == NULL ) {
		return;
	}
	deviceContext->BeginEmitToCurrentView( mat4_identity.ToFloatPtr(), 0, false );
	ui->Draw();
	deviceContext->End();
}

static bool ModelHasGuiSurface( const idRenderModel* model, int guiNum ) {
	if ( model == NULL || model->IsDynamicModel() != DM_STATIC ) {
		return true;
	}
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const idMaterial* shader = model->Surface( i )->shader;
		if ( shader != NULL && shader->GetEntityGui() == guiNum + 1 ) {
			return true;
		}
	}
	return false;
}

bool Etqw_UIIsRetailGui( const char* name ) {
	return name[ 0 ] != '\0' && declHolder.declGUIType[ name ] != NULL;
}

idUserInterface* Etqw_UIAllocSurfaceGui( idEntity* entity, int guiNum, const char* name, const char* theme ) {
	if ( cvarSystem->GetCVarInteger( "net_serverDedicated" ) != 0 || !Etqw_UIIsRetailGui( name ) ) {
		return NULL;
	}
	if ( !ModelHasGuiSurface( entity->GetRenderEntity()->hModel, guiNum ) ) {
		return NULL;
	}
	guiHandle_t handle = uiGame.LoadUserInterface( name, true, false, theme );
	sdUserInterfaceLocal* ui = uiGame.GetUserInterface( handle );
	if ( ui == NULL ) {
		return NULL;
	}
	ui->SetEntity( entity );
	ui->Activate();
	sdSurfaceGui* gui = new sdSurfaceGui( entity, guiNum, name, handle );
	surfaceGuis.Append( gui );
	return gui;
}

void Etqw_UISpawnSurfaceGuis( idEntity* entity ) {
	renderEntity_t* renderEntity = entity->GetRenderEntity();
	for ( int i = 0; i < MAX_RENDERENTITY_GUI; i++ ) {
		if ( renderEntity->gui[ i ] != NULL ) {
			continue;
		}
		const char* name = entity->spawnArgs.GetString( i == 0 ? "gui" : va( "gui%d", i + 1 ) );
		const char* theme = entity->spawnArgs.GetString( i == 0 ? "gui_theme" : va( "gui%d_theme", i + 1 ), "default" );
		renderEntity->gui[ i ] = Etqw_UIAllocSurfaceGui( entity, i, name, theme );
	}
}

static int FindSurfaceGui( const idUserInterface* gui ) {
	for ( int i = 0; i < surfaceGuis.Num(); i++ ) {
		if ( surfaceGuis[ i ] == gui ) {
			return i;
		}
	}
	return -1;
}

void Etqw_UIFreeSurfaceGuis( idEntity* entity ) {
	renderEntity_t* renderEntity = entity->GetRenderEntity();
	bool freed = false;
	for ( int i = 0; i < MAX_RENDERENTITY_GUI; i++ ) {
		int index = FindSurfaceGui( renderEntity->gui[ i ] );
		if ( index < 0 ) {
			continue;
		}
		delete surfaceGuis[ index ];
		surfaceGuis.RemoveIndex( index );
		renderEntity->gui[ i ] = NULL;
		freed = true;
	}
	if ( freed && entity->GetModelDefHandle() != -1 && renderEntity->hModel != NULL ) {
		gameRenderWorld->UpdateEntityDef( entity->GetModelDefHandle(), renderEntity );
	}
}

int Etqw_UISurfaceGuiHandle( const idEntity* entity, int guiNum ) {
	for ( int i = 0; i < surfaceGuis.Num(); i++ ) {
		if ( surfaceGuis[ i ]->entity == entity && surfaceGuis[ i ]->guiNum == guiNum ) {
			return static_cast< int >( surfaceGuis[ i ]->handle );
		}
	}
	return 0;
}
