#include "FFGLFeedbackFractalSlit.h"
#include <algorithm>
#include <cmath>
using namespace ffglex;

enum ParamType : FFUInt32
{
	PT_FEEDBACK,
	PT_ZOOM,
	PT_ROTATION,
	PT_XOFFSET,
	PT_YOFFSET,
	PT_DECAY,
	PT_COLOR_PERSIST,
	PT_FRACTAL_DEPTH,
	PT_FRACTAL_ZOOM,
	PT_FRACTAL_MODE,
	PT_JULIA_X,
	PT_JULIA_Y,
	PT_SLIT_WIDTH,
	PT_SCAN_DIRECTION,
	PT_SCAN_SPEED,
	PT_TIME_OFFSET,
	PT_BLEND,
	PT_FREEZE,
	PT_CLEAR
};

static const int kMaxFractalIterations = 16;

static CFFGLPluginInfo PluginInfo(
	PluginFactory< FeedbackFractalSlit >,// Create method
	"FFSL",                              // Plugin unique ID of maximum length 4.
	"Feedback Fractal Slit",             // Plugin name
	2,                                   // API major version number
	1,                                   // API minor version number
	1,                                   // Plugin major version number
	0,                                   // Plugin minor version number
	FF_EFFECT,                           // Plugin type
	"Video feedback + Mandelbrot/Julia fractal + slit scanner",// Description
	"Feedback Fractal Slit"              // About
);

static const char kVertexShader[] = R"(#version 410 core
layout( location = 0 ) in vec4 vPosition;
layout( location = 1 ) in vec2 vUV;
out vec2 uv;
void main()
{
	gl_Position = vPosition;
	uv = vUV;
}
)";

// ---------------------------------------------------------------------------------------------
// Update pass: fractal + feedback transform + slit injection. Output is premultiplied RGBA.
// ---------------------------------------------------------------------------------------------
static const char kUpdateFragmentShader[] = R"(#version 410 core
#define FRACTAL_MAX 16

uniform sampler2D InputTexture;
uniform sampler2D FeedbackTexture;
uniform vec2  MaxUV;        // used portion of the host's input texture
uniform float Aspect;

// feedback (all values already scaled for this frame's duration on the CPU)
uniform float Retain;       // how much of the previous frame is kept (0..1)
uniform float Fade;         // multiplicative decay for this frame
uniform float ColorKeep;    // 1 = colors persist, <1 = drift to grey
uniform float ZoomF;        // >1 magnifies
uniform vec2  CosSin;       // rotation
uniform vec2  Offset;       // in UV units

// fractal
uniform int   FractalDepth; // 0 = off
uniform float FractalZoom;
uniform int   FractalMode;  // 0 = Mandelbrot, 1 = Julia
uniform vec2  JuliaC;

// slit
uniform float SlitHalf;     // half width in UV units, 0 = off
uniform float ScanPos;      // 0..1
uniform int   ScanVertical; // 0 = slit sweeps along X, 1 = along Y

in vec2 uv;
out vec4 fragColor;

vec4 sampleInput( vec2 u )
{
	// mirrored repeat keeps fractal orbits that leave the frame looking intentional instead of smeared
	vec2 t = 1.0 - abs( mod( u, 2.0 ) - 1.0 );
	t = clamp( t, vec2( 0.0005 ), vec2( 0.9995 ) );
	return texture( InputTexture, t * MaxUV );
}

vec4 fractalSource( vec2 u )
{
	if( FractalDepth <= 0 )
		return sampleInput( u );

	vec2 p = ( u - 0.5 ) * vec2( Aspect, 1.0 ) * ( 3.2 / FractalZoom );
	vec2 z, c;
	if( FractalMode == 0 )
	{
		p += vec2( -0.5, 0.0 );
		z = vec2( 0.0 );
		c = p;
	}
	else
	{
		z = p;
		c = JuliaC;
	}

	vec4 acc = vec4( 0.0 );
	float wsum = 0.0;
	float esc = float( FractalDepth );
	for( int i = 0; i < FRACTAL_MAX; ++i )
	{
		if( i >= FractalDepth )
			break;
		z = vec2( z.x * z.x - z.y * z.y, 2.0 * z.x * z.y ) + c;
		float r2 = dot( z, z );
		if( r2 > 256.0 )
		{
			esc = float( i ) + 1.0 - log2( max( log2( r2 ) * 0.5, 1e-4 ) );//smooth escape count
			break;
		}
		float w = 1.0 / ( 1.0 + 0.35 * float( i ) );
		acc += sampleInput( z * 0.25 + 0.5 ) * w;//the orbit re-samples the incoming frame
		wsum += w;
	}

	vec4 col = wsum > 0.0 ? acc / wsum : sampleInput( u );
	float s = clamp( esc / float( FractalDepth ), 0.0, 1.0 );
	col.rgb *= mix( 0.45, 1.0, pow( s, 0.6 ) );//darken the escaping exterior so the set's structure reads
	return col;
}

