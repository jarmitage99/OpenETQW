#ifndef __ETQW_UI_COMMANDMAPPOST_H__
#define __ETQW_UI_COMMANDMAPPOST_H__

class sdUserInterfaceLocal;
class sdUIWindow;

class sdCommandMapPlayZone {
public:
	const idVec2&				GetSize( void ) const { return _size; }
	const sdBounds2D&			GetBounds( void ) const { return _bounds; }
	const idMaterial*			GetCommandMapMaterial( void ) const { return _commandmapMaterial; }

	void						Set( const idBounds& bounds, const char* commandMap );

private:
	idVec2						_size;
	sdBounds2D					_bounds;
	const idMaterial*			_commandmapMaterial;
};

class sdCommandMapPost {
public:
	static void					WorldToMapTransform( const idVec2& inverseSize, idVec2& coords, const idVec2& cameraPosition, const idVec2& screenExtents );
	static void					ClampMapCamera( const idVec2& org, const idVec2& size, idVec2& cameraPosition, const sdBounds2D& bounds );
	static void					DrawLocalPlayerCommandMapInfo( sdUserInterfaceLocal* ui, float x, float y, float w, float h );
	static bool					HandleLocalPlayerCommandMapInput( sdUIWindow* window, const sdSysEvent* event );
	static void					DrawLocalPlayerCommandMapInfo( sdUserInterfaceLocal* ui, float x, float y, float w, float h, const idVec2& offset );
	static void					DrawLocalPlayerCommandMapInfo_Icons( sdUserInterfaceLocal* ui, float x, float y, float w, float h );

private:
	static const sdCommandMapPlayZone*	GetPlayZone( sdUserInterfaceLocal* ui, const idVec3& worldPos );
};

#endif
