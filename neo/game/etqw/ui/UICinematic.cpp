#include "etqw/ui/UiPrecompiled.h"

#include "etqw/ui/UserInterfaceManager.h"
#include "etqw/ui/UIWindow.h"
#include "etqw/ui/UserInterfaceLocal.h"
#include "etqw/ui/UICinematic.h"

SD_UI_IMPLEMENT_CLASS( sdUICinematic, sdUIWindow )

sdUICinematic::sdUICinematic() :
	active( 0.0f ),
	looping( 0.0f ),
	soundShader( NULL ),
	sw( NULL ),
	soundEmitter( NULL ) {

	scriptState.GetProperties().RegisterProperty( "soundShader", soundShaderName );
	scriptState.GetProperties().RegisterProperty( "active", active );
	scriptState.GetProperties().RegisterProperty( "looping", looping );

	UI_ADD_STR_CALLBACK( soundShaderName, sdUICinematic, OnSoundShaderChanged )
	UI_ADD_FLOAT_CALLBACK( active, sdUICinematic, OnActiveChanged )
}

sdUICinematic::~sdUICinematic() {
	if ( soundEmitter != NULL ) {
		soundEmitter->Free( true );
		soundEmitter = NULL;
	}
}

void sdUICinematic::DrawLocal() {
	if( !PreDraw() ) {
		return;
	}

	if ( active == 1.0f && ( soundEmitter == NULL || !soundEmitter->CurrentlyPlaying() ) ) {
		active = 0.0f;
	}

	if ( soundEmitter == NULL ) {
		PostDraw();
		return;
	}

	int handle;
	uiMaterialCache_t::Iterator iter = GetUI()->FindCachedMaterial( va( "%p_mat", this ), handle );

	if( !GetUI()->IsValidMaterial( iter ) ) {
		PostDraw();
		return;
	}

	uiCachedMaterial_t& cached = *iter->second;

	deviceContext->SetColor( backColor );
	deviceContext->DrawCinematic( cachedClientRect.x, cachedClientRect.y, cachedClientRect.z, cachedClientRect.w,
									0.0f, 0.0f, 1.0f, 1.0f,
									cached.material.material, soundEmitter, rotation );

	PostDraw();
}

void sdUICinematic::OnSoundShaderChanged( const idStr& oldValue, const idStr& newValue ) {
	if ( active != 0.0f ) {
		active = 0.0f;
	}

	soundShader = declHolder.FindSoundShader( GetUI()->GetSound( newValue.c_str() ) );
	if ( soundShader != NULL && soundShader->GetState() == DS_DEFAULTED ) {
		soundShader = NULL;
	}
}

void sdUICinematic::OnActiveChanged( const float oldValue, const float newValue ) {
	if ( newValue == 1.0f && oldValue == 0.0f ) {
		if ( sw == NULL ) {
			sw = soundSystem->GetPlayingSoundWorld();

			if ( sw == NULL ) {
				return;
			}

			soundEmitter = sw->AllocSoundEmitter();

			int shaderFlags = 0;
			if ( looping > 0.0f ) {
				shaderFlags |= SSF_LOOPING;
			}

			soundEmitter->StartSound( soundShader, SND_ANY, 0, 0.0f, shaderFlags );
		}
	} else if ( newValue == 0.0f && oldValue == 1.0f ) {
		if ( sw == NULL ) {
			return;
		}

		if ( soundEmitter != NULL ) {
			soundEmitter->Free( true );
			soundEmitter = NULL;
		}

        sw = NULL;
	}
}