void main()
{
	vec4 live = fractalSource( uv );

	// previous frame, transformed around the centre (aspect-correct so rotation doesn't shear)
	vec2 p = ( uv - 0.5 ) * vec2( Aspect, 1.0 );
	vec2 q = vec2( p.x * CosSin.x - p.y * CosSin.y, p.x * CosSin.y + p.y * CosSin.x ) / ZoomF;
	vec2 fuv = q / vec2( Aspect, 1.0 ) + 0.5 - Offset;
	float inside = step( 0.0, fuv.x ) * step( fuv.x, 1.0 ) * step( 0.0, fuv.y ) * step( fuv.y, 1.0 );

	vec4 prev = texture( FeedbackTexture, fuv ) * Fade;
	float luma = dot( prev.rgb, vec3( 0.2126, 0.7152, 0.0722 ) );
	prev.rgb = mix( vec3( luma ), prev.rgb, ColorKeep );

	vec4 fb = mix( live, prev, Retain * inside );

	// slit: re-injects crisp live (fractal) video along a moving line, leaving a trail in the buffer
	float mask = 0.0;
	if( SlitHalf > 0.0 )
	{
		float axis = ScanVertical == 1 ? uv.y : uv.x;
		float d = abs( axis - ScanPos );
		d = min( d, 1.0 - d );//wraps around the frame edge
		mask = 1.0 - smoothstep( SlitHalf * 0.5, SlitHalf, d );
	}

	fragColor = clamp( mix( fb, live, mask ), 0.0, 1.0 );
}
)";

// ---------------------------------------------------------------------------------------------
// Present pass: dry/wet mix of the original input and the accumulated buffer.
// ---------------------------------------------------------------------------------------------
static const char kPresentFragmentShader[] = R"(#version 410 core
uniform sampler2D InputTexture;
uniform sampler2D BufferTexture;
uniform vec2  MaxUV;
uniform float Blend;

in vec2 uv;
out vec4 fragColor;

void main()
{
	vec4 src = texture( InputTexture, uv * MaxUV );
	vec4 buf = texture( BufferTexture, uv );
	fragColor = mix( src, buf, Blend );
}
)";

