#ifndef	__ETQW_UI_PLAYERICON_H__
#define	__ETQW_UI_PLAYERICON_H__


class idPlayer;
class sdWorldToScreenConverter;

struct iconInfo_t {
	iconInfo_t() : size( 0.f, 0.f ), material( NULL ), color( 0.f, 0.f, 0.f, 0.f ) {
	}

	idVec2 size;
	const idMaterial* material;
	idVec4 color;
};

class sdPlayerDisplayIcon {
public:
	typedef sdPlayerDisplayIcon* sdPlayerDisplayIconPtr;
	static int SortByDistance( const sdPlayerDisplayIconPtr* a, const sdPlayerDisplayIconPtr* b ) {
		return ( ( *b )->distance - ( *a )->distance ) > 0.0f ? 1 : -1;
	}

	iconInfo_t			icon;
	iconInfo_t			arrowIcon;
	iconInfo_t			offScreenIcon;

	idVec2				origin;
	float				distance;

	idPlayer*			player;

	const static int	MAX_PLAYER_ICONS = 64;
};

class sdPlayerDisplayIconList : public idStaticList< sdPlayerDisplayIcon, sdPlayerDisplayIcon::MAX_PLAYER_ICONS > {
public:
};

class sdPlayerDisplayIconPtrList : public idStaticList< sdPlayerDisplayIcon*, sdPlayerDisplayIcon::MAX_PLAYER_ICONS > {
public:
};

class sdPlayerIconSet {
public:
	static void					GetPosition( idPlayer *player, jointHandle_t joint, float offset, idVec3& origin );
};

#endif
