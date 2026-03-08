#ifndef __ETQW_UI_UICAMERAMD5_H__
#define __ETQW_UI_UICAMERAMD5_H__

#include "Camera.h"

class idCamera_MD5 {
public:
							idCamera_MD5();
							~idCamera_MD5();

	bool					LoadAnim( const char* filename );

	int						GetStartTime() const { return starttime; }

	void					SetOffset( const idVec3& offset )	{ this->offset = offset; }
    void					SetCycle( int cycle )				{ this->cycle = cycle; }
	void					SetStartTime( int starttime )		{ this->starttime = starttime; }

	bool					Evaluate( idVec3& origin, idMat3& axis, float& fov, int time );

private:
	idVec3					offset;
	int						frameRate;
	int						cycle;
	int						starttime;
	idList<int>				cameraCuts;
	idList<cameraFrame_t>	camera;
};

#endif