FeedbackFractalSlit::FeedbackFractalSlit() :
	readIndex( 0 ),
	needsClear( true ),
	feedback( 0.8f ),
	zoom( 0.52f ),
	rotation( 0.5f ),
	offsetX( 0.5f ),
	offsetY( 0.5f ),
	decay( 0.1f ),
	colorPersist( 1.0f ),
	fractalDepth( 0.0f ),
	fractalZoom( 0.2f ),
	fractalMode( 0.0f ),
	juliaX( 0.1667f ),
	juliaY( 0.565f ),
	slitWidth( 0.0f ),
	scanDirection( 0.0f ),
	scanSpeed( 0.6f ),
	timeOffset( 0.0f ),
	blend( 1.0f ),
	freeze( false ),
	haveLastFrameTime( false ),
	smoothedFrameScale( 1.0f ),
	scanPhase( 0.0f )
{
	SetMinInputs( 1 );
	SetMaxInputs( 1 );

	// Feedback
	SetParamInfof( PT_FEEDBACK, "Feedback", FF_TYPE_STANDARD );
	SetParamInfof( PT_ZOOM, "Zoom", FF_TYPE_STANDARD );
	SetParamInfof( PT_ROTATION, "Rotation", FF_TYPE_STANDARD );
	SetParamInfof( PT_XOFFSET, "X Offset", FF_TYPE_STANDARD );
	SetParamInfof( PT_YOFFSET, "Y Offset", FF_TYPE_STANDARD );
	SetParamInfof( PT_DECAY, "Decay", FF_TYPE_STANDARD );
	SetParamInfof( PT_COLOR_PERSIST, "Color Persist", FF_TYPE_STANDARD );

	// Fractal
	SetParamInfof( PT_FRACTAL_DEPTH, "Fractal Depth", FF_TYPE_STANDARD );
	SetParamInfof( PT_FRACTAL_ZOOM, "Fractal Zoom", FF_TYPE_STANDARD );
	SetOptionParamInfo( PT_FRACTAL_MODE, "Fractal Mode", 2, fractalMode );
	SetParamElementInfo( PT_FRACTAL_MODE, 0, "Mandelbrot", 0.0f );
	SetParamElementInfo( PT_FRACTAL_MODE, 1, "Julia", 1.0f );
	SetParamInfof( PT_JULIA_X, "Julia X", FF_TYPE_STANDARD );
	SetParamInfof( PT_JULIA_Y, "Julia Y", FF_TYPE_STANDARD );

	// Slit scanner
	SetParamInfof( PT_SLIT_WIDTH, "Slit Width", FF_TYPE_STANDARD );
	SetOptionParamInfo( PT_SCAN_DIRECTION, "Scan Direction", 2, scanDirection );
	SetParamElementInfo( PT_SCAN_DIRECTION, 0, "Horizontal", 0.0f );
	SetParamElementInfo( PT_SCAN_DIRECTION, 1, "Vertical", 1.0f );
	SetParamInfof( PT_SCAN_SPEED, "Scan Speed", FF_TYPE_STANDARD );
	SetParamInfof( PT_TIME_OFFSET, "Time Offset", FF_TYPE_STANDARD );

	// Output
	SetParamInfof( PT_BLEND, "Blend", FF_TYPE_STANDARD );
	SetParamInfo( PT_FREEZE, "Freeze", FF_TYPE_BOOLEAN, freeze );
	SetParamInfof( PT_CLEAR, "Clear", FF_TYPE_EVENT );

	FFGLLog::LogToHost( "Created Feedback Fractal Slit effect" );
}
FeedbackFractalSlit::~FeedbackFractalSlit()
{
}

FFResult FeedbackFractalSlit::InitGL( const FFGLViewportStruct* vp )
{
	if( !updateShader.Compile( kVertexShader, kUpdateFragmentShader ) ||
		!presentShader.Compile( kVertexShader, kPresentFragmentShader ) ||
		!quad.Initialise() )
	{
		DeInitGL();
		return FF_FAIL;
	}

	//Use base-class init as success result so that it retains the viewport.
	FFResult result = CFFGLPlugin::InitGL( vp );
	if( result != FF_SUCCESS )
		return result;

	if( !EnsureBuffers() )
	{
		DeInitGL();
		return FF_FAIL;
	}
	haveLastFrameTime = false;
	return FF_SUCCESS;
}

bool FeedbackFractalSlit::EnsureBuffers()
{
	const GLsizei w = (GLsizei)currentViewport.width;
	const GLsizei h = (GLsizei)currentViewport.height;
	if( w <= 0 || h <= 0 )
		return false;

	if( fbo[ 0 ].GetWidth() == (GLuint)w && fbo[ 0 ].GetHeight() == (GLuint)h &&
		fbo[ 1 ].GetWidth() == (GLuint)w && fbo[ 1 ].GetHeight() == (GLuint)h )
		return true;

	fbo[ 0 ].Release();
	fbo[ 1 ].Release();
	// RGBA16F so slow decays and long trails don't get stuck/banded the way 8-bit feedback does.
	if( !fbo[ 0 ].Initialise( w, h, GL_RGBA16F ) || !fbo[ 1 ].Initialise( w, h, GL_RGBA16F ) )
	{
		fbo[ 0 ].Release();
		fbo[ 1 ].Release();
		return false;
	}
	readIndex = 0;
	needsClear = true;
	return true;
}

void FeedbackFractalSlit::ClearBuffers()
{
	for( int i = 0; i < 2; ++i )
	{
		ScopedFBOBinding fboBinding( fbo[ i ].GetGLID(), ScopedFBOBinding::RB_REVERT );
		glViewport( 0, 0, fbo[ i ].GetWidth(), fbo[ i ].GetHeight() );
		glClearColor( 0.0f, 0.0f, 0.0f, 0.0f );
		glClear( GL_COLOR_BUFFER_BIT );
	}
	needsClear = false;
}

