#include "etqw/ui/UiLib.h"

const sdColor3	sdColor3::black		= sdColor3( 0.00f, 0.00f, 0.00f );
const sdColor3	sdColor3::white		= sdColor3( 1.00f, 1.00f, 1.00f );
const sdColor3	sdColor3::red		= sdColor3( 1.00f, 0.00f, 0.00f );
const sdColor3	sdColor3::green		= sdColor3( 0.00f, 1.00f, 0.00f );
const sdColor3	sdColor3::blue		= sdColor3( 0.00f, 0.00f, 1.00f );
const sdColor3	sdColor3::yellow	= sdColor3( 1.00f, 1.00f, 0.00f );
const sdColor3	sdColor3::magenta	= sdColor3( 1.00f, 0.00f, 1.00f );
const sdColor3	sdColor3::cyan		= sdColor3( 0.00f, 1.00f, 1.00f );
const sdColor3	sdColor3::orange	= sdColor3( 1.00f, 0.50f, 0.00f );
const sdColor3	sdColor3::purple	= sdColor3( 0.60f, 0.00f, 0.60f );
const sdColor3	sdColor3::pink		= sdColor3( 0.73f, 0.40f, 0.48f );
const sdColor3	sdColor3::brown		= sdColor3( 0.40f, 0.35f, 0.08f );
const sdColor3	sdColor3::ltGrey	= sdColor3( 0.75f, 0.75f, 0.75f );
const sdColor3	sdColor3::mdGrey	= sdColor3( 0.50f, 0.50f, 0.50f );
const sdColor3	sdColor3::dkGrey	= sdColor3( 0.25f, 0.25f, 0.25f );
const sdColor3	sdColor3::ltBlue	= sdColor3( 0.40f, 0.70f, 1.00f );
const sdColor3	sdColor3::dkRed		= sdColor3( 0.70f, 0.00f, 0.00f );

const char* sdColor3::ToString( int precision ) const {
	return idStr::FloatArrayToString( ToFloatPtr(), GetDimension(), precision );
}

const sdColor4	sdColor4::black		= sdColor4( 0.00f, 0.00f, 0.00f, 1.00f );
const sdColor4	sdColor4::white		= sdColor4( 1.00f, 1.00f, 1.00f, 1.00f );
const sdColor4	sdColor4::red		= sdColor4( 1.00f, 0.00f, 0.00f, 1.00f );
const sdColor4	sdColor4::green		= sdColor4( 0.00f, 1.00f, 0.00f, 1.00f );
const sdColor4	sdColor4::blue		= sdColor4( 0.00f, 0.00f, 1.00f, 1.00f );
const sdColor4	sdColor4::yellow	= sdColor4( 1.00f, 1.00f, 0.00f, 1.00f );
const sdColor4	sdColor4::magenta	= sdColor4( 1.00f, 0.00f, 1.00f, 1.00f );
const sdColor4	sdColor4::cyan		= sdColor4( 0.00f, 1.00f, 1.00f, 1.00f );
const sdColor4	sdColor4::orange	= sdColor4( 1.00f, 0.50f, 0.00f, 1.00f );
const sdColor4	sdColor4::purple	= sdColor4( 0.60f, 0.00f, 0.60f, 1.00f );
const sdColor4	sdColor4::pink		= sdColor4( 0.73f, 0.40f, 0.48f, 1.00f );
const sdColor4	sdColor4::brown		= sdColor4( 0.40f, 0.35f, 0.08f, 1.00f );
const sdColor4	sdColor4::ltGrey	= sdColor4( 0.75f, 0.75f, 0.75f, 1.00f );
const sdColor4	sdColor4::mdGrey	= sdColor4( 0.50f, 0.50f, 0.50f, 1.00f );
const sdColor4	sdColor4::dkGrey	= sdColor4( 0.25f, 0.25f, 0.25f, 1.00f );
const sdColor4	sdColor4::ltBlue	= sdColor4( 0.40f, 0.70f, 1.00f, 1.00f );
const sdColor4	sdColor4::dkRed		= sdColor4( 0.70f, 0.00f, 0.00f, 1.00f );

const char* sdColor4::ToString( int precision ) const {
	return idStr::FloatArrayToString( ToFloatPtr(), GetDimension(), precision );
}
