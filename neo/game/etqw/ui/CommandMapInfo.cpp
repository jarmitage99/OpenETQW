#include "etqw/ui/UiPrecompiled.h"
#include "etqw/ui/UiGame.h"
#include "etqw/ui/CommandMapInfo.h"
#include "etqw/EtqwRequirements.h"
#include "etqw/EtqwDisguise.h"
#include "Player.h"

struct etqwFireTeam_t;
etqwFireTeam_t* Etqw_PlayerFireTeam( int clientNum );

extern idCVar g_rotateCommandMap;

static idCVar g_fireteamColor( "g_fireteamColor", "1 1 1 1", CVAR_GAME | CVAR_ARCHIVE | CVAR_PROFILE, "color of fireteam units" );

static const int RM_RADAR = BITT< 0 >::VALUE;

void sdRequirementContainer::Load( const char* requirement ) {
	if ( !*requirement ) {
		return;
	}
	conditions.Append( requirement );
}

bool sdRequirementContainer::Check( idEntity* main, idEntity* other ) const {
	for ( int i = 0; i < conditions.Num(); i++ ) {
		if ( !Etqw_CheckRequirements( conditions[ i ], main, other ) ) {
			return false;
		}
	}
	return true;
}

bool CM_IsInRadar( idEntity* entity, idPlayer* player ) {
	etqwTeamInfo* team = player->etqwGameTeam;
	if ( team ) {
		etqwTeamInfo* localTeam = entity->etqwGameTeam;
		if ( localTeam ) {
			if ( Etqw_JammerCovers( localTeam, entity->GetPhysics()->GetOrigin(), RM_RADAR ) ) {
				return false;
			}
		}

		if ( Etqw_RadarCovers( team, entity->GetPhysics()->GetOrigin(), RM_RADAR ) ) {
			return true;
		}
	}

	return false;
}

bool CM_SendCommandMapInfo( idEntity* entity, idPlayer* player ) {
	if ( player == NULL ) {
		return false;
	}

	if ( entity->spawnArgs.GetBool( "etqw_spotted" ) ) {
		return true;
	}

	int allegiance = Etqw_EntityAllegiance( entity, player );
	if ( allegiance == ETQW_TA_FRIEND ) {
		return true;
	}

	if ( CM_IsInRadar( entity, player ) ) {
		return true;
	}

	return false;
}

void CM_GetRenderViewAxis( idPlayer* player, idMat3& axis ) {
	const renderView_t* view = player->GetRenderView();
	if ( view != NULL ) {
		axis = view->viewaxis;
	} else {
		axis = player->viewAngles.ToMat3();
	}
}

static const idVec4& CM_GetFireteamColor( void ) {
	static idVec4 color;
	color.w = 1.0f;
	sdProperties::sdFromString( color.ToVec3(), g_fireteamColor.GetString() );
	return color;
}

sdCommandMapInfo::sdCommandMapInfo( idEntity* owner, int sort ) {
	_owner = owner;
	_activeNode.SetOwner( this );

	_drawMode			= DM_MATERIAL;
	_colorMode			= CM_NORMAL;
	_scaleMode			= SM_FIXED;
	_positionMode		= PM_ENTITY;

	_material			= NULL;
	_unknownMaterial	= NULL;
	_fireteamMaterial	= NULL;
	_flashMaterial		= NULL;

	_sort				= sort;
	_size				= idVec2( 24, 24 );
	_unknownSize		= idVec2( 10, 10 );
	_color				= colorWhite;
	_angle				= 0.f;
	_sides				= 16;
	_flags				= 0;
	_flagsBackup		= -1;
	_arcAngle			= 0.0f;

	_font				= -1;
	_textScale			= 16.0f;

	_flashEndTime		= 0;

	_shaderParms.SetNum( NUM_SHADER_PARMS );
	for ( int i = 0; i < NUM_SHADER_PARMS; i++ ) {
		_shaderParms[i] = 0.0f;
	}

	_origin.Zero();

	Show();
}