FFResult FeedbackFractalSlit::ProcessOpenGL( ProcessOpenGLStruct* pGL )
{
	if( pGL->numInputTextures < 1 || pGL->inputTextures[ 0 ] == NULL )
		return FF_FAIL;

	if( !EnsureBuffers() )
		return FF_FAIL;

	// ---- frame timing (frame-rate independent feedback + scan) ----
	const auto now = std::chrono::steady_clock::now();
	float dt = 1.0f / 60.0f;
	if( haveLastFrameTime )
	{
		dt = std::chrono::duration< float >( now - lastFrameTime ).count();
		if( dt <= 0.0f || dt > 0.25f )
			dt = 1.0f / 60.0f;
	}
	lastFrameTime = now;
	haveLastFrameTime = true;
	smoothedFrameScale += ( std::min( std::max( dt * 60.0f, 0.25f ), 4.0f ) - smoothedFrameScale ) * 0.25f;
	const float k = smoothedFrameScale;

	// ---- parameter mapping ----
	auto bipolar = []( float v ) {
		float x = ( v - 0.5f ) * 2.0f;
		return x * std::fabs( x );//finer control around the centre
	};
	const float zoomF     = std::pow( 1.0f + bipolar( zoom ) * 0.05f, k );
	const float angle     = bipolar( rotation ) * 0.08f * k;
	const float offX      = bipolar( offsetX ) * 0.03f * k;
	const float offY      = bipolar( offsetY ) * 0.03f * k;
	const float retain    = std::pow( std::min( std::max( feedback, 0.0f ), 1.0f ), k );
	const float fade      = std::pow( 1.0f - decay * decay * 0.25f, k );
	const float colorKeep = std::pow( 0.80f + 0.20f * colorPersist, k );

	const int depth       = (int)std::floor( fractalDepth * (float)kMaxFractalIterations + 0.5f );
	const float fzoom     = std::exp2( -1.0f + 5.0f * fractalZoom );//0.5x .. 16x
	const int mode        = fractalMode > 0.5f ? 1 : 0;
	const int vertical    = scanDirection > 0.5f ? 1 : 0;
	const float axisRes   = (float)( vertical ? currentViewport.height : currentViewport.width );
	const float slitHalf  = slitWidth <= 0.0f ? 0.0f : std::max( slitWidth * slitWidth * 0.25f, 1.5f / axisRes );

	scanPhase += bipolar( scanSpeed ) * dt;//up to one full sweep per second
	scanPhase -= std::floor( scanPhase );
	float scanPos = scanPhase + timeOffset;
	scanPos -= std::floor( scanPos );

	const FFGLTexCoords maxCoords = GetMaxGLTexCoords( *pGL->inputTextures[ 0 ] );
	const float aspect            = (float)currentViewport.width / (float)currentViewport.height;

	if( needsClear )
		ClearBuffers();

	// ---- pass 1: update the feedback buffer (skipped while frozen) ----
	if( !freeze )
	{
		const int writeIndex = 1 - readIndex;
		{
			ScopedFBOBinding fboBinding( fbo[ writeIndex ].GetGLID(), ScopedFBOBinding::RB_REVERT );
			glViewport( 0, 0, fbo[ writeIndex ].GetWidth(), fbo[ writeIndex ].GetHeight() );

			ScopedShaderBinding shaderBinding( updateShader.GetGLID() );

			ScopedSamplerActivation activate0( 0 );
			Scoped2DTextureBinding inputBinding( pGL->inputTextures[ 0 ]->Handle );
			ScopedSamplerActivation activate1( 1 );
			Scoped2DTextureBinding feedbackBinding( fbo[ readIndex ].GetTextureInfo().Handle );

			updateShader.Set( "InputTexture", 0 );
			updateShader.Set( "FeedbackTexture", 1 );
			updateShader.Set( "MaxUV", maxCoords.s, maxCoords.t );
			updateShader.Set( "Aspect", aspect );

			updateShader.Set( "Retain", retain );
			updateShader.Set( "Fade", fade );
			updateShader.Set( "ColorKeep", colorKeep );
			updateShader.Set( "ZoomF", zoomF );
			updateShader.Set( "CosSin", std::cos( angle ), std::sin( angle ) );
			updateShader.Set( "Offset", offX, offY );

			updateShader.Set( "FractalDepth", depth );
			updateShader.Set( "FractalZoom", fzoom );
			updateShader.Set( "FractalMode", mode );
			updateShader.Set( "JuliaC", -1.2f + 2.4f * juliaX, -1.2f + 2.4f * juliaY );

			updateShader.Set( "SlitHalf", slitHalf );
			updateShader.Set( "ScanPos", scanPos );
			updateShader.Set( "ScanVertical", vertical );

			quad.Draw();
		}
		readIndex = writeIndex;//the buffer we just wrote becomes "previous" next frame
	}

	// ---- pass 2: present to the host's output ----
	glViewport( 0, 0, currentViewport.width, currentViewport.height );
	{
		ScopedShaderBinding shaderBinding( presentShader.GetGLID() );

		ScopedSamplerActivation activate0( 0 );
		Scoped2DTextureBinding inputBinding( pGL->inputTextures[ 0 ]->Handle );
		ScopedSamplerActivation activate1( 1 );
		Scoped2DTextureBinding bufferBinding( fbo[ readIndex ].GetTextureInfo().Handle );

		presentShader.Set( "InputTexture", 0 );
		presentShader.Set( "BufferTexture", 1 );
		presentShader.Set( "MaxUV", maxCoords.s, maxCoords.t );
		presentShader.Set( "Blend", blend );

		quad.Draw();
	}

	return FF_SUCCESS;
}