sdCommandMapInfo::~sdCommandMapInfo( void ) {
	FreeFont();
}

void sdCommandMapInfo::FreeFont( void ) {
	if ( _font == -1 ) {
		return;
	}
	deviceContext->FreeFont( _font );
	_font = -1;
}

void sdCommandMapInfo::SetShaderParm( int index, float value ) {
	_shaderParms[ index - 4 ] = value;
}

void sdCommandMapInfo::Show( void ) {
	sdCommandMapInfoManager::GetInstance().SortIntoList( this );
}

void sdCommandMapInfo::Hide( void ) {
	_activeNode.Remove();
}

void sdCommandMapInfo::Flash( const idMaterial* material, int msec, int setFlags ) {
	if ( material != NULL ) {
		_flashMaterial = material;
	} else {
		_flashMaterial = NULL;
	}

	if ( setFlags != -1 ) {
		if ( uiGame.ToGuiTime( gameLocal.time ) > _flashEndTime ) {
			_flagsBackup = _flags;
		}
		_flags = setFlags;
	}

	_flashEndTime = uiGame.ToGuiTime( gameLocal.time ) + msec;
}

void sdCommandMapInfo::GetOrigin( idVec2& out ) const {
	switch ( _positionMode ) {
		case PM_ENTITY: {
			idEntity* owner = _owner;
			if ( owner ) {
				idPlayer* player = owner->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( owner ) : NULL;
				idEntity* remote = player != NULL ? Etqw_PlayerRemoteCamera( player ) : NULL;
				if ( player != NULL && remote != NULL && _flags & CMF_FOLLOWREMOTECAMERAORIGIN && player->GetRenderView() != NULL ) {
					out = player->GetRenderView()->vieworg.ToVec2();
				} else {
					out = owner->GetPhysics()->GetOrigin().ToVec2();
				}
			} else {
				out = vec2_origin;
			}
			return;
		}
	}

	out = _origin;

}