FFResult FeedbackFractalSlit::DeInitGL()
{
	updateShader.FreeGLResources();
	presentShader.FreeGLResources();
	fbo[ 0 ].Release();
	fbo[ 1 ].Release();
	quad.Release();

	return FF_SUCCESS;
}

FFResult FeedbackFractalSlit::SetFloatParameter( unsigned int dwIndex, float value )
{
	switch( dwIndex )
	{
	case PT_FEEDBACK:       feedback = value; break;
	case PT_ZOOM:           zoom = value; break;
	case PT_ROTATION:       rotation = value; break;
	case PT_XOFFSET:        offsetX = value; break;
	case PT_YOFFSET:        offsetY = value; break;
	case PT_DECAY:          decay = value; break;
	case PT_COLOR_PERSIST:  colorPersist = value; break;
	case PT_FRACTAL_DEPTH:  fractalDepth = value; break;
	case PT_FRACTAL_ZOOM:   fractalZoom = value; break;
	case PT_FRACTAL_MODE:   fractalMode = value; break;
	case PT_JULIA_X:        juliaX = value; break;
	case PT_JULIA_Y:        juliaY = value; break;
	case PT_SLIT_WIDTH:     slitWidth = value; break;
	case PT_SCAN_DIRECTION: scanDirection = value; break;
	case PT_SCAN_SPEED:     scanSpeed = value; break;
	case PT_TIME_OFFSET:    timeOffset = value; break;
	case PT_BLEND:          blend = value; break;
	case PT_FREEZE:         freeze = value > 0.5f; break;
	case PT_CLEAR:
		if( value != 0.0f )
			needsClear = true;//cleared on the GL thread in the next ProcessOpenGL
		break;
	default:
		return FF_FAIL;
	}
	return FF_SUCCESS;
}

float FeedbackFractalSlit::GetFloatParameter( unsigned int index )
{
	switch( index )
	{
	case PT_FEEDBACK:       return feedback;
	case PT_ZOOM:           return zoom;
	case PT_ROTATION:       return rotation;
	case PT_XOFFSET:        return offsetX;
	case PT_YOFFSET:        return offsetY;
	case PT_DECAY:          return decay;
	case PT_COLOR_PERSIST:  return colorPersist;
	case PT_FRACTAL_DEPTH:  return fractalDepth;
	case PT_FRACTAL_ZOOM:   return fractalZoom;
	case PT_FRACTAL_MODE:   return fractalMode;
	case PT_JULIA_X:        return juliaX;
	case PT_JULIA_Y:        return juliaY;
	case PT_SLIT_WIDTH:     return slitWidth;
	case PT_SCAN_DIRECTION: return scanDirection;
	case PT_SCAN_SPEED:     return scanSpeed;
	case PT_TIME_OFFSET:    return timeOffset;
	case PT_BLEND:          return blend;
	case PT_FREEZE:         return freeze ? 1.0f : 0.0f;
	case PT_CLEAR:          return 0.0f;
	}
	return 0.0f;
}