void sdCommandMapInfo::Draw( idPlayer* player, const idVec2& position, const idVec2& screenPos, const idVec2& screenSize, const idVec2& mapScale, bool known, float sizeScale, const idMat2& rotation, float angle_, bool fullSize ) {

	bool flashing = uiGame.ToGuiTime( gameLocal.time ) > _flashEndTime ? false : true;

	if ( !flashing && _flagsBackup != -1 ) {
		_flags = _flagsBackup;
		_flagsBackup = -1;

		if ( !( _flags & CMF_ENEMYONLY ) ) {
			known = false;
		}
	}

	if ( _flags & CMF_TEAMONLY ) {
		if ( Etqw_EntityAllegiance( player, _owner ) != ETQW_TA_FRIEND ) {
			return;
		}
	}

	bool sameFireTeam = false;
	if ( _owner.IsValid() ) {
		if ( player != NULL ) {
			idPlayer* playerOwner = GetOwner()->IsType( idPlayer::Type ) ? static_cast< idPlayer* >( GetOwner() ) : NULL;
			if ( playerOwner != NULL ) {
				etqwFireTeam_t* localFireTeam = Etqw_PlayerFireTeam( player->entityNumber );

				etqwFireTeam_t* myFireTeam;
				idPlayer* disguiseEntity = Etqw_PlayerDisguiseClient( playerOwner );
				if ( playerOwner->etqwGameTeam == player->etqwGameTeam || !Etqw_PlayerIsDisguised( playerOwner ) || disguiseEntity == NULL ) {
					myFireTeam = Etqw_PlayerFireTeam( playerOwner->entityNumber );
				} else {
					myFireTeam = Etqw_PlayerFireTeam( disguiseEntity->entityNumber );
				}

				if ( localFireTeam != NULL && myFireTeam == localFireTeam ) {
					sameFireTeam = true;
				}
			}
		}
	}

	if ( !sameFireTeam && IsFireTeamOnly() ) {
		return;
	}

	if ( sameFireTeam && IsFireTeamKnown() ) {
		known = true;
	}

	if ( _flags & CMF_ONLYSHOWKNOWN ) {
		if ( !known ) {
			return;
		}
	}

	const idMaterial* material;
	if ( !flashing || _flashMaterial == NULL ) {
		if ( known || _flags & CMF_ALWAYSKNOWN ) {
			material = sameFireTeam && _fireteamMaterial != NULL ? _fireteamMaterial : _material;
		} else {
			material = _unknownMaterial;
		}
	} else {
		material = _flashMaterial;
	}

	static idVec4 drawColor;
	switch ( _colorMode ) {
		case CM_FRIENDLY:
			if ( player == NULL || !player->etqwGameTeam ) {
				drawColor = UI_ColorForAllegiance( ETQW_TA_NEUTRAL );
			} else {
				if ( _flags & CMF_FIRETEAMCOLORING && sameFireTeam ) {
					drawColor = CM_GetFireteamColor();
				} else {
					drawColor = UI_ColorForAllegiance( ETQW_TA_FRIEND );
				}
			}
			break;
		default:
		case CM_NORMAL:
			drawColor = _color;
			break;
		case CM_ALLEGIANCE:
			if ( _flags & CMF_FIRETEAMCOLORING && sameFireTeam ) {
				drawColor = CM_GetFireteamColor();
			} else {
				drawColor = UI_ColorForAllegiance( Etqw_EntityAllegiance( _owner, player ) );
			}
			break;
	}

	if ( flashing ) {
		drawColor.w = idMath::Cos( uiGame.ToGuiTime( gameLocal.time ) * 0.02f ) * 0.5f + 0.5f;
	}

	idVec2 drawSize = known ? _size : _unknownSize;

	switch ( _scaleMode ) {
		case SM_WORLD:
			drawSize.x *= ( screenSize.x * mapScale.x );
			drawSize.y *= ( screenSize.y * mapScale.y );
			break;
		default:
			drawSize *= sizeScale;
			break;
	}

	idVec2 drawPos = position;

	switch ( _positionMode ) {
		case PM_ENTITY: {
			drawPos += _origin;
			break;
		}
	}

	deviceContext->SetRegisters( _shaderParms.Begin() );

	switch ( _drawMode ) {
		case DM_CIRCLE:
			if ( material != NULL ) {
				deviceContext->DrawCircleMaterialMasked( drawPos[ 0 ], drawPos[ 1 ], drawSize, _sides, vec4_zero, material, drawColor, 0.0f, screenPos[ 0 ], screenPos[ 1 ], screenSize.x, screenSize.y );
			}
			break;
		case DM_MATERIAL: {
			if ( material != NULL ) {
				idVec2 _drawPos = drawPos - idVec2( drawSize.x * 0.5f, drawSize.y * 0.5f );

				float u0 = (_drawPos[ 0 ] - screenPos[ 0 ]) / screenSize.x;
				float v0 = (_drawPos[ 1 ] - screenPos[ 1 ]) / screenSize.y;
				float u1 = (_drawPos[ 0 ] + drawSize.x - screenPos[ 0 ]) / screenSize.x;
				float v1 = (_drawPos[ 1 ] + drawSize.y - screenPos[ 1 ]) / screenSize.y;
				if( g_rotateCommandMap.GetBool() && !fullSize && _scaleMode == SM_WORLD ) {

					deviceContext->DrawMaskedMaterial(_drawPos[ 0 ], _drawPos[ 1 ], drawSize.x, drawSize.y, u0, v0, u1, v1, material, drawColor, 1.f, 1.f, 0.f, 0.f, angle_ );
				} else {
					deviceContext->DrawMaskedMaterial( _drawPos[ 0 ], _drawPos[ 1 ], drawSize.x, drawSize.y, u0, v0, u1, v1, material, drawColor );

				}
				if ( _flags & CMF_DROPSHADOW ) {
					deviceContext->DrawMaterial( _drawPos[ 0 ] + 1.0f, _drawPos[ 1 ] + 1.0f, drawSize.x, drawSize.y, material, colorBlack );
				}
			}
			break;
		}
		case DM_ROTATED_MATERIAL: {
			if ( material != NULL ) {
				float angle = 270.f;
				if ( _flags & CMF_FOLLOWROTATION ) {
					idPlayer* localPlayer = gameLocal.GetLocalPlayer();
					if ( localPlayer != NULL ) {
						if ( localPlayer == _owner ) {
							if( !g_rotateCommandMap.GetBool() || fullSize ) {
								idMat3 pAxis;
								if ( _flags & CMF_PLAYERROTATIONONLY && Etqw_PlayerRemoteCamera( localPlayer ) != NULL ) {
									pAxis = player->viewAxis;
								} else {
									CM_GetRenderViewAxis( localPlayer, pAxis );
								}
								angle = -pAxis.ToAngles().yaw;
							} else {
								angle = 270.0f;
							}
						} else {
							if( !g_rotateCommandMap.GetBool() || fullSize ) {
								angle = -_owner->GetRenderEntity()->axis.ToAngles().yaw;
							} else {
								idMat3 pAxis;
								if ( _flags & CMF_PLAYERROTATIONONLY && Etqw_PlayerRemoteCamera( localPlayer ) != NULL ) {
									pAxis = localPlayer->viewAxis;
								} else {
									CM_GetRenderViewAxis( localPlayer, pAxis );
								}
								angle = -_owner->GetRenderEntity()->axis.ToAngles().yaw + pAxis.ToAngles().yaw - 90.0f;
							}
						}
					}
				} else {
					angle = _angle;
				}
				float u0 = (drawPos[ 0 ] - screenPos[ 0 ]) / screenSize.x;
				float v0 = (drawPos[ 1 ] - screenPos[ 1 ]) / screenSize.y;
				float u1 = (drawPos[ 0 ] + drawSize.x - screenPos[ 0 ]) / screenSize.x;
				float v1 = (drawPos[ 1 ] + drawSize.y - screenPos[ 1 ]) / screenSize.y;
				idVec2 _drawPos = drawPos - idVec2( drawSize.x * 0.5f, drawSize.y * 0.5f );
				deviceContext->DrawMaskedMaterial(_drawPos[ 0 ], _drawPos[ 1 ], drawSize.x, drawSize.y, u0, v0, u1, v1, material, drawColor, 1.f, 1.f, 0.f, 0.f, angle );

			}
			break;
		}
		case DM_ARC:
			if ( material != NULL ) {
				float angle = 270.f;
				if ( _flags & CMF_FOLLOWROTATION ) {
					idPlayer* localPlayer = gameLocal.GetLocalPlayer();
					if ( localPlayer != NULL ) {
						if ( _owner == localPlayer ) {
							if( !g_rotateCommandMap.GetBool() || fullSize ) {
								idMat3 pAxis;
								if ( _flags & CMF_PLAYERROTATIONONLY && Etqw_PlayerRemoteCamera( localPlayer ) != NULL ) {
									pAxis = localPlayer->viewAxis;
								} else {
									CM_GetRenderViewAxis( localPlayer, pAxis );
								}
								angle = -pAxis.ToAngles().yaw;
							} else {
								angle = 270.0f;
							}
						} else {
							if( !g_rotateCommandMap.GetBool() || fullSize ) {
								angle = -_owner->GetRenderEntity()->axis.ToAngles().yaw;
							} else {
								idMat3 pAxis;
								if ( _flags & CMF_PLAYERROTATIONONLY && Etqw_PlayerRemoteCamera( localPlayer ) != NULL ) {
									pAxis = player->viewAxis;
								} else {
									CM_GetRenderViewAxis( localPlayer, pAxis );
								}
								angle = -_owner->GetRenderEntity()->axis.ToAngles().yaw + pAxis.ToAngles().yaw - 90.0f;
							}
						}
					}
				} else {
					angle = _angle;
				}

				deviceContext->DrawFilledArcMasked( drawPos[ 0 ], drawPos[ 1 ], drawSize.x, _sides, _arcAngle / 360.0f,
					drawColor,
					screenPos[ 0 ], screenPos[ 1 ], screenSize.x, screenSize.y,
					angle + ( _arcAngle / 2.0f ), material );
			}
			break;
		case DM_TEXT:
			deviceContext->SetColor( drawColor );
			deviceContext->SetFont( _font );
			deviceContext->SetFontSize( _textScale );
			deviceContext->DrawText( _text.c_str(), sdBounds2D( drawPos, drawPos ), DTF_CENTER | DTF_VCENTER | DTF_SINGLELINE | DTF_NOCLIPPING );
			break;
		case DM_CROSSHAIR:
			if ( material != NULL ) {
				float scale = 2.0f;
				idVec2 stPos( ( drawPos.x - ( drawSize.x * 0.5f * 1.0f / scale ) - screenPos.x ) / screenSize.x, ( drawPos.y - ( drawSize.y * 0.5f * 1.0f / scale ) - screenPos.y ) / screenSize.y );

				float totalX = screenSize.x / drawSize.x * scale;
				float totalY = screenSize.y / drawSize.y * scale;

				float minX = ( totalX * -stPos.x ) / 10.0f;
				float maxX = ( totalX * ( 1.0f - stPos.x ) )  / 10.0f;

				float minY = ( totalY * -stPos.y )  / 10.0f;
				float maxY = ( totalY * ( 1.0f - stPos.y ) )  / 10.0f;

				sdWinding2D w;
				w.AddPoint( screenPos.x,					screenPos.y,				minX, minY );
				w.AddPoint( screenPos.x + screenSize.x,		screenPos.y,				maxX, minY );
				w.AddPoint( screenPos.x + screenSize.x,		screenPos.y + screenSize.y, maxX, maxY );
				w.AddPoint( screenPos.x,					screenPos.y + screenSize.y, minX, maxY );

				deviceContext->SetColor( drawColor );
				deviceContext->DrawClippedWinding( w, _material );
			}
	}

}

void sdCommandMapInfoManagerLocal::Init( void ) {
	commandMapIcons.AssureSize( MAX_ICONS, NULL );
}

qhandle_t sdCommandMapInfoManagerLocal::Alloc( idEntity* owner, int sort ) {
	for ( int i = 0; i < commandMapIcons.Num(); i++ ) {
		if ( commandMapIcons[ i ] == NULL ) {
			commandMapIcons[ i ] = new sdCommandMapInfo( owner, sort );
			return i;
		}
	}

	return -1;
}

void sdCommandMapInfoManagerLocal::SortIntoList( sdCommandMapInfo* info ) {
	int localSort = info->GetSort();

	info->GetActiveNode().Remove();

	sdCommandMapInfo* other;
	for ( other = activeIcons.Next(); other; other = other->GetActiveNode().Next() ) {
		if ( localSort >= other->GetSort() ) {
			info->GetActiveNode().InsertBefore( other->GetActiveNode() );
			return;
		}
	}

	info->GetActiveNode().AddToEnd( activeIcons );
}

void sdCommandMapInfoManagerLocal::Free( qhandle_t handle ) {
	if ( GetInfo( handle ) == NULL ) {
		return;
	}

	delete commandMapIcons[ handle ];
	commandMapIcons[ handle ] = NULL;
}

void sdCommandMapInfoManagerLocal::Clear( void ) {
	commandMapIcons.DeleteContents( false );
}
