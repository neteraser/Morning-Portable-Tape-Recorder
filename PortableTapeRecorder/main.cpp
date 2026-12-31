//=============================================================================
// main.cpp

#include "main.h"

#include "log.h"

#include "xml/tinyxml.h"
#include "AudioFile.h"
//#include "bass/bass.h"
//#include "bass/bassenc.h"
#include "audiolibwrapper.h"

#include "recorder.h"

#include "resource.h"
#include "UpdatingResources.h"
#include "resourcecompiler.h"

#include "morningfx.h"

#include <vector>
#include <map>
#include <string>
#include <algorithm>
#include <thread>
#include <chrono>

#include <shobjidl.h>

HWND mainWnd;
HINSTANCE mainInstance;

#ifdef REC64BIT
#define RECORDER_VERSION_STRING "v.1.0.3 64 bit"
#else
#define RECORDER_VERSION_STRING "v.1.0.3 32 bit"
#endif

const char* diskName = "PortableTapeRecorder";
const char* diskDesc = "Portable Tape Recorder";

typedef unsigned int		uint;
typedef unsigned short  uint16;
typedef unsigned char		uint8;

__int64 timeTicks = 0;
int timeDt = 0;
float timeFps = 0;
const int timeMaximumFps = 30; // rounds to 60

int windowWidth = 900;
int windowHeight = 550;
int windowLeft = 0;
int windowTop = 0;

bool disableWindowMovement = false;

int curmfx = -1;

IDirectInput* di = 0;
IDirectInputDevice* keyboard = 0;
IDirectInputDevice* mouse = 0;

bool mouseinaction = false;

float DegreesToRadians(float degrees)
{
	return degrees * REC_PI / 180.0f;
}

bool InitInput(HINSTANCE instance, HWND context)
{
	DirectInput8Create(instance, DIRECTINPUT_VERSION, 
		IID_IDirectInput8A, (void**)&di, 0);

	if(!di)
    return false;

  di->CreateDevice(GUID_SysKeyboard, &keyboard, 0);
  if(!keyboard)
	return false;

	keyboard->SetDataFormat(&c_dfDIKeyboard);
	keyboard->SetCooperativeLevel(context, DISCL_EXCLUSIVE);
	keyboard->Acquire();

	di->CreateDevice(GUID_SysMouse, &mouse, 0);
	if (!mouse)
		return false;

	mouse->SetDataFormat(&c_dfDIMouse);
	mouse->SetCooperativeLevel(context, DISCL_EXCLUSIVE);
	mouse->Acquire();

	di->Release();
	di = 0;

	return true;
}

int inputFrame = 0;
int currentInputFrame = 0;

float mouseX = 0;
float mouseY = 0;
float mousePrevX = 0;
float mousePrevY = 0;

int cursorX = 0;
int cursorY = 0;

char kbbuf[256];
char kbbufPrev[256];

DIMOUSESTATE mstate = { 0 };
bool mouseL = false;
bool bMouseClick = false;
bool bMouseDoubleClick = false;

bool MouseL()
{
	if (inputFrame != currentInputFrame)
		return false;

	return mouseL;
}

bool ServiceMouseL()
{
	return mstate.rgbButtons[0] & 255;
}

bool MouseClick()
{
	if (inputFrame != currentInputFrame)
		return false;

	return bMouseClick;
}

bool MouseDoubleClick()
{
	if (inputFrame != currentInputFrame)
		return false;
	return bMouseDoubleClick;
}

bool MouseInBox_WH(int x, int y, int w, int h)
{
	if (inputFrame != currentInputFrame)
		return false;

	if (mouseX > x && mouseX < x + w && mouseY > y && mouseY < y + h)
		return true;

	return false;
}

bool MouseInACircle(float cx, float cy, float r)
{
	if (inputFrame != currentInputFrame)
		return false;

	float dx = fabs(cx - mouseX);
	float dy = fabs(cy - mouseY);
	float dr = sqrtf(dx * dx + dy * dy);
	if (dr < r)
		return true;
	return false;
}

bool MouseClickInBox(int x, int y, int w, int h)
{
	if (inputFrame != currentInputFrame)
		return false;

	if (MouseClick() && MouseInBox_WH(x, y, w, h))
		return true;
	return false;
}

int MouseMoveX()
{
	if (inputFrame != currentInputFrame)
		return 0;

	return mstate.lX;
}

int MouseMoveY()
{
	if (inputFrame != currentInputFrame)
		return 0;

	return mstate.lY;
}

bool KeyPressed(int k)
{
	if (inputFrame != currentInputFrame)
		return false;

	if (!keyboard)
		return false;
	else
		return kbbuf[k] & 0x80;
}

//static __int64 keyPressTime[256] = { 0 };
//bool keyPressed[256] = { false };

bool KeyTrig(int k)
{
	if (inputFrame != currentInputFrame)
		return false;

	if (!keyboard)
		return false;
	else
	{
		bool kb = (kbbuf[k] & 0x80);
		bool kbprev = (kbbufPrev[k] & 0x80);
		if (!kb && kbprev)
		{
			kbbufPrev[k] = 0;
			return true;
		}
	}
	return false;
}

bool bKeyboardInputAllowed = false;
bool bMouseInputAllowed = false;

void UpdateInput(HWND context)
{
	bMouseClick = false;
	if ( GetFocus() != context )
		return;

	POINT cursorpt;
  GetCursorPos(&cursorpt);

	cursorX = cursorpt.x;
	cursorY = cursorpt.y;
  
	ScreenToClient(context, &cursorpt);
  
	RECT clientRect;
  GetClientRect(context, &clientRect);

	mousePrevX = mouseX;
	mousePrevY = mouseY;

	mouseX = (float)cursorpt.x / (float)(clientRect.right - clientRect.left) * windowWidth;
	mouseY = (float)cursorpt.y / (float)(clientRect.bottom - clientRect.top) * windowHeight;

	if( keyboard)
	{
		if (bKeyboardInputAllowed)
		{
			CopyMemory(kbbufPrev, kbbuf, 256);
			ZeroMemory(kbbuf, 256);

			HRESULT hr = keyboard->GetDeviceState(256, (void*)kbbuf);
			if (FAILED(hr))
			{
				ZeroMemory(kbbuf, 256);
				ZeroMemory(kbbufPrev, 256);
			}
		}
		else
		{
			HRESULT hr = keyboard->GetDeviceState(256, (void*)kbbuf);
			if (SUCCEEDED(hr))
			{
				bool keyboardallnull = true;
				for (int k = 0; k < 256; ++k)
					if (KeyPressed(k))
						keyboardallnull = false;
				if (keyboardallnull)
					bKeyboardInputAllowed = true;
			}
			ZeroMemory(kbbuf, 256);
			ZeroMemory(kbbufPrev, 256);
		}
	}
	else
	{
		ZeroMemory(kbbufPrev, 256);
		ZeroMemory(kbbuf, 256);
	}

	if(mouse) 
	{
		if (bMouseInputAllowed)
		{
			mouse->GetDeviceState(sizeof(DIMOUSESTATE), &mstate);

			static bool isUp = false;
			static __int64 clickTime = 0;
			static __int64 pressTime = 0;

			bMouseClick = false;

			if (ServiceMouseL())
			{
				mouseL = true;
				if (isUp)
					pressTime = timeTicks;
				isUp = false;
			}
			else
			{
				mouseL = false;
				if (!isUp)
				{
					if (timeTicks - pressTime < 250)
						bMouseClick = true;
				}
				isUp = true;
			}

			bMouseDoubleClick = false;

			if (bMouseClick && (timeTicks - clickTime < 250))
			{
				bMouseDoubleClick = true;
			}

			if (bMouseClick)
			{
				clickTime = timeTicks;
			}
		}
		else
		{
			mouse->GetDeviceState(sizeof(DIMOUSESTATE), &mstate);

			if (!ServiceMouseL())
				bMouseInputAllowed = true;

			ZeroMemory(&mstate, sizeof(DIMOUSESTATE));
		}
	}

}

void ResetInput()
{
	bKeyboardInputAllowed = false;
	bMouseInputAllowed = false;

	ZeroMemory(kbbuf, 256);
	ZeroMemory(kbbufPrev, 256);
	mouseL = false;
	bMouseClick = false;
	bMouseDoubleClick = false;
	mouseX = 0.0f;
	mouseY = 0.0f;
}

void ChangeInputFrame(int frame)
{
	inputFrame = frame;
	ResetInput();
}

IDirect3DDevice9* d3dd = 0;

D3DPRESENT_PARAMETERS d3dpp;

IDirect3DVertexDeclaration9* decl_vtx_t;

ID3DXFont* font;

bool InitD3D(HWND context)
{
	IDirect3D9* d3d9;
	d3d9 = Direct3DCreate9(D3D_SDK_VERSION);

	D3DDISPLAYMODE dm = { 0 };
	//if(true)
	d3d9->GetAdapterDisplayMode(0, &dm);
	//d3d9->EnumAdapterModes(0, D3DFMT_A8R8G8B8, 0, &dm);

	dm.Width = windowWidth;
	dm.Height = windowHeight;

	D3DPRESENT_PARAMETERS pp = {
		dm.Width, 
		dm.Height,
		dm.Format, 
		1,
		D3DMULTISAMPLE_NONE, 
		0,
		D3DSWAPEFFECT_DISCARD, 
		context, 
		true,
		true, 
		D3DFMT_D16, 
		D3DPRESENTFLAG_DISCARD_DEPTHSTENCIL, 
		0,//dm.RefreshRate, 
		D3DPRESENT_INTERVAL_IMMEDIATE
	};
	d3dpp=pp;

	d3dd = 0;
	d3d9->CreateDevice(0, D3DDEVTYPE_HAL, context, 
	D3DCREATE_HARDWARE_VERTEXPROCESSING , &pp, &d3dd);

	if(!d3dd)
	{
		d3d9->CreateDevice(0, D3DDEVTYPE_HAL, context, 
			D3DCREATE_MIXED_VERTEXPROCESSING, &pp, &d3dd);

		if(!d3dd)
		{
			d3d9->CreateDevice(0, D3DDEVTYPE_HAL, context, 
				D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &d3dd);

			if(!d3dd)
			{
				d3d9->CreateDevice(0, D3DDEVTYPE_REF, context, 
					D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &d3dd);
			}
		}
	}

	if(!d3dd)
		return false;

  D3DVERTEXELEMENT9 elem[] = { 
		0, 0, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0,
		0, 8,  D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITIONT, 0,
		D3DDECL_END()
	};

  decl_vtx_t = 0;
  d3dd->CreateVertexDeclaration(elem, &decl_vtx_t);
  if(!decl_vtx_t)
    return false;

	d3dd->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1 | D3DFVF_TEXCOORDSIZE2(0));
  d3dd->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
  d3dd->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
  d3dd->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);

	//

  d3dd->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
  d3dd->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
  d3dd->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);

  d3dd->SetRenderState( D3DRS_CULLMODE, D3DCULL_NONE );
  d3dd->SetRenderState( D3DRS_LIGHTING, FALSE );
  d3dd->SetRenderState( D3DRS_ZENABLE,  FALSE );

  d3dd->SetRenderState(D3DRS_ALPHAREF, (DWORD)0x00000000);
  d3dd->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE); 
  d3dd->SetRenderState(D3DRS_ALPHAFUNC, D3DCMP_GREATEREQUAL);

	//

  d3dd->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
  d3dd->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	d3dd->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);
  
  d3dd->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
  d3dd->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
  d3dd->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);

	//

	D3DXCreateFont(d3dd, 14, 6,  0, 1, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 5, 0, "Verdana", &font);

	return true;
}

void DrawText(ID3DXFont* font, int l, int t, int r, int b, unsigned clr, const char* str, ... ){
  va_list list;
  va_start(list, str);

  char buf[1024];
  vsprintf(buf, str, list);

  RECT rr;
  rr.left = l;
  rr.top = t;
  rr.right = r;
  rr.bottom = b;
  
  font->DrawTextA(0, buf, strlen(buf), &rr, DT_CENTER|DT_VCENTER, clr);

  va_end(list);
}

void AppDrawText(const char* str, float l, float t, float r, float b, unsigned clr)
{
	DrawText(font, l, t, r, b, clr, str);
}


void SetBlendNormal()
{
	d3dd->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
  d3dd->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
}

void SetBlendAdditive()
{
	d3dd->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
	d3dd->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ONE);
}

void SetColor(uint r, uint g, uint b, uint a)
{
	if (r > 255)
		r = 255;
	if (g > 255)
		g = 255;
	if (b > 255)
		b = 255;
	if (a > 255)
		a = 255;
	d3dd->SetRenderState(D3DRS_TEXTUREFACTOR, D3DCOLOR_RGBA((uint)(r), (uint)(g), (uint)(b), (uint)(a)) );
}

void SetAlpha(uint alpha)
{
	SetColor(255, 255, 255, alpha);
}

void ResetColor()
{
	SetColor(255, 255, 255, 255);
}

#define MAXPICTURES 384
Picture pictures[MAXPICTURES];
int picturesNumber = 1;

int LoadPicture(const char* image)
{
	IDirect3DTexture9* tx = 0;

	HRESULT hr = D3DXCreateTextureFromFileEx(d3dd, image, D3DX_FROM_FILE, D3DX_FROM_FILE, 1, 0, 
		D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DX_FILTER_NONE,
		D3DX_FILTER_NONE , 0x00000000, 0, 0, &tx);
	
	if(FAILED(hr))
	{
		if (RetrievePictureFromCode(image, pictures[picturesNumber]))
		{
			WriteToLog("Picture: %s retrieved from code", image);
			return picturesNumber++;
		}
		else
		{
			pictures[0].texture = 0;
			pictures[0].width = 0;
			pictures[0].height = 0;

			WriteToLog("Failed to load picture: %s", image);
			return 0;

		}
	}

	D3DSURFACE_DESC desc;
	tx->GetLevelDesc(0, &desc);

	int r = picturesNumber;

	pictures[r].texture = tx;

	pictures[r].width = (float)desc.Width;
	pictures[r].height = (float)desc.Height;

	BakePictureToCode(pictures[r], image);

	picturesNumber += 1;

	return r;
}

int LoadPicture(const std::string& imageStr)
{
	return LoadPicture(imageStr.c_str());
}

void SetPicture(int n)
{
	if (n < 0)
		return;
	d3dd->SetTexture(0, pictures[n].texture);
}

typedef struct {
  float x, y, z, w;
  float t0, t1;
} vtx_t;

unsigned short idx[6] = {
  0, 1, 2, 1, 2, 3
};

void DrawPicture(int n, float i, float j, float ii = 0, float ij = 0, int ofx=0, int ofy=0, bool draw = true /* ignored */, float tx = 1.0f, float ty = 1.0f, float t0x = 0.0f, float t0y = 0.0f) 
{
	if(ii <= 0)
	{
		ii = pictures[n].width;
	}

	if(ij <= 0)
	{
		ij = pictures[n].height;
	}

  vtx_t v[4];

  v[0].t0 = t0x;//+0.5f/pics[n].wx;
  v[0].t1 = t0y;//+0.5f/pics[n].wy;
  v[0].x  = (float)i-0.5f;
  v[0].y  = (float)j-0.5f;
  v[0].z  = 0;
  v[0].w  = 1;


  v[1].t0 = tx; // +0.5f/pics[n].wx;//ofx+ii;
  v[1].t1 = t0y;// +0.5f/pics[n].wy;//ofy;
  v[1].x  = (float)i+(float)ii-0.5f;
  v[1].y  = (float)j-0.5f;
  v[1].z  = 0;
  v[1].w  = 1;


  v[2].t0 = t0x;//+0.5f/pics[n].wx;//ofx;
  v[2].t1 = ty;//+0.5f/pics[n].wy;//ofy+ij;
  v[2].x  = (float)i-0.5f;
  v[2].y  = (float)j+(float)ij-0.5f;
  v[2].z  = 0;
  v[2].w  = 1;

  v[3].t0 = tx;//+0.5f/pics[n].wx;//ofx+ii;
  v[3].t1 = ty;//+0.5f/pics[n].wy;//ofy+ij;
  v[3].x  = (float)i+(float)ii-0.5f;
  v[3].y  = (float)j+(float)ij-0.5f;
  v[3].z  = 0;  
  v[3].w  = 1;

  SetPicture(n);
  
  d3dd->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, 4, 2, idx, D3DFMT_INDEX16, &v[0], sizeof(vtx_t));
}

std::vector<vtx_t> mesh; 
// I DO PREFER STATIC RESERVATIONS, BUT WINDOWS LOVES DYNAMIC MEMORY MORE SOMETIMES

void StartMesh()
{
	mesh.reserve(16384);
	mesh.clear();
}

void AddRectToMesh(float i, float j, float ii, float ij)
{
	vtx_t v[6];

	v[0].t0 = 0.0f;//+0.5f/pics[n].wx;
	v[0].t1 = 0.0f;//+0.5f/pics[n].wy;
	v[0].x = (float)i - 0.5f;
	v[0].y = (float)j - 0.5f;
	v[0].z = 0;
	v[0].w = 1;

	v[1].t0 = 1.0f; // +0.5f/pics[n].wx;//ofx+ii;
	v[1].t1 = 0.0f;// +0.5f/pics[n].wy;//ofy;
	v[1].x = (float)i + (float)ii - 0.5f;
	v[1].y = (float)j - 0.5f;
	v[1].z = 0;
	v[1].w = 1;


	v[2].t0 = 0.0f;//+0.5f/pics[n].wx;//ofx;
	v[2].t1 = 1.0f;//+0.5f/pics[n].wy;//ofy+ij;
	v[2].x = (float)i - 0.5f;
	v[2].y = (float)j + (float)ij - 0.5f;
	v[2].z = 0;
	v[2].w = 1;

	v[3] = v[1];

	v[4] = v[2];

	v[5].t0 = 1.0f;//+0.5f/pics[n].wx;//ofx+ii;
	v[5].t1 = 1.0f;//+0.5f/pics[n].wy;//ofy+ij;
	v[5].x = (float)i + (float)ii - 0.5f;
	v[5].y = (float)j + (float)ij - 0.5f;
	v[5].z = 0;
	v[5].w = 1;

	mesh.push_back(v[0]);
	mesh.push_back(v[1]);
	mesh.push_back(v[2]);
	mesh.push_back(v[3]);
	mesh.push_back(v[4]);
	mesh.push_back(v[5]);
}

void DrawMesh(int pic)
{
	SetPicture(pic);

	d3dd->DrawPrimitiveUP(D3DPT_TRIANGLELIST, mesh.size() / 3, &mesh[0], sizeof(vtx_t));
}

// wrapper
int AppLoadPicture(const char* filename)
{
	return LoadPicture(filename);
}
void AppDrawPicture(int picn, float x, float y, float w, float h)
{
	DrawPicture(picn, x, y, w, h);
}

bool noButtonIsOver = true;

struct click_t
{
	int picture;
	bool cansendclick;
};

#define MAXCLICKS 8
click_t clicks[MAXCLICKS] = { 0 };
int clicks_number = 0;
bool cansendclick = false;

struct fireworks_t
{
	bool clicked;
	int picture;
	int x;
	int y;
	__int64 clicktime;
	bool cansendclick;
};

#define MAXFIREWORKS (32)
fireworks_t clickfireworks[MAXFIREWORKS] = { 0 };
int clickfireworks_number = 0;

int DrawButton(int butPictures[2], int x, int y, bool clickOrDown = true, bool forceOver = false, bool canclick = true)
{
	int isOver = 0;
	int result = 0;

	if( MouseInBox_WH(x, y, pictures[butPictures[0]].width, pictures[butPictures[0]].height) )
	{
		isOver = 1;

		if ( clickOrDown )
		{
			if (MouseClick() && canclick)
			{
				if (clickOrDown)
				{
					fireworks_t fw;
					fw.clicked = true;
					fw.picture = butPictures[0];
					fw.x = x;
					fw.y = y;
					fw.clicktime = timeTicks;
					if (clickfireworks_number < MAXFIREWORKS)
						clickfireworks[clickfireworks_number++] = fw;

					//result = 1;
					click_t clk;
					clk.picture = fw.picture;
					if (clicks_number < MAXCLICKS)
						clicks[clicks_number++] = clk;

					cansendclick = false;

				}
			}
		}
		else
		{
			if (MouseL())
			{
				result = 1;
				isOver = 0;
			}
		}

		noButtonIsOver = false;
	}

	// any gfx's any fireworks but only one mouseclick		

	if (cansendclick)
	{
		for (int i = 0; i < clicks_number; ++i)
		{
			if (clicks[i].picture == butPictures[0])
			{
				result = 1;
				clicks_number = 0;
				cansendclick = false;
			}
		}
	}

	if (forceOver)
		isOver = 1;

	if (mouseinaction)
	{
		isOver = 0;
		result = 0;
	}

	DrawPicture( butPictures[isOver], x, y);

	return result;
}

void DrawFireworks()
{
	bool nofireworks = true;
	for (int i = 0; i < clickfireworks_number; ++i)
	{
		fireworks_t& fw = clickfireworks[i];
		if (fw.clicked)
		{
			__int64 tdiff = timeTicks - fw.clicktime;

			if (tdiff < 150)
			{
				float alpha = (1.0f - (float)tdiff / 150.0f) * 255.0f;
				SetColor(255, 255, 255, alpha);
				nofireworks = false;
				DrawPicture(fw.picture, fw.x, fw.y);
			}
			else
			{
				fw.clicked = false;
			}
		}
	}
	if (nofireworks)
	{
		cansendclick = true;
		clickfireworks_number = 0;
	}
	else
	{
		cansendclick = false;
	}
}

bool DrawChecker(int* checkerpics, int x, int y, bool state)
{
	bool result = false;

	int pic = state ? 1 : 0;

	if (MouseInBox_WH(x, y, pictures[checkerpics[pic]].width, pictures[checkerpics[pic]].height))
	{
		if (MouseClick())
			result = true;
	}

	DrawPicture(checkerpics[pic], x, y);

	return result;
}

/////////////////////////////

int loading;

void DrawStartupScreen()
{
	d3dd->Clear(0, 0, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xFF000000, 0, 0);
	d3dd->BeginScene();

	DrawPicture(loading, windowWidth / 2 - pictures[loading].width / 2, windowHeight / 2 - pictures[loading].height / 2);

	//DrawText(font, 0, 0, windowWidth, windowHeight, D3DCOLOR_RGBA(255, 255, 255, 96), "Loading... please wait");

	d3dd->EndScene();
	if (d3dd->Present(0, 0, 0, 0) == D3DERR_DEVICELOST) {
#ifndef _DEBUG
		PostQuitMessage(0);
#endif
	}
}


/////////////////////////////

Sound sounds[16];
int soundsNumber = 1;
float* soundallocations[16];
int soundallocationsNumber = 0;

int LoadSound(const char* filename)
{
	AudioFile<float> af;
	if( ! af.load(filename) )
	{
		WriteToLog("Audio File failed at loading a sound: %s", filename);

		Sound sndret;
		if (RetrieveSoundFromCode(filename, sndret))
		{
			WriteToLog("Retrieved %s sound from code.", filename);
			sounds[soundsNumber] = sndret;
			return soundsNumber++;
		}

		sounds[0].snd = 0;
		sounds[0].length = 0;
		sounds[0].sampledata = 0;

		return 0;
	}
	int lenb = af.getNumSamplesPerChannel();//BASS_ChannelGetLength(mybass, BASS_POS_BYTE);
	if (lenb <= 0)
	{

		sounds[0].snd = 0;
		sounds[0].length = 0;
		sounds[0].sampledata = 0;

		return 0;
	}
	sounds[soundsNumber].snd = 0;
	sounds[soundsNumber].length = lenb;// / sizeof(float);
	float* newalloc = (float*)malloc(sounds[soundsNumber].length * sizeof(float));
	soundallocations[soundallocationsNumber++] = newalloc;
	sounds[soundsNumber].sampledata = newalloc;//new float[sounds[soundsNumber].length];
	//BASS_ChannelGetData(mybass, sounds[soundsNumber].sampledata, lenb | BASS_DATA_FLOAT);
	//BASS_SampleGetData(mybass, sounds[soundsNumber].sampledata);
	for (int i = 0; i < lenb; ++i)
		sounds[soundsNumber].sampledata[i] = af.samples[0][i];

	BakeSoundToCode(sounds[soundsNumber], filename);

	return soundsNumber++;
}

int LoadSound(std::string filename)
{
	return LoadSound(filename.c_str());
}

void FreeSounds()
{
	for (int i = 0; i < soundallocationsNumber; ++i)
	{
		free(soundallocations[i]);
		//delete [] sounds[i].sampledata;
	}
	soundallocationsNumber = 0;
}

//////////////////////////

//#include <locale>
//#include <codecvt>

#include <atlstr.h>

std::wstring convertcstring(std::string str)
{
	CStringA cstr(str.c_str());
	CStringW wstr = cstr;
	return std::wstring(wstr.GetString());
}

std::string convertwstring(std::wstring wstr)
{
	CStringW str(wstr.c_str());
	CStringA astr = str;
	return std::string(astr.GetString());
/*char strbuf[4096];
	size_t convsize;
	wcstombs_s(&convsize, strbuf, 4096, wstr.c_str(), 4096);//(&convertedChars, nstring, newsize, orig, _TRUNCATE);
	return std::string(strbuf);
	*/
/*	std::setlocale(LC_ALL, "");
	using convert_type = std::codecvt_utf8<wchar_t>;
	std::wstring_convert<convert_type, wchar_t> converter;
	std::string cstr = converter.to_bytes(wstr);
	return cstr;*/
}

bool HelperGetSaveFileName(std::string& out)
{
	bool result = false;
	HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	if (FAILED(hr)) 
		return false;

	IFileSaveDialog* pfsd = NULL;
	hr = CoCreateInstance(CLSID_FileSaveDialog, NULL, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&pfsd));
	if (SUCCEEDED(hr)) 
	{
		COMDLG_FILTERSPEC rgSpec[] = {
			{ L"PNG Image File", L"*.png" },
		};
		pfsd->SetFileTypes(ARRAYSIZE(rgSpec), rgSpec);
		pfsd->SetDefaultExtension(L"png");
		pfsd->SetTitle(L"Save Tone Screen as PNG image");

		IShellItem* pCurFolder = NULL;
		std::wstring folder = convertcstring(getDocumentsFileName(""));

		hr = SHCreateItemFromParsingName(folder.c_str(), NULL, IID_PPV_ARGS(&pCurFolder));
		if (SUCCEEDED(hr))
		{
			pfsd->SetFolder(pCurFolder);
			pCurFolder->Release();
		}

		hr = pfsd->Show(mainWnd);
		if (SUCCEEDED(hr)) {
			IShellItem* pItem;
			hr = pfsd->GetResult(&pItem);
			if (SUCCEEDED(hr)) {
				PWSTR pszFilePath = NULL;
				hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);
				if (SUCCEEDED(hr)) {

					std::wstring wout = pszFilePath;
					std::string cout = convertwstring(wout);
					out = cout;

					result = true;

					CoTaskMemFree(pszFilePath);
				}
				pItem->Release();
			}
		}
		pfsd->Release();
	}
	CoUninitialize();

	SetFocus(mainWnd);

	return result;
}

bool HelperGetOpenFileName(std::string& out)
{
	bool result = false;
	
	HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);

	if (SUCCEEDED(hr)) {
		IFileOpenDialog* pFileOpen = nullptr;

		hr = CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL,
			IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileOpen));

		if (SUCCEEDED(hr)) {
			COMDLG_FILTERSPEC fileTypes[] = {
				{ L"WAV Sound Files", L"*.wav" },
			};
			pFileOpen->SetFileTypes(ARRAYSIZE(fileTypes), fileTypes);
			pFileOpen->SetDefaultExtension(L"wav");
			pFileOpen->SetTitle(L"Import track from WAV file");

			IShellItem* pCurFolder = NULL;
			std::wstring folder = convertcstring(getMusicFileName(""));

			hr = SHCreateItemFromParsingName(folder.c_str(), NULL, IID_PPV_ARGS(&pCurFolder));
			if (SUCCEEDED(hr))
			{
				pFileOpen->SetFolder(pCurFolder);
				pCurFolder->Release();
			}

			hr = pFileOpen->Show(mainWnd); 

			if (SUCCEEDED(hr)) {
				IShellItem* pItem = nullptr;
				hr = pFileOpen->GetResult(&pItem);

				if (SUCCEEDED(hr)) {
					PWSTR pszFilePath = 0;
					hr = pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath);

					if (SUCCEEDED(hr)) {
						//std::wcout << L"Выбранный файл: " << pszFilePath << std::endl;
						std::wstring wout = pszFilePath;
						std::string cout = convertwstring(wout);
						out = cout;

						result = true;

						CoTaskMemFree(pszFilePath);
					}
					pItem->Release();
				}
			}
			else 
			if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
				//std::cout << "Пользователь отменил выбор файла." << std::endl;
			}
			pFileOpen->Release();
		}
		CoUninitialize();
	}
	SetFocus(mainWnd);
	return result;
}

//////////////////////////

int beepforme;


////////////////////////////

HMENU menu;
NOTIFYICONDATA notifyIconData;
UINT WM_TASKBARCREATED = 0 ;

#define ID_TRAY_APP_ICON                5000
#define ID_TRAY_EXIT_CONTEXT_MENU_ITEM  3000
#define WM_TRAYICON ( WM_USER + 1 )

void InitNotifyIconData(HINSTANCE hInst)
{
  memset( &notifyIconData, 0, sizeof( NOTIFYICONDATA ) ) ;

  notifyIconData.cbSize = sizeof(NOTIFYICONDATA);

  /////
  // Tie the NOTIFYICONDATA struct to our
  // global HWND (that will have been initialized
  // before calling this function)
  notifyIconData.hWnd = mainWnd;
  // Now GIVE the NOTIFYICON.. the thing that
  // will sit in the system tray, an ID.
  notifyIconData.uID = ID_TRAY_APP_ICON;
  // The COMBINATION of HWND and uID form
  // a UNIQUE identifier for EACH ITEM in the
  // system tray.  Windows knows which application
  // each icon in the system tray belongs to
  // by the HWND parameter.
  /////

  /////
  // Set up flags.
  notifyIconData.uFlags = NIF_ICON | // promise that the hIcon member WILL BE A VALID ICON!!
    NIF_MESSAGE | // when someone clicks on the system tray icon,
    // we want a WM_ type message to be sent to our WNDPROC
    NIF_TIP;      // we're gonna provide a tooltip as well, son.

  notifyIconData.uCallbackMessage = WM_TRAYICON; //this message must be handled in hwnd's window procedure. more info below.

  // Load da icon.  Be sure to include an icon "green_man.ico" .. get one
  // from the internet if you don't have an icon
  notifyIconData.hIcon = (HICON)LoadIcon(hInst, MAKEINTRESOURCE(IDI_ICON1)) ;

  // set the tooltip text.  must be LESS THAN 64 chars
	strcpy(notifyIconData.szTip, TEXT(diskDesc));

	WM_TASKBARCREATED = RegisterWindowMessageA("TaskbarCreated") ;
}

void Minimize()
{
  // add the icon to the system tray
  Shell_NotifyIcon(NIM_ADD, &notifyIconData);

  // ..and hide the main window
  ShowWindow(mainWnd, SW_HIDE);
}

void Restore()
{
  // Remove the icon from the system tray
  Shell_NotifyIcon(NIM_DELETE, &notifyIconData);

  // ..and show the window
  ShowWindow(mainWnd, SW_SHOW);
}

LRESULT WINAPI ProccessWindow(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
  switch(Msg)
  {
  case WM_CREATE:

    // create the menu once.
    // oddly, you don't seem to have to explicitly attach
    // the menu to the HWND at all.  This seems so ODD.
    menu = CreatePopupMenu();

    AppendMenu(menu, MF_STRING, ID_TRAY_EXIT_CONTEXT_MENU_ITEM,  TEXT( "Exit" ) );

    break;

  case WM_SYSCOMMAND:
	switch( wParam & 0xfff0 )  // (filter out reserved lower 4 bits:  see msdn remarks http://msdn.microsoft.com/en-us/library/ms646360(VS.85).aspx)
	  {
			case SC_MINIMIZE:
			//case SC_CLOSE:  // redundant to WM_CLOSE, it appears
			//Minimize() ;
			//return 0 ;
				ShowWindow(mainWnd, SW_MINIMIZE);
			break;
	  }
	break;

  // Our user defined WM_TRAYICON message.
  // We made this message up, and we told
  //
  case WM_TRAYICON:
    {
      //printf( "Tray icon notification, from %d\n", wParam ) ;

      switch(wParam)
      {
      case ID_TRAY_APP_ICON:
        //printf( "Its the ID_TRAY_APP_ICON.. one app can have several tray icons, ya know..\n" ) ;
        break;
      }

      // the mouse button has been released.

      // I'd LIKE TO do this on WM_LBUTTONDOWN, it makes
      // for a more responsive-feeling app but actually
      // the guy who made the original post is right.
      // Most apps DO respond to WM_LBUTTONUP, so if you
      // restore your window on WM_LBUTTONDOWN, then some
      // other icon will scroll in under your mouse so when
      // the user releases the mouse, THAT OTHER ICON will
      // get the WM_LBUTTONUP command and that's quite annoying.
      if (lParam == WM_LBUTTONUP)
      {
        //printf( "You have restored me!\n" ) ;
        Restore();
      }
      else if (lParam == WM_RBUTTONDOWN) // I'm using WM_RBUTTONDOWN here because
      {
        //printf( "Mmm.  Let's get contextual.  I'm showing you my context menu.\n" ) ;

        // it gives the app a more responsive feel.  Some apps
        // DO use this trick as well.  Right clicks won't make
        // the icon disappear, so you don't get any annoying behavior
        // with this (try it out!)

        // Get current mouse position.
        POINT curPoint ;
        GetCursorPos( &curPoint ) ;

        // should SetForegroundWindow according
        // to original poster so the popup shows on top
        SetForegroundWindow(hWnd); 

        // TrackPopupMenu blocks the app until TrackPopupMenu returns
        //printf("calling track\n");

        UINT clicked = TrackPopupMenu(
          menu,
          TPM_RETURNCMD | TPM_NONOTIFY, // don't send me WM_COMMAND messages about this window, instead return the identifier of the clicked menu item
          curPoint.x,
          curPoint.y,
          0,
          hWnd,
          NULL
        );
        
				//printf("returned from call to track\n");

        // Original poster's line of code.  Haven't deleted it,
        // but haven't seen a need for it.
        //SendMessage(hwnd, WM_NULL, 0, 0); // send benign message to window to make sure the menu goes away.
        if (clicked == ID_TRAY_EXIT_CONTEXT_MENU_ITEM)
        {
          // quit the application.
          //printf("I have posted the quit message, biatch\n");
          PostQuitMessage( 0 ) ;
        }
      }
    }
		break;

  case WM_DESTROY:
    PostQuitMessage(0);
    break;
  }

  return DefWindowProc(hWnd, Msg, wParam, lParam);
}

std::string devName = "";
std::string devRecName = "";

int curDevNum = -1;
int curRecDevNum = -1;

std::vector<std::string> allDevNames;
std::vector<std::string> allDevRecNames;

void RefreshDeviceChoice()
{
	curDevNum = -1;
	curRecDevNum = -1;
	devName = "";
	devRecName = "";
	allDevNames.clear();
	allDevRecNames.clear();
}

void DeviceCheck()
{
	gaudio->EnumerateDevices();

	//RecorderDeviceRetrieve(-1, -1);

	//allDevNames.clear();
	//allDevRecNames.clear();

	allDevNames.resize(0);
	allDevRecNames.resize(0);

	//allDevNames.push_back("No sound");

	curDevNum = gaudio->GetDevice();
	if (curDevNum == -1)
	{
		WriteToLog("Audio Library GetDevice at DeviceCheck failed");
	}
	curRecDevNum = gaudio->GetRecDevice();
	if (curRecDevNum == -1)
	{
		WriteToLog("AudioLibrary GetRecDevice at DeviceCheck failed");
	}

	allDevNames = gaudio->devices;
	allDevRecNames = gaudio->recDevices;

	if (curRecDevNum >= 0)
		devRecName = allDevRecNames[curRecDevNum];
	else
		devRecName = "unidentified";
	if (curDevNum >= 0)
		devName = allDevNames[curDevNum];
	else
		devName = "unidentified";
}

void InitialDeviceCheck()
{
	DeviceCheck();

	std::string devname = cursettings.device;
	for (int i = 0; i < allDevNames.size(); ++i)
	{
		if (allDevNames[i] == devname)
		{
			gaudio->SetDevice(i);
			curDevNum = i;
			break;
		}
	}

	std::string recdevname = cursettings.recdevice;
	for (int i = 0; i < allDevRecNames.size(); ++i)
	{
		if (allDevRecNames[i] == recdevname)
		{
			gaudio->SetRecDevice(i);
			curRecDevNum = i;
			break;
		}
	}

	if (curRecDevNum >= 0)
		devRecName = allDevRecNames[curRecDevNum];
	else
		devRecName = "unidentified";
	if (curDevNum >= 0)
		devName = allDevNames[curDevNum];
	else
		devName = "unidentified";

}

void ResetSavedDevices()
{
	ZeroMemory(cursettings.device, 256);
	ZeroMemory(cursettings.recdevice, 256);
}

///////////////////////////////////////////////////////////////////////////////

int tapeSlowdownSamples = 2;
int tapeSlowdownMode2Samples = 10;
int adcIntMaxNatural = 32500;

	//////////////////////////////////////////////////////////////////

int
//normalizeX = 215, normalizeY = 450,
//exportX = 215, exportY = 490,
//addriaaX = 375, addriaaY = 465,
//undoFXX = 375, undoFXY = 495,
//recX = 23, recY = 267,
//playX = 90, playY = 470,
//zoomX = 330, zoomY = 25,
//hideX = 456, hideY = 267,
//infobutX = 750, infobutY = 50,
//specbutX = 725, specbutY = 50,
//quitX = 473, quitY = 267,
//quitinfoX = 780, quitinfoY = 480,
//fillnoteX = 390, fillnoteY = 450,
//butmfxX = 20, butmfxY = 400,
//monitorX = 140, monitorY = 390,
//scrollbackX = 120, scrollbackY = 465,
equalizerY = 435, eqCropLeft = 1, eqCropRight = 0,
meterX = 840, meterY = 100,
meterWidth = 36, meterHeight = 320, meterOffsetX = 12, meterOffsetY = 12,
trackX = 25, trackY = 250, trackWidth = 700, trackHeight = 100,
//remasterX = 460, remasterY = 460,
//savescreenX = 380, savescreenY = 495,
//reverbX = 460, reverbY = 460,
//superfiX = 460, superfiY = 490,
//masterX = 460, masterY=500,
//fftnormX = 460, fftnormY = 520,
//liftupX = 720, liftupY = 465,
//invertX = 850, invertY = 500,
//applyX = 680, applyY = 18,
//cleanX = 480, cleanY = 18,
//settingsX = 350, settingsY = 25,
//loopX = 180, loopY = 480,
//onoffX = 400, onoffY = 10,
regulatorX = 640, regulatorY = 465, regulatorDiameter = 60,
waveformcolorX = 25, waveformcolorY = 110
//bassX = 30, bassY = 480, portyX = 210, portyY = 480,
//delayslowX = 480, delayslowY = 480, delayfastX = 510, delayfastY = 480
//cuttoX = 0, cuttoY = 0, cutoutX = 60, cutoutY = 0, muteX = 120, muteY = 0, autonoteX = 180, autonoteY = 0,
//capnoiseX = 60, remnoiseX= 180, capnoiseY = 20, remnoiseY = 20
;

double regulatorDefaultValue = 0.5;
double regulatorCurrentValue = 0.5;

#define DECLARE_BUTTON(button, image, overImage, x, y) \
int button[2] = { 0, 0 };\
std::string button##Image = image;\
std::string button##OverImage = overImage;\
int button##X = x; \
int button##Y = y; 

DECLARE_BUTTON(quit, "but_quit.png", "but_quit_over.png", 850, 50);
DECLARE_BUTTON(quitinfo, "but_quitinfo.png", "but_quitinfo_over.png", 80, 480);
DECLARE_BUTTON(fillnote, "but_fill.png", "but_fill_over.png", 390, 445);
DECLARE_BUTTON(butmfx, "but_mfxup.png", "but_mfxup_over.png", 20, 390);
DECLARE_BUTTON(butmfx2, "but_mfxdown.png", "but_mfxdown_over.png", 20, 390);
DECLARE_BUTTON(monitor, "but_monitor.png", "but_monitor_over.png", 140, 390);
DECLARE_BUTTON(scrollback, "but_scrollback.jpg", "but_scrollback_over.jpg", 165, 465);
DECLARE_BUTTON(hide, "but_hide.png", "but_hide_over.png", 815, 50);
DECLARE_BUTTON(infobut, "but_info.png", "but_info_over.png", 765, 50);
DECLARE_BUTTON(specbut, "but_spec.png", "but_spec_over.png", 730, 50);
DECLARE_BUTTON(normalize, "but_normalize.png", "but_normalize_over.png", 215, 465);
DECLARE_BUTTON(limit, "but_limit.png", "but_limit_over.png", 215, 465);
DECLARE_BUTTON(rec, "but_rec.png", "but_rec_over.png", 20, 470);
DECLARE_BUTTON(stop, "but_stop.png", "but_stop_over.png", 20, 470);
DECLARE_BUTTON(play, "but_play.png", "but_play_over.png", 90, 470);
DECLARE_BUTTON(stopplay, "but_stopplay.png", "but_stopplay_over.png", 90, 470);
DECLARE_BUTTON(zoomIn, "but_zoomin.png", "but_zoomin_over.png", 430, 25);
DECLARE_BUTTON(zoomOut, "but_zoomout.png", "but_zoomout_over.png", 430, 25);
DECLARE_BUTTON(zoomFull, "but_zoom3.png", "but_zoom3_over.png", 430, 25);
DECLARE_BUTTON(exportWav, "but_exportwav.png", "but_exportwav_over.png", 215, 495);
DECLARE_BUTTON(exportMp3, "but_exportmp3.png", "but_exportmp3_over.png", 215, 495);
DECLARE_BUTTON(import, "but_import.png", "but_import_over.png", 215, 495);
DECLARE_BUTTON(addriaa, "but_addriaa.png", "but_addriaa_over.png", 375, 465);
DECLARE_BUTTON(undofx, "but_undofx.png", "but_undofx_over.png", 375, 495);
DECLARE_BUTTON(remaster, "but_remaster.png", "but_remaster_over.png", 540, 465);
DECLARE_BUTTON(remasterplaying, "but_remaster_playing.png", "but_remaster_playing_over.png", 540, 465);
DECLARE_BUTTON(reverb, "but_reverb.png", "but_reverb_over.png", 720, 480);
DECLARE_BUTTON(superfi, "but_superfi.png", "but_superfi_over.png", 720, 500);
DECLARE_BUTTON(master, "but_render.png", "but_render_over.png", 720, 520);
DECLARE_BUTTON(fftnorm, "but_fftnorm.png", "but_fftnorm_over.png", 720, 460);
DECLARE_BUTTON(savescreen, "but_savescreen.png", "but_savescreen_over.png", 420, 495);
DECLARE_BUTTON(liftup, "but_liftup.jpg", "but_liftup_over.jpg", 845, 455);
DECLARE_BUTTON(invert, "but_invert.png", "but_invert_over.png", 840, 510);
DECLARE_BUTTON(settings, "but_settings.png", "but_settings_over.png", 500, 25);
DECLARE_BUTTON(apply, "but_apply.png", "but_apply_over.png", 680, 18);
DECLARE_BUTTON(clean, "but_clean.png", "but_clean_over.png", 490, 18);
DECLARE_BUTTON(loopOn, "but_loop_on.png", "but_loop_on_over.png", 165, 585);
DECLARE_BUTTON(loopOff, "but_loop_off.png", "but_loop_off_over.png", 165, 585);
DECLARE_BUTTON(buton, "but_on.png", "but_on_over.png", 380, 12);
DECLARE_BUTTON(butoff, "but_off.png", "but_off_over.png", 380, 12);
DECLARE_BUTTON(cutto, "selbut_cutto.jpg", "selbut_cutto_over.jpg", 0, 2);
DECLARE_BUTTON(cutout, "selbut_cutout.jpg", "selbut_cutout_over.jpg", 62, 2);
DECLARE_BUTTON(mute, "selbut_mute.jpg", "selbut_mute_over.jpg", 124, 2);
DECLARE_BUTTON(autonote, "selbut_autonote.jpg", "selbut_autonote_over.jpg", 186, 2);
DECLARE_BUTTON(capnoise, "selbut_capnoise.png", "selbut_capnoise_over.png", 62, 20);
DECLARE_BUTTON(remnoise, "selbut_remnoise.png", "selbut_remnoise_over.png", 124, 20);
DECLARE_BUTTON(bassLib, "but_lib_bass.png", "but_lib_bass_on.png", 70, 460);
DECLARE_BUTTON(portyLib, "but_lib_portytrack.png", "but_lib_portytrack_on.png", 240, 460);
DECLARE_BUTTON(delayFast, "but_delay_fast.png", "but_delay_fast_on.png",  560, 460);
DECLARE_BUTTON(delaySlow, "but_delay_slow.png", "but_delay_slow_on.png", 690, 460);

std::string
//quitImage, quitOverImage,
//quitInfoImage, quitInfoOverImage,
//fillnoteImage, fillnoteOverImage,
//mfxImage, mfxOverImage,
//mfx2Image, mfx2OverImage,
//monitorImage, monitorOverImage,
//scrollbackImage, scrollbackOverImage,
//hideImage, hideOverImage,
//infoButImage, infoButOverImage,
//specButImage, specButOverImage,
//normalizeImage, normalizeOverImage,
//limitImage, limitOverImage,
//recImage, recOverImage,
//stopImage, stopOverImage,
//playImage, playOverImage,
//stopplayImage, stopplayOverImage,
//zoomInImage, zoomInOverImage,
//zoomOutImage, zoomOutOverImage,
//zoomFullImage, zoomFullOverImage,
//exportImage, exportOverImage,
//exportMp3Image, exportMp3OverImage,
//importImage, importOverImage,
//addriaaImage, addriaaOverImage,
//undofxImage, undofxOverImage,
//remasterImage, remasterOverImage,
//reverbImage, reverbOverImage,
//superfiImage, superfiOverImage,
//masterImage, masterOverImage,
//fftnormImage, fftnormOverImage,
//savescreenImage, savescreenOverImage,
//liftUpImage, liftUpOverImage,
//invertImage, invertOverImage,
//remasterplayingImage, remasterplayingOverImage,
meterImage = "meter.png",
//settingsImage, settingsOverImage,
//applyImage, applyOverImage,
//cleanImage, cleanOverImage,
//loopOnImage, loopOnOverImage,
//loopOffImage, loopOffOverImage,
//onImage, onOverImage,
//offImage, offOverImage,
regulatorImage = "regulator.png", regulatorPtrImage = "regulatorptr.png", regulatorPressImage = "regulator_press.png"
//bassLibImage, bassLibImageOn,
//portyLibImage, portyLibImageOn,
//delaySlowImage, delaySlowImageOn,
//delayFastImage, delayFastImageOn
//cutToImage, cutToOverImage,
//cutOutImage, cutOutOverImage,
//muteImage, muteOverImage,
//autoNoteImage, autoNoteOverImage,
//capnoiseImage, capnoiseOverImage,
//remnoiseImage, remnoiseOverImage
;

std::string exportartist = "Tape Recorder";

std::string beepSound = "beepforme.wav";

int back;
int info;
int settingsback;
int statsback;
int soloback;
int rcal;
int rcar;
int mon;
int monbut;
int mondone[2];
//int monitor[2];
int mfxmenu;
//int quit[2];
//int quitinfo[2];
//int fillnote[2];
//int butmfx[2];
//int butmfx2[2];
//int scrollback[2];
//int hide[2];
//int infobut[2];
//int specbut[2];
//int normalize[2];
//int limit[2];
//int exportbut[2];
//int exportmp3but[2];
//int importbut[2];
//int addriaa[2];
//int undofx[2];
//int rec[2];
//int play[2];
//int stopplay[2];
//int zoomIn[2];
//int zoomOut[2];
//int zoomFull[2];
//int remaster[2];
//int remasterPlaying[2];
//int reverb[2];
//int superfi[2];
//int master[2];
//int fftnorm[2];
//int savescreen[2];
//int liftup[2];
//int invert[2];
//int cutto[2];
//int cutout[2];
//int mute[2];
//int autonote[2];
//int capnoise[2];
//int remnoise[2];
int scissors;
int meter;
//int stop[2];
//int settingsimg[2];
//int applyimg[2];
//int clean[2];
//int loopon[2];
//int loopoff[2];
//int onimg[2];
//int offimg[2];
int regulatorimg, regulatorptrimg, regulatorpressimg;
int arrowup;
int arrowdown;
//int basslib[2];
//int portylib[2];
//int delayslow[2];
//int delayfast[2];
int px1;


//////////////
// 
// 

int spFrame = 1;
int new_spFrame = 1;
int normalize_mode = 1;

////////////////////////////////////////////////////////////////////////////////
// 
// 
int spectrumLength = 0;

float spectrum[4096];

float pointsY[4096];
float prevPointsY[4096];

float pointsX[4096];
int	pointsN = 0;

int selection_begin = 0;
int selection_end = 0;
int selection_pos = 0;
bool selected = false;
bool selecting = false;

////////////////////////////////////////////////////////////////////////////////

#ifdef DEBUGSCREEN
static bool drawdebugscreen = true;
#else
static bool drawdebugscreen = false;
#endif 

//extern float greal[];
//extern float gimag[];

#include "morningfftsmoothing.h"


float stat_spectrum[1024];

void BuildStatisticsSpecturms()
{
	RecorderBuildMediumSpectrum(stat_spectrum, 512);

	FFTBuildMediumSpectrum(baserec.recbuf, baserec.bufpos, FFTLEN, true);
}

////////////////////////////////////////////////////////////////////////////////

__int64 frameChangeTime = 0;
__int64 pauseTime = 0;
const int frameDelay = 75;
const int pauseDelay = 10;
__int64 absoluteFrameChangeTime = 0;

void ChangeAppFrame(int newFrame)
{
	if (newFrame != spFrame && newFrame != new_spFrame)
	{
		if (IsRecorderWriting())
			StopRec(baserec);
		if (IsRecorderPlaying())
			StopPlayingRec();
		if (IsRecorderRemastering())
			StopRemaster();

		new_spFrame = newFrame;
		frameChangeTime = timeTicks;
		absoluteFrameChangeTime = timeTicks;
	}
}

void DrawFrameChange()
{
	int tdiff = timeTicks - frameChangeTime;
	if (tdiff < frameDelay)
	{

		float fdiff = 0.0f;

		fdiff = (float)(tdiff) / (float)(frameDelay);

		if (spFrame == new_spFrame)
		{
			fdiff = 1.0f - fdiff;
		}
		SetColor(32, 32, 32, fdiff * 255.0f);
		DrawPicture(px1, 0, 0, windowWidth, windowHeight);
	}
	else
	{
		if (spFrame != new_spFrame)
		{
			spFrame = new_spFrame;
			frameChangeTime = timeTicks;
			pauseTime = timeTicks;
		}
	}
	if (timeTicks - pauseTime < pauseDelay)
	{
		SetColor(32, 32, 32, 255);
		DrawPicture(px1, 0, 0, windowWidth, windowHeight);
	}
	// confirm we're not fireworks
	if (timeTicks - absoluteFrameChangeTime >= 600)
	{
		absoluteFrameChangeTime = 0;
		spFrame = new_spFrame;
		pauseTime = 0;
		frameChangeTime = 0;
	}
}

////////////////////////////////////////////////////////////////////////////////

void DrawMainScreen()
{
	if (DrawButton(remastermode ? remaster : remasterplaying, remasterX, remasterY))
	{
		if (remastermode != 0)
		{
			StartRemaster();
			remastermode = 0;
		}
		else
		{
			StopRemaster();
			remastermode = 1;
		}
	}

	///////////////////////////////////////////////////////////

	static int zoomMode = 0;
	int* zoomPic[3] = { zoomIn, zoomOut, zoomFull };

	if (DrawButton(zoomPic[zoomMode], zoomInX, zoomInY))
	{
		/*if (zoomInOrOut)
		{

		}
		zoomInOrOut = !zoomInOrOut;*/
		zoomMode += 1;
		if (zoomMode >= 3)
			zoomMode = 0;
	}

	bool canclick = true;

	if (IsRecorderPlaying())
	{
		canclick = false;
		SetAlpha(128);
	}

	if (DrawButton(recOrStop ? rec : stop, recX, recY, true, false, canclick))
	{
		if (recOrStop)
		{
			//BASS_ChannelPlay(songs[n].song, FALSE);
			StartRec(baserec);
			recOrStop = 0;
		}
		else
		{
			StopRec(baserec);
			recOrStop = 1;
		}
	}

	ResetColor();

	canclick = true;

	if (IsRecorderWriting())
	{
		SetAlpha(128);
		canclick = false;
	}

	if (DrawButton(playOrStop ? play : stopplay, playX, playY, true, false, canclick))
	{
		if (playOrStop)
		{
			//BASS_ChannelPlay(songs[n].song, FALSE);
			PlayRec();
			playOrStop = 0;
		}
		else
		{
			StopPlayingRec();
			playOrStop = 1;
		}
	}

	ResetColor();

	canclick = true;

	if (!RecorderCanDoFX())
	{
		SetAlpha(128);
		canclick = false;
	}

	if (!IsRecordNormalized())
		normalize_mode = 1;

	if (DrawButton(normalize_mode ? normalize : limit, normalizeX, normalizeY, true, false,canclick))
	{
		if (normalize_mode == 1)
			NormalizeRec(baserec);
		else
			LimitRec(baserec);
		normalize_mode = !normalize_mode;
	}

	if (DrawButton(addriaa, addriaaX, addriaaY, true, false, canclick))
	{
		AddRIAAToRec(baserec);
	}

	ResetColor();

	canclick = true;

	if (!RecorderCanUndo())
	{
		SetAlpha(128);
		canclick = false;
	}

	if (DrawButton(undofx, undofxX, undofxY, true, false, canclick))
	{
		UndoFXFromRec();
		normalize_mode = 1;
	}

	ResetColor();

	canclick = true;

	if (!IsRecorderIdling())
	{
		canclick = false;
		SetAlpha(128);
	}

	static bool exportwavormp3 = true;

	if (RecorderIsTrackEmpty())
	{
		if (DrawButton(import, exportWavX, exportWavY, true, false, canclick))
		{
			std::string openfile;
			if (HelperGetOpenFileName(openfile))
			{
				OpenRec(openfile.c_str());
			}
		}
	}
	else
	{
		if (DrawButton(exportwavormp3 ? exportWav : exportMp3, exportWavX, exportWavY, true, false, canclick))
		{
			SaveRec(exportwavormp3);
			exportwavormp3 = !exportwavormp3;
		}
	}

	ResetColor();

	if (DrawButton(settings, settingsX, settingsY))
	{
		//spFrame = 2;
		ChangeAppFrame(2);
	}

	if (DrawButton(quit, quitX, quitY))
	{
		PostQuitMessage(0);
	}

	if (DrawButton(hide, hideX, hideY))
	{
		Minimize();
		//ShowWindow(mainWnd, SW_MINIMIZE );
	}

	if (DrawButton(infobut, infobutX, infobutY))
	{
		//spFrame = 3;
		ChangeAppFrame(3);
		//ShowWindow(mainWnd, SW_MINIMIZE );
	}

	if (DrawButton(specbut, specbutX, specbutY) || KeyTrig(DIK_F2))
	{
		BuildStatisticsSpecturms();

		ChangeAppFrame(4);//spFrame = 4;
	}



	if (noButtonIsOver)
	{
		SetCursor(LoadCursor(0, IDC_ARROW));
	}
	else
	{
		SetCursor(LoadCursor(0, IDC_HAND));
	}

	/*
	if (KeyTrig(DIK_D))
	{
		RecorderDeviceRetrieve();
	}*/

	if (IsRecorderIdling())
	{
		if (KeyTrig(DIK_R))
		{
			StartRec(baserec);
		}
		else
		if (KeyTrig(DIK_SPACE))
		{
			if (KeyPressed(DIK_LSHIFT))
				RecorderSetLoop(true);
			PlayRec();
		}
	}
	else
	{
		if (KeyTrig(DIK_R) && IsRecorderWriting())
		{
			StopRec(baserec);
		}
		
		if (KeyTrig(DIK_SPACE) )
		{
			if (IsRecorderPlaying())
				StopPlayingRec();
			else
				if (IsRecorderWriting())
					StopRec(baserec);
		}
	}

	DWORD result = 0;//BASS_ChannelGetData( songs[n].song, spectrum, bassSpectrumLength);

	for (int i = 0; i < spectrumLength; ++i)
	{
		int rsppos = 0;
		rsppos = baserec.unipos + i - spectrumLength;
		if (rsppos < 0)
			rsppos = 0;

		spectrum[i] = baserec.recbuf[rsppos];
	}

	//BASS_Update(1);
	/*
	if (BASS_GetDevice() != bassdevice )
	{
		MessageBoxA(mainWnd, "Playing device lost!", "Error", MB_OK);
		//RecorderDeviceRetrieve();
	}

	if (BASS_RecordGetDevice() != bassrecorddevice )
	{
		MessageBoxA(mainWnd, "Recording device lost!", "Error", MB_OK);
		//RecorderDeviceRetrieve();
	}*/

	//BassDeviceCheck();

	/*
	if (KeyTrig(DIK_D))
	{
		RecorderDeviceRetrieve();
	}
	*/

	//BassDeviceCheck();

	float spmax = 0;

	for (int i = 1; i < spectrumLength; ++i)
	{
		if (spectrum[i] > spmax)
		{
			spmax = spectrum[i];
		}
	}

	for (int i = 0; i < spectrumLength; ++i)
	{
		spectrum[i] = spectrum[i] / spmax * 48.0f;
	}

	pointsN = 0;
	int lastX = -100;

	float coeff = (float)windowWidth / logf(windowWidth);

	for (int i = 1; i < windowWidth; ++i)
	{
		float x = //logf( (float) i / 1024.0f * 48000.0f ) * 79.48f - 298.94f;
			logf((float)i) * coeff;

		if (x - lastX > 1)
		{
			//SetColor(255, 0, 0, 255);
			//DrawPicture( px1, x, equalizerY - spectrum[ i ] - 3 , 2, 2);

			pointsY[pointsN] = spectrum[i];

			if (pointsY[pointsN] < 0)
				pointsY[pointsN] = 0;

			pointsX[pointsN] = x;
			pointsN += 1;

			if (pointsN > 255)
				pointsN = 255;

			lastX = x;
		}
	}

	ResetColor();

	for (int i = 0; i < spectrumLength; ++i)
	{
		float prev = prevPointsY[i];
		prevPointsY[i] = pointsY[i];
		pointsY[i] = (pointsY[i] + prev) / 2.0f;
	}

	int pointI = 0;
	float prevY = 0;

	for (float i = eqCropLeft; i < (float)(windowWidth - eqCropRight); i += 0.66f)
	{
		int i0, i1, i2, i3;
		i0 = pointI - 2;
		i1 = pointI - 1;
		i2 = pointI;
		i3 = pointI + 1;

		if (i0 < 0)
			i0 = 0;

		if (i1 < 0)
			i1 = 0;

		if (i2 > windowWidth - 1)
			i2 = windowWidth - 1;

		if (i3 > windowWidth - 1)
			i3 = windowWidth - 1;

		float d = pointsX[i2] - pointsX[i1];

		float t, y;

		if (d > 0)
		{
			t = (i - pointsX[i1]) / d;
			y = CatmullRom1D(t, pointsY[i0], pointsY[i1], pointsY[i2], pointsY[i3]);
		}
		else
		{
			t = 0.0f;
			y = pointsY[i1];
		}

		if (i > pointsX[pointI])
		{
			pointI += 1;
		}

		if (y < 0)
			y = 0;

		ResetColor();
		//SetAlpha(( 24.0f * transitionAlpha ) / 255.0f );
		//SetBlendAdditive();

		DrawPicture(px1, i, equalizerY - (prevY + y) / 2.0f, 1.0f, 1.0f);

		prevY = y;
	}

		// equalizer

//			if (spFrame == 1)
//			{
//			}

			//////////////////////////////////////////////////
			//trackWidth = 512;

	RecCalculatePeakInRegion();

		int waveformlen = 250;
		if (zoomMode == 1)
		{
			waveformlen = baserec.bufpos / 48000 + 1;
			if (IsRecorderWriting())
				waveformlen += 2;
		}

		int samplesperpx = 48000 * waveformlen / trackWidth;

		if (samplesperpx < 1)
			samplesperpx = 1;
		const int maxsamplesperpx = (48000 * 250) / trackWidth;
		if (samplesperpx > maxsamplesperpx)
			samplesperpx = maxsamplesperpx;

		if (zoomMode == 2)
			samplesperpx = 1;

		int curpos = 0;
		float curpos_rt = 0;
		if (IsRecorderPlaying())
		{
			curpos_rt = (float)(timeGetTime() - streamrec.lastplaycallback_time);
			if (curpos_rt > 100.0f)
				curpos_rt = 100.0f;
			if (curpos_rt < 0.0f)
				curpos_rt = 0.0f;
			curpos_rt *= 4.8f;
			//curpos_rt *= 4800.0f;
		}
		curpos = (baserec.unipos /* - 4800*/ + curpos_rt) / samplesperpx;
		if(zoomMode == 0 && IsRecorderIdling())
		{
			curpos = (float)(baserec.peakpos / (float)RECBUFSTANDARDSIZE) * trackWidth;
		}
		if (zoomMode == 1 && (IsRecorderIdling()))
		{
			curpos = ((float)baserec.peakpos / (float)(waveformlen * 48000)) * ((float)trackWidth);// / samplesperpx;
		}
		if (curpos < 0)
			curpos = 0;
		if (curpos > baserec.bufpos / samplesperpx)
			curpos = baserec.bufpos / samplesperpx;

		int startpos = 0;

		if (zoomMode == 2)
		{
			startpos = curpos;
			if (IsRecorderWriting())
			{
				startpos -= trackWidth;
				if (startpos < 0)
					startpos = 0;
			}
			else
			if (IsRecorderIdling())
			{
				startpos = baserec.peakpos - (trackWidth / 2);
				if (startpos < 0)
					startpos = 0;
				if (startpos > baserec.bufpos - trackWidth)
					startpos = baserec.bufpos - trackWidth;
				curpos = trackWidth / 2;
			}
			else
			{
				curpos = 0;
			}
		}

		static int clrwav[3][3] = { {0, 255, 0 }, {255, 255, 0}, {0, 255, 255} };
		
		int currentclr = cursettings.coloration;

		//				SetColor(0, 0, 0, 255);
		for (int i = 0; i < 3; ++i)
		{
			int clrwavalpha = 255;

			if (MouseInBox_WH(waveformcolorX + i * 25, waveformcolorY - 2, 14, 14))
			{
				clrwavalpha = 128;
				if (MouseClick())
				{
					currentclr = i;
					RecorderSetColoration(currentclr);
					cursettings.coloration = currentclr;
				}
			}

			if (i == currentclr)
			{
				SetColor(255, 255, 255, 255);
				DrawPicture(px1, waveformcolorX + i * 25 - 1, waveformcolorY - 2, 16, 16);
			}
			else
			{
				SetColor(128, 128, 128, 255);
				DrawPicture(px1, waveformcolorX + i * 25, waveformcolorY - 1, 14, 14);
			}

			SetColor(clrwav[i][0], clrwav[i][1], clrwav[i][2], clrwavalpha);
			DrawPicture(px1, waveformcolorX + i * 25 + 1, waveformcolorY, 12, 12);
		}

		SetColor(clrwav[currentclr][0], clrwav[currentclr][1], clrwav[currentclr][2], 255);

		DrawPicture(px1, trackX - 1, trackY, trackWidth + 2, 1);
		DrawPicture(px1, trackX - 11, trackY - 5, 10, 10);
		DrawPicture(px1, trackX + trackWidth + 2, trackY - 5, 10, 10);

		StartMesh();

		for (int i = 0; i < trackWidth - 1; ++i)
		{
			int step = 1;
			if (samplesperpx >= 64)
				step = 64;
			float vminus = 0, vplus = 0;
			ComputeWaveform(baserec, (i + startpos) * samplesperpx, (i + 1 + startpos) * samplesperpx, step, vplus, vminus);
			//float sampledb = VolumeToDb(samplevalue);
			//float sampleoff = 50 - sampledb;

			//float sampledb = 100 + VolumeToDb (vplus);
			float sampledb = vplus * trackHeight;

			//DrawPicture(px1, trackX + i, trackY - sampledb, 1, sampledb);
			AddRectToMesh(trackX + i, trackY - sampledb, 1, sampledb);

			sampledb = fabs(vminus) * trackHeight;
			//sampledb = 100 + VolumeToDb(abs(vminus));

			//DrawPicture(px1, trackX + i, trackY, 1, sampledb);
			AddRectToMesh(trackX + i, trackY, 1, sampledb);
		}

		DrawMesh(px1);

		///////////////////////////////////////////////////////////
		//
		SetColor(0, 0, 0, 255);
		DrawPicture(px1, trackX + curpos, trackY - trackHeight / 2, 1, trackHeight);

		DrawText(font, 550, 100, 750, 125, D3DCOLOR_RGBA(255, 255, 255, 128), "Rec length: %0.3f sec", baserec.bufpos / 48000.0f);

		if (IsRecorderIdling())
		{
			float recpeakoff = 0;
			recpeakoff = baserec.peak * trackHeight;

			DrawPicture(px1, trackX + curpos, trackY - recpeakoff, 6, 1);

			DrawText(font, trackX + curpos - 50, trackY - recpeakoff - 20, trackX + curpos + 140, trackY - recpeakoff + 5, D3DCOLOR_RGBA(255, 255, 255, 128), "Peak: %0.2f", baserec.peak);
		}

		//////////////////////////////////////

		DrawText(font, 600, 50, 720, 75, D3DCOLOR_RGBA(255, 255, 255, 128), RECORDER_VERSION_STRING);

		////////////////////////////////////
		float rms = ComputeRMS(baserec, baserec.unipos - 256, baserec.unipos);
		float rmsTotal = ComputeRMS(baserec, 0, baserec.unipos); // TODO: optimize
		float db = VolumeToDb(rms);
		if (db < -99.0f)
			db = -99.0f;
		float dbTotal = VolumeToDb(rmsTotal);
		if (dbTotal < -99.0f)
			dbTotal = -99.0f;
		float dbRecHealth = -16;
		float dbscalecoeff = ((meterHeight - meterOffsetY * 2) / 100.0f);
		float dbScaleLen = (100.0 + db) * dbscalecoeff;
		float dbDelimLen = (100.0 + dbRecHealth) * dbscalecoeff;
		float dbPosX, dbPosY;

		ResetColor();
		DrawPicture(meter, meterX, meterY);

		static float metercolorcoeff_prev = 0.0f;
		float metercolorcoeff = abs(db) / 100.0f;
		metercolorcoeff = (metercolorcoeff + metercolorcoeff_prev) / 2.0f;
		metercolorcoeff_prev = metercolorcoeff;

		SetColor(255 * metercolorcoeff, 255 * (1.0f - metercolorcoeff), 0, 255);
		DrawPicture(px1, meterX + meterOffsetX, meterY + meterHeight - dbScaleLen - meterOffsetY, meterWidth - meterOffsetX * 2, dbScaleLen);

		SetColor(255, 255, 255, 255);
		DrawPicture(px1, meterX + meterOffsetX, meterY + meterHeight - dbDelimLen - meterOffsetY, meterWidth - meterOffsetX * 2, 3);

		const int statsX = 690;
		const int statsY = 310;

		DrawText(font, statsX, statsY, statsX + 150, statsY + 25, D3DCOLOR_RGBA(255, 255, 255, 128), "RMS Live: %.2f", db);
		DrawText(font, statsX, statsY + 25, statsX + 150, statsY + 50, D3DCOLOR_RGBA(255, 255, 255, 128), "RMS Total: %.2f", dbTotal);

		if(KeyTrig(DIK_P))
		{
			//spFrame = 2;
			ChangeAppFrame(2);
		}

		ResetColor();

		if (DrawButton(scrollback, scrollbackX, scrollbackY))
		{
			RecorderResetPlayPos();
		}

		//
		ResetColor();
	
		bool bloop = RecorderIsLooping();
		if (DrawButton(bloop ? loopOff : loopOn, loopOnX, loopOnY))
		{
			bloop = !bloop;
			RecorderSetLoop(bloop);
		}

		canclick = !IsRecorderWriting();

		if (!canclick)
			SetAlpha(128);

		static bool rewriteOnOrOff = true;
		if (DrawButton(rewriteOnOrOff ? buton : butoff, butonX, butonY, true, false, canclick))
		{
			rewriteOnOrOff = !rewriteOnOrOff;
			RecorderSetRewriteMode(rewriteOnOrOff);
		}

		ResetColor();

		////////////////////////
		/// regulator
		static bool regulating = false;

		DrawPicture(regulating? regulatorpressimg : regulatorimg, regulatorX, regulatorY);

		//static float 
		float ptrv = (1.0f - regulatorCurrentValue) * 300.0f + 30.0f;
		float ptrx = (cosf(DegreesToRadians(-90.0f + ptrv)) + 1.0f) / 2.0f;
		float ptry = (sinf(DegreesToRadians(-90.0f + ptrv)) + 1.0f) / 2.0f;
		float regwidth = (float) pictures[regulatorimg].width;
		float regheight = (float)pictures[regulatorimg].height;

		if (MouseInACircle(regulatorX + regwidth / 2, regulatorY + regheight / 2, regulatorDiameter))
		{
			noButtonIsOver = false;
			if (MouseL())
			{
				regulating = true;
			}
			if (MouseDoubleClick())
				ptrv = (1.0f - regulatorDefaultValue) * 300.0f + 30.0f;
		}
		if (!MouseL() && regulating)
		{
			regulating = false;
		}

		if (regulating)
		{
			mouseinaction = true;
		}
		else
		{
			mouseinaction = false;
		}

		if (regulating)
		{
			float deltax = -MouseMoveX();// *20.0f;
			float deltay = (float)MouseMoveY();// *20.0f
			if (ptrv < 165.0f)
			{
				deltay = -deltay;
			}
			else
			if (ptrv > 165.0f && ptrv < 195.0)
			{
				deltay = 0.0f;
				deltax /= 4.0f;
			}
			if (ptrv < 90 || ptrv > 270.0f)
			{
				deltax = -deltax;
			}
			if ((ptrv < 105 && ptrv > 75) || (ptrv < 285 && ptrv > 255))
			{
				deltax = 0.0f;
				deltay /= 4.0f;
			}

			static float deltaprev = 0.0f;

			float delta = deltax + deltay;

			delta = (delta + deltaprev) / 2.0f;

			const float deltamax = 20.0f;
			if (delta > deltamax)
				delta = deltamax;
			if (delta < -deltamax)
				delta = -deltamax;

			deltaprev = delta;
			
			ptrv += delta;
			if (ptrv > 330)
				ptrv = 330;
			if (ptrv < 30)
				ptrv = 30;
			disableWindowMovement = true;
		}
		float regradius = regulatorDiameter / 2.0f * 0.66f;

		ptrx = ptrx * regradius * 2.0f;
		ptry = (1.0f - ptry) * regradius * 2.0f;

		// pictures[regulatorptrimg].width / 2
		ptrx = ptrx - pictures[regulatorptrimg].width / 2.0f;
		ptry = ptry - pictures[regulatorptrimg].height / 2.0f;

		ptrx += (regwidth / 2.0f - regradius);
		ptry += (regheight / 2.0f - regradius);


		DrawPicture(regulatorptrimg, (float)regulatorX + ptrx, (float)regulatorY + ptry);

		regulatorCurrentValue = 1.0f - (ptrv - 30.0f) / 300.0f;
		RecorderSetQFX(regulatorCurrentValue);
		cursettings.rq = regulatorCurrentValue;

		DrawText(font, statsX, statsY + 50, statsX + 150, statsY + 75, D3DCOLOR_RGBA(255, 255, 255, 128), "QFX: %.2f", RecorderGetQFX());

		if (DrawButton(reverb, reverbX, reverbY))
		{
			RecorderAddReverb();
		}

		if (DrawButton(superfi, superfiX, superfiY))
		{
			RecorderSuperfi();
		}

		if (DrawButton(master, masterX, masterY))
		{
			MasterRec(baserec);
		}

		if (DrawButton(fftnorm, fftnormX, fftnormY))
		{
			RECLONGOP(SmoothRecByFFT, "FFT Normalize");
			ResetInput();
		}

		if (DrawButton(liftup, liftupX, liftupY))
		{
			if(MessageBox(mainWnd, "Restore the previous tape?", "Tape Restore", MB_YESNO | MB_ICONQUESTION) == IDYES)
				LiftRec();
		}

		if (DrawButton(invert, invertX, invertY))
		{
			InvertRec();
		}


		///////////////////////////////////////////////////////////
		//if (!IsRecorderRegionSet())
		//	selected = false;

		if (zoomMode != 2)
		{

			int selection_height = (int)((float)trackHeight * baserec.peak);
			if (selection_height > trackHeight)
				selection_height = trackHeight;
			if (selection_height < trackHeight / 4)
				selection_height = trackHeight / 4;

			if (selected)
			{
				if (!selecting) {
					int trackxadj = trackX;

					// hack
					int calculatedwidth = 0;
					calculatedwidth = autonoteX + pictures[autonote[0]].width;

					if (trackxadj + selection_begin + calculatedwidth > trackX + trackWidth)
					{
						trackxadj -= calculatedwidth + selection_begin - selection_end;
					}
					if (DrawButton(cutto, trackxadj + cuttoX + selection_begin, trackY + selection_height + cuttoY))
					{
						RecorderCutToRegion();
						selected = false;
					}
					if (DrawButton(cutout, trackxadj + cutoutX + selection_begin, trackY + selection_height + cutoutY))
					{
						RecorderCutOutRegion();
						selected = false;
					}
					if (DrawButton(mute, trackxadj + muteX + selection_begin, trackY + selection_height + muteY))
					{
						RecorderMuteRegion();
						selected = false;
					}
					if (DrawButton(autonote, trackxadj + autonoteX + selection_begin, trackY + selection_height + autonoteY))
					{
						RecorderApplyAutoNote();
						selected = false;
					}

					if (DrawButton(capnoise, trackxadj + capnoiseX + selection_begin, trackY + selection_height + capnoiseY))
					{
						//RecorderApplyAutoNote();
						RecorderCaptureNoiseInRegion();
						selected = false;
					}

					if (DrawButton(remnoise, trackxadj + remnoiseX + selection_begin, trackY + selection_height + remnoiseY))
					{
						RECLONGOP(RecorderReduceNoiseInRegion, "Noise Reduction");
						//RecorderApplyAutoNote();
						selected = false;
						ResetInput();
					}

					DrawPicture(scissors, trackxadj + selection_begin, trackY + selection_height + pictures[mute[0]].height + 8);
				}
			}

			//selected = true;
			if (selecting)
			{
				//mouseinaction = true;
				disableWindowMovement = true;
				int curselpos = mouseX - trackX;
				if (curselpos < 0)
					curselpos = 0;
				if (curselpos >= trackWidth)
					curselpos = trackWidth - 1;

				if (curselpos < selection_pos)
				{
					selection_begin = curselpos;
					selection_end = selection_pos;
				}
				else
				{
					selection_begin = selection_pos;
					selection_end = curselpos;
				}

				if (!MouseL())
				{
					selecting = false;
					//mouseinaction = false;

					int selbegin_samples = 0, selend_samples = 0;


					selbegin_samples = samplesperpx * selection_begin;
					selend_samples = samplesperpx * selection_end;
					RecorderSetRegion(selbegin_samples, selend_samples);
				}
			}

			static int prevZoomMode = 0;
			if (selected && prevZoomMode != zoomMode)
			{

					// recalc on zoom change
					int selbegin_samples;
					int selend_samples;
					RecorderGetRegion(selbegin_samples, selend_samples);
					if (selection_end - selection_begin > 0)
					{
						selection_begin = selbegin_samples / samplesperpx;
						selection_end = selend_samples / samplesperpx;
						selection_pos = selection_begin;
					}
					else
					{
						selection_begin = selbegin_samples / samplesperpx;
						selection_end = selection_begin;
						selection_pos = selection_begin;
					}
			}
			prevZoomMode = zoomMode;

			if (MouseInBox_WH(trackX, trackY - selection_height, trackWidth, selection_height * 2) && !selecting && !mouseinaction)
			{
				if (MouseDoubleClick())
				{
					selected = true;
					selecting = false;
					selection_pos = 0;
					selection_begin = 0;
					selection_end = trackWidth;
					RecorderSetRegion(0, trackWidth * samplesperpx);
				}
				else
				if (MouseL())
				{
					selected = true;
					selecting = true;
					selection_pos = mouseX - trackX;
					selection_begin = selection_pos;
					selection_end = selection_pos;
					RecorderResetRegion();
				}
			}
			else
			{
				if (MouseClick() && noButtonIsOver)
				{
					selected = false;
					RecorderResetRegion();
				}
			}
			if (selected)
			{
				SetColor(255, 255, 255, 96);
				DrawPicture(px1, trackX + selection_begin, trackY - selection_height, selection_end - selection_begin, selection_height * 2);
				SetColor(255, 255, 255, 128);
				DrawPicture(px1, trackX + selection_begin, trackY - selection_height, 1, selection_height * 2);
				DrawPicture(px1, trackX + selection_end, trackY - selection_height, 1, selection_height * 2);
				ResetColor();
			}
		}
		/*else
		{
			if (selection_begin == selection_end)
			{
				selected = false;
				selecting = false;
			}
		}*/

		//if (KeyTrig(DIK_E))
		//{
		//	RecorderApplyAutoNote();
		//}

		if (drawdebugscreen)
		{
			for (int i = 0; i < recpeaks.size(); ++i)
			{
				SetColor(recpeaks[i].energy * 255.0f * 10.0f, 0, 0, 64);
				DrawPicture(px1, trackX + recpeaks[i].pos / samplesperpx, trackY - 50, 1, 100);
			}
			ResetColor();
			if (MouseL())
			{
				recpeaks.clear();
			}
		}

		//if (KeyTrig(DIK_F3))
		//{
//			SmoothRecByFFT();
//		}

					// mfx

		static bool openmenu = false;

		if (openmenu)
		{
			currentInputFrame += 1;
			if (DrawButton(butmfx2, butmfxX, butmfxY) || KeyTrig(DIK_ESCAPE))
			{
				openmenu = false;
				ChangeInputFrame(0);
			}

			const int maxShownMfxs = 7;

			float x, y, w, h, hp;
			w = pictures[mfxmenu].width;
			h = 20;
			x = butmfxX;
			y = butmfxY - 5 - pictures[mfxmenu].height;
			hp = pictures[mfxmenu].height;

			ResetColor();
			//SetColor(0, 32, 0, 255);
			DrawPicture(mfxmenu, x, y);
			ResetColor();
			for (int i = 0; i < std::min(mfxNumber, maxShownMfxs); ++i)
			{
				float lx, ly, lw, lh;
				lx = x + 5;
				ly = y + 30 + i * 24;
				lw = w - 10;
				lh = h;

				SetColor(200, 200, 200, 255);

				std::string mfx_str = "";
				mfx_str += mfx[i]->GetEffectName();
				if (MouseInBox_WH(lx, ly, lw, lh))
				{
					SetColor(220, 220, 220, 255);
					if (MouseClick())
					{
						curmfx = i;
						ChangeInputFrame(1);
						//mfx[i]->ProcessEffect(baserec.recbuf, baserec.bufpos);

						openmenu = false;
					}
				}
				DrawPicture(px1, lx, ly, lw, lh);
				//SetColor(50, 50, 50, 255);
				DrawText(font, lx, ly, lx + lw, ly + lh, D3DCOLOR_RGBA(50, 50, 50, 255), mfx_str.c_str());
				ResetColor();
			}

			if (MouseClick() && !MouseInBox_WH(x, y, w, hp))
			{
				openmenu = false;
				ChangeInputFrame(0);
			}

			currentInputFrame -= 1;
		}
		else
		{
			if (DrawButton(butmfx, butmfxX, butmfxY))
			{
				openmenu = true;
				ChangeInputFrame(1);
			}
		}


		currentInputFrame += 1;

		if (curmfx >= 0)
		{
			SetColor(0, 0, 0, 64);
			DrawPicture(px1, 0, 0, windowWidth, windowHeight);
			ResetColor();
			DrawMFX(curmfx);
		}

		currentInputFrame -= 1;


		static bool openmon = false;

		if (DrawButton(monitor, monitorX, monitorY) || KeyTrig(DIK_F3))
		{
			openmon = true;
			ChangeInputFrame(1);
			RecStartMonitoring();
		}

		currentInputFrame += 1;

		if (openmon)
		{
			int x, y;
			x = (windowWidth - pictures[soloback].width) / 2;
			y = (windowHeight - pictures[soloback].height) / 2;

			ResetColor();
			DrawPicture(soloback, x, y);
			DrawPicture(rcal, x + 32, y + 64);
			DrawPicture( RecorderIsTrueStereo() ? rcar : rcal, x + 192, y + 64);
			DrawPicture(mon, x + 96, y + 64);
			DrawPicture(mon, x + 256, y + 64);
			static float reg1 = 1.0f, reg2 = 1.0f;
			RecorderGetLevels(reg1, reg2);
			float y1 = (1.0f - reg1) * 103.0f;
			float y2 = (1.0f - reg2) * 103.0f;
			DrawPicture(monbut, x + 96 + 38, y + 64 + y1);
			DrawPicture(monbut, x + 256 + 38, y + 64 + y2);

			SetColor(0, 255, 0, 255);
			static int blinktime = 0;
			blinktime += timeDt;
			if (blinktime < 350)
			{
				DrawPicture(px1, x + 92 + 4, y + 21 + 4, 8, 8);
			}
			else
				if (blinktime > 700)
				{
					blinktime = 0;
				}
			ResetColor();

			float monl, monr;
			RecorderGetMonitoringLevels(monl, monr);

			float yy1, yy2;
			yy1 = monl * 100.0f;
			yy2 = monr * 100.0f;

			SetColor(0, 255, 0, 255);
			DrawPicture(px1, x + 96 + 8, y + 64 + 8 + 100.0f - yy1, 14, yy1);

			DrawPicture(px1, x + 256 + 8, y + 64 + 8 + 100.0f - yy2, 14, yy2);


			ResetColor();


			static bool regulating1 = false;

			static bool regulating2 = false;

			if (MouseInBox_WH(x + 96 + 38, y + 64 + y1, 30, 17) && !regulating2)
			{
				if (MouseL())
				{
					regulating1 = true;
				}
				else
				{
					SetColor(255, 255, 255, 96.0f);
					DrawPicture(px1, x + 96 + 38, y + 64 + y1, 30, 17);
					ResetColor();
				}
				if (MouseDoubleClick())
				{
					reg1 = 0.77f;
				}
			}

			if (regulating1)
			{
				float mid = 1.0f - fabs(reg1 * 2.0f - 1.0f);
				SetColor((1.0f - reg1) * 255.0f * (1.0f - mid), 255.0f * reg1 * (1.0f - mid), mid * 255.0f, 96.0f);
				if (!MouseL())
					regulating1 = false;
				reg1 -= MouseMoveY() / 240.0f;
				if (reg1 < 0.0f)
					reg1 = 0.0f;
				if (reg1 > 1.0f)
					reg1 = 1.0f;
				DrawPicture(px1, x + 96 + 38 + 1, y + 64 + y1 + 1, 28, 15);
				ResetColor();
			}

			if (MouseInBox_WH(x + 256 + 38, y + 64 + y2, 30, 17) && !regulating1)
			{
				if (MouseL())
				{
					regulating2 = true;
				}
				else
				{
					SetColor(255, 255, 255, 96.0f);
					DrawPicture(px1, x + 256 + 38, y + 64 + y2, 30, 17);
					ResetColor();
				}
				if (MouseDoubleClick())
				{
					reg2 = 0.77f;
				}
			}

			if (regulating2)
			{
				float mid = 1.0f - fabs(reg2 * 2.0f - 1.0f);
				SetColor((1.0f - reg2) * 255.0f * (1.0f - mid), 255.0f * reg2 * (1.0f - mid), mid * 255.0f, 96.0f);
				if (!MouseL())
					regulating2 = false;
				reg2 -= MouseMoveY() / 240.0f;
				if (reg2 < 0.0f)
					reg2 = 0.0f;
				if (reg2 > 1.0f)
					reg2 = 1.0f;
				DrawPicture(px1, x + 256 + 38 + 1, y + 64 + y2 + 1, 28, 15);
				ResetColor();
			}

			RecorderSetLevels(reg1, reg2);

			ResetColor();

			std::string devicestring = devRecName;
			devicestring.resize(64);
			devicestring = "Current device:\n" + devicestring;
			DrawText(font, x + 50, y + 200, x + 450, y + 235, D3DCOLOR_RGBA(0, 0, 0, 255), devicestring.c_str());

			DrawText(font, x + 330, y + 65, x + 475, y + 85, D3DCOLOR_RGBA(0, 0, 0, 255), RecorderIsTrueStereo() ? "True stereo: yes" : "True stereo: no");

			if (DrawButton(mondone, x+360, y+100) || KeyTrig(DIK_ESCAPE))
			{
				openmon = false;
				ChangeInputFrame(0);
				RecEndMonitoring();
			}

		}

		currentInputFrame -= 1;
}

////////////////////////////////////////////////////////////////////////////////

static int devPos = 0;
static int recDevPos = 0;
static const int maxDevicesOnTheScreen = 8;

void DrawSettingsScreen()
{
	//RecorderDeviceRetrieve();

	DeviceCheck();

	DrawPicture(settingsback, 0, 0);

	bool devicechanged = false;
	int devNum = curDevNum, recDevNum = curRecDevNum;

	int sizediff = allDevRecNames.size() - maxDevicesOnTheScreen;

	if (sizediff > 0)
	{
		bool isover = false;
		if (MouseInBox_WH(50, 125 + 1, 350, 18))
		{
			isover = true;
			if (MouseClick())
			{
				recDevPos -= 1;
				if (recDevPos < 0)
					recDevPos = 0;
			}
		}
		DrawPicture(px1, 50, 125 + 1, 350, 18);

		if (isover)
			SetAlpha(192);

		DrawPicture(arrowup, 200 + 15, 127);

		ResetColor();

		isover = false;
		if (MouseInBox_WH(50, 145 + maxDevicesOnTheScreen * 20 + 1, 350, 18))
		{
			isover = true;
			if (MouseClick())
			{
				recDevPos += 1;
				if (recDevPos > sizediff)
					recDevPos = sizediff;
			}
		}
		DrawPicture(px1, 50, 145 + maxDevicesOnTheScreen * 20 + 1, 350, 18);

		if (isover)
			SetAlpha(192);

		DrawPicture(arrowdown, 200 + 15, 147 + maxDevicesOnTheScreen * 20);

		ResetColor();
	}

	sizediff = allDevNames.size() - maxDevicesOnTheScreen;

	if(sizediff > 0)
	{
		bool isover = false;
		if (MouseInBox_WH(500, 125 + 1, 350, 18))
		{
			isover = true;
			if (MouseClick())
			{
				devPos -= 1;
				if (devPos < 0)
					devPos = 0;
			}
		}
		DrawPicture(px1, 500, 125 + 1, 350, 18);

		if (isover)
			SetAlpha(192);

		DrawPicture(arrowup, 650 + 15, 127);

		ResetColor();

		isover = false;
		if (MouseInBox_WH(500, 145 + maxDevicesOnTheScreen * 20 + 1, 350, 18))
		{
			isover = true;
			if (MouseClick())
			{
				devPos += 1;
				if (devPos > sizediff)
					devPos = sizediff;
			}
		}
		DrawPicture(px1, 500, 145 + maxDevicesOnTheScreen * 20 + 1, 350, 18);

		if (isover)
			SetAlpha(192);

		DrawPicture(arrowdown, 650 + 15, 147 + maxDevicesOnTheScreen * 20);

		ResetColor();

	}

	for (int i = 0; i < maxDevicesOnTheScreen; ++i)
	{
		int id = i + recDevPos;

		if (id < 0)
			break;

		if (id >= allDevRecNames.size())
			break;

		std::string devname = allDevRecNames[id];

		ResetColor();

		if (MouseInBox_WH(50, 145 + i * 20 + 1, 350, 18))
		{
			if (MouseClick())
			{
				if (allDevRecNames[id] != devRecName)
				{
					//BASS_RecordSetDevice(i);
					devRecName = allDevRecNames[id];
					recDevNum = id;
					devicechanged = true;
				}
			}
			else
			{
				SetColor(128, 128, 128, 255);
			}
		}

		if ( curRecDevNum == id)
			SetColor(128, 128, 128, 255);

		DrawPicture(px1, 50, 145 + i * 20 + 1, 350, 18);

		ResetColor();

		devname.resize(32);

		DrawText(font, 50, 145 + i * 20, 400, 145 + i * 20 + 20, D3DCOLOR_RGBA(0, 0, 0, 255), devname.c_str());
	}

	for (int i = 0; i < maxDevicesOnTheScreen; ++i)
	{
		int id = i + devPos;

		if (id < 0)
			break;

		if (id >= allDevNames.size())
			break;

		std::string devname = allDevNames[id];

		ResetColor();

		if (MouseInBox_WH(500, 145 + i * 20 + 1, 350, 18))
		{
			if (MouseClick())
			{
				if (allDevNames[id] != devName)
				{
					//RecorderDeviceRetrieve(i, curRecDevNum);
					//BASS_SetDevice(i);
					devName = allDevNames[id];
					devNum = id;
					devicechanged = true;
				}
			}
			else
			{
				SetColor(128, 128, 128, 255);
			}
		}

		if (curDevNum == id)
			SetColor(128, 128, 128, 255);


		DrawPicture(px1, 500, 145 + i * 20 + 1, 350, 18);

		ResetColor();

		devname.resize(32);

		DrawText(font, 500, 145 + i * 20, 850, 145 + i * 20 + 20, D3DCOLOR_RGBA(0, 0, 0, 255), devname.c_str());
	}

	if (devicechanged)
	{

		gaudio->SetDevice(devNum);
		gaudio->SetRecDevice(recDevNum);

		for(int i=0; i < 16; ++i)
			RecorderDeviceRetrieve(devNum, recDevNum);

		curDevNum = devNum;
		curRecDevNum = recDevNum;
		//BASS_SetDevice(devNum);

		ZeroMemory(cursettings.device, 256);
		ZeroMemory(cursettings.recdevice, 256);

		memcpy(cursettings.device, allDevNames[devNum].c_str(), std::min((int)allDevNames[devNum].size(),256));
		memcpy(cursettings.recdevice, allDevRecNames[recDevNum].c_str(), std::min((int)allDevRecNames[recDevNum].size(), 256));

	}

	int librarynumber = GetCurrentAudioLibraryNumber();

	if (DrawChecker(bassLib, bassLibX, bassLibY, librarynumber == 1))
	{
#ifdef REC64BIT
		MessageBoxA(mainWnd, "BASS Library is switched off in the 64bit version.", "Sorry!", MB_OK | MB_ICONINFORMATION);
#else
		RefreshDeviceChoice();
		librarynumber = 1;
		SwitchAudioLibrary(librarynumber, mainWnd, RECBUFFERDELAYMS);
		cursettings.audiolibrary = librarynumber;
		ResetSavedDevices();
#endif
	}

	if (DrawChecker(portyLib, portyLibX, portyLibY, librarynumber == 0))
	{
		RefreshDeviceChoice();
		librarynumber = 0;
		SwitchAudioLibrary(librarynumber, mainWnd, RECBUFFERDELAYMS);
		cursettings.audiolibrary = librarynumber;
		ResetSavedDevices();
	}

	/////////////////////

	int delaymode = cursettings.delaymode;

	if (DrawChecker(delaySlow, delaySlowX, delaySlowY, delaymode == 1))
	{
		delaymode = 1;
		RecorderSetStretchSamples(tapeSlowdownMode2Samples);
		cursettings.delaymode = delaymode;
	}

	if (DrawChecker(delayFast, delayFastX, delayFastY, delaymode == 0))
	{
		delaymode = 0;
		RecorderSetStretchSamples(tapeSlowdownSamples);
		cursettings.delaymode = delaymode;
	}

	////////////////////////

	if (DrawButton(apply, applyX, applyY) || KeyTrig(DIK_ESCAPE))
	{
		//for (int i = 0; i < 16; ++i)
		//{
			//HRECORD recrehash = BASS_RecordStart(48000, 1, 0, 0, 0);
			//BASS_ChannelUpdate(recrehash, 500);
			//BASS_ChannelStop(recrehash);
		//}
		//RecorderDeviceRetrieve();
		//spFrame = 1;
		ChangeAppFrame(1);
	}

	if (DrawButton(clean, cleanX, cleanY))
	{
		RecCleanTapes(5);
		ResetCurrentSettings();
		ApplyCurrentSettings();
		MessageBox(mainWnd, "Recording tapes cleaned", "Success!", MB_OK);
	}
}

////////////////////////////////////////////////////////////////////////////////


void DrawInfoScreen()
{
	DrawPicture(info, 0, 0);

	if(DrawButton(quitinfo, quitinfoX, quitinfoY) || KeyTrig(DIK_ESCAPE))
	{
		//spFrame = 1;
		ChangeAppFrame(1);
	}
}

void MakeScreenshot(std::string filename = "")
{
	if (filename == "")
	{
		filename = getDocumentsFileName("screenshot.png");
	}
					IDirect3DSurface9* backbuffer = NULL;
				IDirect3DSurface9* surface = NULL;

				HRESULT hr = d3dd->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &backbuffer);

				if (SUCCEEDED(hr)) 
				{
					D3DSURFACE_DESC desc;
					backbuffer->GetDesc(&desc);

					hr = d3dd->CreateOffscreenPlainSurface(
						desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &surface, NULL
					);

					if (SUCCEEDED(hr)) {
						hr = d3dd->GetRenderTargetData(backbuffer, surface);

						if (SUCCEEDED(hr)) {
							D3DXSaveSurfaceToFile(filename.c_str(), D3DXIFF_PNG, surface, NULL, NULL);

							std::string message = "Screenshot saved at [" + filename + "]!";
							MessageBoxA(mainWnd, message.c_str(), "Saved!", MB_OK | MB_ICONINFORMATION);
						}

						surface->Release();
					}

					backbuffer->Release();
				}

}

std::string note_amp, note_instr, note_mic, note_pre, note_spkr;
char notebuf[256] = { 0 };

static HWND dlgWnd = 0;

INT_PTR CALLBACK RecNotesDialogProc(HWND hwndDlg,
	UINT message,
	WPARAM wParam,
	LPARAM lParam)
{
	dlgWnd = hwndDlg;

	switch (message)
	{
	case WM_INITDIALOG:
		SetDlgItemText(dlgWnd, IDC_NOTEAMP, note_amp.c_str());
		SetDlgItemText(dlgWnd, IDC_NOTEINSTR, note_instr.c_str());
		SetDlgItemText(dlgWnd, IDC_NOTEMIC, note_mic.c_str());
		SetDlgItemText(dlgWnd, IDC_NOTEPRE, note_pre.c_str());
		SetDlgItemText(dlgWnd, IDC_NOTESPKR, note_spkr.c_str());

		SendMessage(GetDlgItem(dlgWnd, IDC_FILL), BM_SETSTYLE, BS_PUSHBUTTON | BS_DEFPUSHBUTTON, 0);
		SetFocus(dlgWnd);
		return false;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		//case IDOK:
		case IDC_FILL:

			GetDlgItemText(dlgWnd, IDC_NOTEAMP, notebuf, 256);
			note_amp = notebuf;

			GetDlgItemText(dlgWnd, IDC_NOTEINSTR, notebuf, 256);
			note_instr = notebuf;

			GetDlgItemText(dlgWnd, IDC_NOTEMIC, notebuf, 256);
			note_mic = notebuf;

			GetDlgItemText(dlgWnd, IDC_NOTEPRE, notebuf, 256);
			note_pre = notebuf;

			GetDlgItemText(dlgWnd, IDC_NOTESPKR, notebuf, 256);
			note_spkr = notebuf;

			EndDialog(dlgWnd, 0);
			return FALSE;
		}
		break;

	case WM_CLOSE:
		EndDialog(dlgWnd, 0);
		return FALSE;
	}
	return FALSE;
}

void DrawStatisticsScreen()
{
	DrawPicture(statsback, 0, 0);

	SetColor(255, 255, 255, 255);

	const float graphX = windowWidth / 2 - 256, graphY = 180, graphWidth = 512, graphHeight = 66;

	DrawPicture(px1, graphX, graphY - graphHeight, graphWidth, graphHeight * 2);

	static const float frequencies[12] = { 150, 300, 600, 800, 1000, 1500, 2000, 4000, 8000, 12000, 16000, 18000 };

	int index = 0;
	bool drawn = false;

	SetColor(0, 0, 0, 64);

	DrawPicture(px1, graphX, graphY, graphWidth, 1);
	DrawPicture(px1, graphX, graphY - 16.5f, graphWidth, 1);
	DrawPicture(px1, graphX, graphY + 16.5f, graphWidth, 1);

	for (int i = 0; i < 512; ++i)
	{
		if ((float)i / 512.0f > frequencies[index] / 18000.0f)
		{
			SetColor(0, 0, 0, 64);
			DrawPicture(px1, graphX + i, graphY - graphHeight, 1, graphHeight * 2);

			index += 1;
			drawn = false;
		}
		if (index == 5 && !drawn)
		{
			//SetColor(255, 255, 255, 255);
			DrawText(font, graphX + i, graphY + graphHeight, graphX + i + 30, graphY + graphHeight + 20, D3DCOLOR_RGBA(255, 255, 255, 255), "1kHz");
			drawn = true;
		}

		if (index == 8 && !drawn)
		{
			DrawText(font, graphX + i, graphY + graphHeight, graphX + i + 30, graphY + graphHeight + 20, D3DCOLOR_RGBA(255, 255, 255, 255), "4kHz");
			drawn = true;
		}

		if (index == 9 && !drawn)
		{
			DrawText(font, graphX + i, graphY + graphHeight, graphX + i + 30, graphY + graphHeight + 20, D3DCOLOR_RGBA(255, 255, 255, 255), "8kHz");
			drawn = true;
		}

		if (index == 11 && !drawn)
		{
			DrawText(font, graphX + i, graphY + graphHeight, graphX + i + 40, graphY + graphHeight + 20, D3DCOLOR_RGBA(255, 255, 255, 255), "16kHz");
			drawn = true;
		}

		SetColor(0, 0, 0, 255);

		//float ioff = (float)i / 2.0f;
		float len = stat_spectrum[i] * 33.0f;
		DrawPicture(px1, graphX + i, graphY - len, 1, 1);

	}

	float multiplier = 60.0f;

	for (int i = 1; i < FFTLEN / 2 + 1; ++i)
	{
		SetColor(fft_spec_real[i] * multiplier * 255.0f, fft_spec_imag[i] * multiplier * 255.0f, 0.0, 255);
		DrawPicture(px1, graphX + i - 1, graphY + graphHeight + 32, 1, 25);
	}
	
	ResetColor();

	float notesX  = 315, notesY = 327;
	const float notesYoffset = 23;

	DrawText(font, notesX, notesY, notesX + 150, notesY + 20, D3DCOLOR_RGBA(255, 255, 255, 255), note_amp.c_str());
	notesY += notesYoffset;

	DrawText(font, notesX, notesY, notesX + 150, notesY + 20, D3DCOLOR_RGBA(255, 255, 255, 255), note_instr.c_str());
	notesY += notesYoffset;

	DrawText(font, notesX, notesY, notesX + 150, notesY + 20, D3DCOLOR_RGBA(255, 255, 255, 255), note_mic.c_str());
	notesY += notesYoffset;

	DrawText(font, notesX, notesY, notesX + 150, notesY + 20, D3DCOLOR_RGBA(255, 255, 255, 255), note_pre.c_str());
	notesY += notesYoffset;

	DrawText(font, notesX, notesY, notesX + 150, notesY + 20, D3DCOLOR_RGBA(255, 255, 255, 255), note_spkr.c_str());
	notesY += notesYoffset;


	ResetColor();

	static bool makescreenshot = false;
	static std::string screenshotfilename;

	if (!makescreenshot)
	{
		if (DrawButton(savescreen, savescreenX, savescreenY) || KeyTrig(DIK_RETURN))
		{
			if (HelperGetSaveFileName(screenshotfilename))
			{
				makescreenshot = true;
			}
			ResetInput();
		}
	}
	else
	{
		MakeScreenshot(screenshotfilename);
		makescreenshot = false;
	}

	if (DrawButton(fillnote, fillnoteX, fillnoteY) || KeyTrig(DIK_F2))
	{
		DialogBox(mainInstance, MAKEINTRESOURCE(IDD_RECNOTES), mainWnd, RecNotesDialogProc);
		ResetInput();
	}

	if (KeyTrig(DIK_ESCAPE))
	{
		//spFrame = 1;
		ChangeAppFrame(1);
	}
}
////////////////////////////////////////////////////////////////////////////////
CurrentSettings cursettings;

void SaveCurrentSettings()
{
	FILE* file = fopen(getAppFileName("currentsettings.bin"), "wb+");
	if (file != 0)
	{
		fwrite(&cursettings, sizeof(CurrentSettings), 1, file);
		fclose(file);
	}
}

void ResetCurrentSettings()
{
	cursettings.structversion = CURRENTSETTINGSVERSION;
	cursettings.coloration = 0;
	cursettings.audiolibrary = 0;
	cursettings.delaymode = 0;
	cursettings.rq = regulatorDefaultValue;
	ZeroMemory(cursettings.device, 256);
	ZeroMemory(cursettings.recdevice, 256);
}

void ApplyCurrentSettings()
{
	RecorderSetColoration(cursettings.coloration);
	regulatorCurrentValue = cursettings.rq;
	RecorderSetQFX(cursettings.rq);
	SwitchAudioLibrary(cursettings.audiolibrary, mainWnd, RECBUFFERDELAYMS);
	if(cursettings.delaymode == 0)
		RecorderSetStretchSamples(tapeSlowdownSamples);
	else
		RecorderSetStretchSamples(tapeSlowdownMode2Samples);
	DeviceCheck();
}

void RestoreCurrentSettings()
{
	FILE* file = fopen(getAppFileName("currentsettings.bin"), "rb");
	if (file != 0)
	{
		if (fread(&cursettings, sizeof(CurrentSettings), 1, file) != 1)
		{
			ResetCurrentSettings();
		}
		if (cursettings.structversion != CURRENTSETTINGSVERSION)
		{
			ResetCurrentSettings();
		}

		fclose(file);
	}
	else
	{
		ResetCurrentSettings();
	}
}

////////////////////////////////////////////////////////////////////////////////

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, char*, int)
{
	DWORD loadingtime = timeGetTime();
	mainInstance = hInst;

	InitFolders();

	ResetCurrentSettings();

	RestoreCurrentSettings();

	InitLog("errorlog.txt");
	WriteToLog("Portable Tape Recorder, log started...");

	//WriteToLog("Size of short: %i", sizeof(short));

	TiXmlDocument doc;

	bool doloadsettings = true;
	if ( ! doc.LoadFile("portabletaperecordersettings.xml") )
	{
		MessageBoxA(mainWnd, "Settings file [portabletaperecordersettings.xml] failed", "Sorry!", MB_ICONERROR | MB_OK);
		doloadsettings = false;
	}
	
	TiXmlElement* elem = 0;

	if (doloadsettings)
	{
		elem = doc.RootElement();

		if (!elem->Attribute("w", &windowWidth))
			windowWidth = 900;

		if (!elem->Attribute("h", &windowHeight))
			windowHeight = 550;

		diskName = elem->Attribute("name");
		if (!diskName)
			diskName = "PortableTapeRecorder";

		diskDesc = elem->Attribute("desc");
		if (!diskDesc)
			diskDesc = "Portable Tape Recorder";
	}


	///////////////////////////////////////////////////////////////

	WNDCLASS wc = { 0, ProccessWindow, 0, 0, hInst, LoadIcon(hInst, MAKEINTRESOURCE(IDI_ICON1)), 0, CreateSolidBrush(RGB(0,0,0)), 0, diskName };
	 
	if(!RegisterClass(&wc))
		return -1;

	mainWnd = CreateWindowEx(WS_EX_APPWINDOW, diskName, diskName, WS_POPUP | WS_BORDER | WS_GROUP, 0, 0, windowWidth, windowHeight, 0, 0, hInst, 0);

	//HMENU hMenu = GetSystemMenu(mainWnd, FALSE);
	//DeleteMenu(hMenu, SC_MINIMIZE, MF_BYCOMMAND);
	//DeleteMenu(hMenu, SC_MAXIMIZE, MF_BYCOMMAND);
	//DeleteMenu(hMenu, SC_RESTORE,  MF_BYCOMMAND);

	if ( ! mainWnd )
	{
		MessageBoxA(0, "Window failed!", "Sorry!", MB_ICONERROR | MB_OK);
		return -1;
	}

  RECT windowRect, clientRect;

  GetWindowRect( mainWnd, & windowRect );
  GetClientRect( mainWnd, & clientRect );

  int realWindowWidth, realWindowHeight;

  realWindowWidth = windowWidth * 2 - clientRect.right;
  realWindowHeight = windowHeight * 2 - clientRect.bottom;

  RECT desktopRect;

  GetWindowRect( GetDesktopWindow(), & desktopRect );

  //int windowLeft, windowTop; 

  windowLeft = (desktopRect.right - desktopRect.left - realWindowWidth) / 2;
  windowTop = (desktopRect.bottom - desktopRect.top - realWindowHeight) / 2;

  SetWindowPos
  (
    mainWnd, 
    GetTopWindow(0), 
    windowLeft, 
    windowTop, 
    realWindowWidth, 
    realWindowHeight, 
    SWP_SHOWWINDOW
  );

	SetCursor(LoadCursor(0,IDC_ARROW));

	SetForegroundWindow(mainWnd);

	InitNotifyIconData(hInst);

	//////////////////////////////////////////////////////////////////

	if ( ! InitD3D(mainWnd) )
	{
		MessageBoxA(mainWnd, "D3D failed", "Sorry!", MB_ICONERROR | MB_OK);
		return -1;
	}

	loading = LoadPicture("images/loading.png");

	DrawStartupScreen();

	//RecCleanTapes();

	//////////////////////////////////////////////////////////////////

	if( ! InitInput(hInst, mainWnd) )
	{
		MessageBoxA(mainWnd, "DInput failed", "Sorry!", MB_ICONERROR | MB_OK);
		return -1;
	}

	//////////////////////////////////////////////////////

	allDevNames.reserve(16);
	allDevRecNames.reserve(16);

	// init bass with default device, at 44.1khz, default flags, main window, default class
	//if (! BASS_Init(-1, 48000, BASS_DEVICE_MONO, mainWnd, 0))

	SetInitialAudioLibrary(cursettings.audiolibrary);

	if( !gaudio->Init(mainWnd, RECBUFFERDELAYMS) )
	{
		MessageBoxA(0, "Audio library failed!", "Sorry!", MB_ICONERROR | MB_OK);
		return -1;
	}

	//BASS_Start();

	//BASS_Start();

	TiXmlElement* temp;

	if (doloadsettings)
	{
		temp = elem->FirstChildElement("settings");

		while (temp)
		{

			const char* id = temp->Attribute("id");

			if (!id)
				break;

			if (strcmp(id, "exporttags") == 0)
			{
				exportartist = temp->Attribute("artist");
			}


			if (strcmp(id, "adcsetup") == 0)
			{
				temp->Attribute("tapeSlowdownSamples", &tapeSlowdownSamples);
				temp->Attribute("tapeSlowdownMode2Samples", &tapeSlowdownMode2Samples);
				if (tapeSlowdownSamples < 0)
					tapeSlowdownSamples = 0;
				if (tapeSlowdownSamples > 10)
					tapeSlowdownSamples = 10;
				if (tapeSlowdownMode2Samples < 0)
					tapeSlowdownMode2Samples = 0;
				if (tapeSlowdownMode2Samples > 10)
					tapeSlowdownMode2Samples = 10;
				temp->Attribute("adcIntMaxNatural", &adcIntMaxNatural);
				if (adcIntMaxNatural == 0)
					adcIntMaxNatural = 32500;
			}

			temp = temp->NextSiblingElement("settings");
		}
	}

	RecorderSetStretchSamples(tapeSlowdownSamples);

	if (doloadsettings)
	{
		temp = elem->FirstChildElement("regulator");

		while (temp)
		{

			const char* id = temp->Attribute("id");

			if (!id)
				break;

			if (strcmp(id, "RQ") == 0)
			{
				temp->Attribute("defaultvalue", &regulatorDefaultValue);
				if (regulatorDefaultValue < 0.1)
					regulatorDefaultValue = 0.1;
				if (regulatorDefaultValue > 1.0)
					regulatorDefaultValue = 1.0;
				regulatorCurrentValue = regulatorDefaultValue;
				temp->Attribute("x", &regulatorX);
				temp->Attribute("y", &regulatorY);
				temp->Attribute("diameter", &regulatorDiameter);
				regulatorImage = temp->Attribute("image");
				regulatorPressImage = temp->Attribute("onPress");
				regulatorPtrImage = temp->Attribute("imagePtr");
			}

			temp = temp->NextSiblingElement("regulator");
		}

	}

	regulatorCurrentValue = cursettings.rq;
	if (regulatorCurrentValue == 0.0)
		regulatorCurrentValue = regulatorDefaultValue;

	if (doloadsettings)
	{
		temp = elem->FirstChildElement("button");

		while (temp)
		{
			const char* id = temp->Attribute("id");

			if (!id)
				break;

			if (strcmp(id, "quit") == 0)
			{
				temp->Attribute("x", &quitX);
				temp->Attribute("y", &quitY);
				quitImage = temp->Attribute("image");
				quitOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "quitinfo") == 0)
			{
				temp->Attribute("x", &quitinfoX);
				temp->Attribute("y", &quitinfoY);
				quitinfoImage = temp->Attribute("image");
				quitinfoOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "fillnote") == 0)
			{
				temp->Attribute("x", &fillnoteX);
				temp->Attribute("y", &fillnoteY);
				fillnoteImage = temp->Attribute("image");
				fillnoteOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "scrollback") == 0)
			{
				temp->Attribute("x", &scrollbackX);
				temp->Attribute("y", &scrollbackY);
				scrollbackImage = temp->Attribute("image");
				scrollbackOverImage = temp->Attribute("onMouseOver");
			}




			if (strcmp(id, "hide") == 0)
			{
				temp->Attribute("x", &hideX);
				temp->Attribute("y", &hideY);
				hideImage = temp->Attribute("image");
				hideOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "info") == 0)
			{
				temp->Attribute("x", &infobutX);
				temp->Attribute("y", &infobutY);
				infobutImage = temp->Attribute("image");
				infobutOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "spec") == 0)
			{
				temp->Attribute("x", &specbutX);
				temp->Attribute("y", &specbutY);
				specbutImage = temp->Attribute("image");
				specbutOverImage = temp->Attribute("onMouseOver");
			}



			if (strcmp(id, "addriaa") == 0)
			{
				temp->Attribute("x", &addriaaX);
				temp->Attribute("y", &addriaaY);
				addriaaImage = temp->Attribute("image");
				addriaaOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "undofx") == 0)
			{
				temp->Attribute("x", &undofxX);
				temp->Attribute("y", &undofxY);
				undofxImage = temp->Attribute("image");
				undofxOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "apply") == 0)
			{
				temp->Attribute("x", &applyX);
				temp->Attribute("y", &applyY);
				applyImage = temp->Attribute("image");
				applyOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "clean") == 0)
			{
				temp->Attribute("x", &cleanX);
				temp->Attribute("y", &cleanY);
				cleanImage = temp->Attribute("image");
				cleanOverImage = temp->Attribute("onMouseOver");
			}


			if (strcmp(id, "settings") == 0)
			{
				temp->Attribute("x", &settingsX);
				temp->Attribute("y", &settingsY);
				settingsImage = temp->Attribute("image");
				settingsOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "reverb") == 0)
			{
				temp->Attribute("x", &reverbX);
				temp->Attribute("y", &reverbY);
				reverbImage = temp->Attribute("image");
				reverbOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "superfi") == 0)
			{
				temp->Attribute("x", &superfiX);
				temp->Attribute("y", &superfiY);
				superfiImage = temp->Attribute("image");
				superfiOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "master") == 0)
			{
				temp->Attribute("x", &masterX);
				temp->Attribute("y", &masterY);
				masterImage = temp->Attribute("image");
				masterOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "fftnorm") == 0)
			{
				temp->Attribute("x", &fftnormX);
				temp->Attribute("y", &fftnormY);
				fftnormImage = temp->Attribute("image");
				fftnormOverImage = temp->Attribute("onMouseOver");
			}


			if (strcmp(id, "savescreen") == 0)
			{
				temp->Attribute("x", &savescreenX);
				temp->Attribute("y", &savescreenY);
				savescreenImage = temp->Attribute("image");
				savescreenOverImage = temp->Attribute("onMouseOver");
			}


			if (strcmp(id, "liftup") == 0)
			{
				temp->Attribute("x", &liftupX);
				temp->Attribute("y", &liftupY);
				liftupImage = temp->Attribute("image");
				liftupOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "invert") == 0)
			{
				temp->Attribute("x", &invertX);
				temp->Attribute("y", &invertY);
				invertImage = temp->Attribute("image");
				invertOverImage = temp->Attribute("onMouseOver");
			}


			if (strcmp(id, "cutto") == 0)
			{
				temp->Attribute("x", &cuttoX);
				temp->Attribute("y", &cuttoY);
				cuttoImage = temp->Attribute("image");
				cuttoOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "cutout") == 0)
			{
				temp->Attribute("x", &cutoutX);
				temp->Attribute("y", &cutoutY);
				cutoutImage = temp->Attribute("image");
				cutoutOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "mute") == 0)
			{
				temp->Attribute("x", &muteX);
				temp->Attribute("y", &muteY);
				muteImage = temp->Attribute("image");
				muteOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "autonote") == 0)
			{
				temp->Attribute("x", &autonoteX);
				temp->Attribute("y", &autonoteY);
				autonoteImage = temp->Attribute("image");
				autonoteOverImage = temp->Attribute("onMouseOver");
			}


			if (strcmp(id, "capnoise") == 0)
			{
				temp->Attribute("x", &capnoiseX);
				temp->Attribute("y", &capnoiseY);
				capnoiseImage = temp->Attribute("image");
				capnoiseOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "remnoise") == 0)
			{
				temp->Attribute("x", &remnoiseX);
				temp->Attribute("y", &remnoiseY);
				remnoiseImage = temp->Attribute("image");
				remnoiseOverImage = temp->Attribute("onMouseOver");
			}

			if (strcmp(id, "monitor") == 0)
			{
				temp->Attribute("x", &monitorX);
				temp->Attribute("y", &monitorY);
				monitorImage = temp->Attribute("image");
				monitorOverImage = temp->Attribute("onMouseOver");
			}


			temp = temp->NextSiblingElement("button");
		}

		temp = elem->FirstChildElement("switch");

		while (temp)
		{
			const char* id = temp->Attribute("id");

			if (!id)
				break;

			if (strcmp(id, "rec") == 0)
			{
				temp->Attribute("x", &recX);
				temp->Attribute("y", &recY);
				recImage = temp->Attribute("image1");
				recOverImage = temp->Attribute("onMouseOver1");
				stopImage = temp->Attribute("image2");
				stopOverImage = temp->Attribute("onMouseOver2");
			}

			if (strcmp(id, "play") == 0)
			{
				temp->Attribute("x", &playX);
				temp->Attribute("y", &playY);
				playImage = temp->Attribute("image1");
				playOverImage = temp->Attribute("onMouseOver1");
				stopplayImage = temp->Attribute("image2");
				stopplayOverImage = temp->Attribute("onMouseOver2");
			}

			if (strcmp(id, "zoom") == 0)
			{
				temp->Attribute("x", &zoomInX);
				temp->Attribute("y", &zoomInY);
				zoomInImage = temp->Attribute("image1");
				zoomInOverImage = temp->Attribute("onMouseOver1");
				zoomOutImage = temp->Attribute("image2");
				zoomOutOverImage = temp->Attribute("onMouseOver2");
				zoomFullImage = temp->Attribute("image3");
				zoomFullOverImage = temp->Attribute("onMouseOver3");
			}

			if (strcmp(id, "remaster") == 0)
			{
				temp->Attribute("x", &remasterX);
				temp->Attribute("y", &remasterY);
				remasterImage = temp->Attribute("image1");
				remasterOverImage = temp->Attribute("onMouseOver1");
				remasterplayingImage = temp->Attribute("image2");
				remasterplayingOverImage = temp->Attribute("onMouseOver2");
			}

			if (strcmp(id, "normalize") == 0)
			{
				temp->Attribute("x", &normalizeX);
				temp->Attribute("y", &normalizeY);
				normalizeImage = temp->Attribute("image1");
				normalizeOverImage = temp->Attribute("onMouseOver1");
				limitImage = temp->Attribute("image2");
				limitOverImage = temp->Attribute("onMouseOver2");

			}


			if (strcmp(id, "loop") == 0)
			{
				temp->Attribute("x", &loopOnX);
				temp->Attribute("y", &loopOnY);
				loopOnImage = temp->Attribute("image1");
				loopOnOverImage = temp->Attribute("onMouseOver1");
				loopOffImage = temp->Attribute("image2");
				loopOffOverImage = temp->Attribute("onMouseOver2");
			}

			if (strcmp(id, "export") == 0)
			{
				temp->Attribute("x", &exportWavX);
				temp->Attribute("y", &exportWavY);
				exportWavImage = temp->Attribute("image1");
				exportWavOverImage = temp->Attribute("onMouseOver1");
				exportMp3Image = temp->Attribute("image2");
				exportMp3OverImage = temp->Attribute("onMouseOver2");
				importImage = temp->Attribute("image3");
				importOverImage = temp->Attribute("onMouseOver3");

			}

			if (strcmp(id, "onoff") == 0)
			{
				temp->Attribute("x", &butonX);
				temp->Attribute("y", &butonY);
				butonImage = temp->Attribute("image1");
				butonOverImage = temp->Attribute("onMouseOver1");
				butoffImage = temp->Attribute("image2");
				butoffOverImage = temp->Attribute("onMouseOver2");
			}

			if (strcmp(id, "mfx") == 0)
			{
				temp->Attribute("x", &butmfxX);
				temp->Attribute("y", &butmfxY);
				butmfxImage = temp->Attribute("image1");
				butmfxOverImage = temp->Attribute("onMouseOver1");
				butmfx2Image = temp->Attribute("image2");
				butmfx2OverImage = temp->Attribute("onMouseOver2");
			}

			temp = temp->NextSiblingElement("switch");
		}

		temp = elem->FirstChildElement("meter");

		if (temp)
		{
			temp->Attribute("x", &meterX);
			temp->Attribute("y", &meterY);
			temp->Attribute("w", &meterWidth);
			temp->Attribute("h", &meterHeight);
			temp->Attribute("offsetx", &meterOffsetX);
			temp->Attribute("offsety", &meterOffsetY);

			meterImage = temp->Attribute("image");
		}

		temp = elem->FirstChildElement("track");

		if (temp)
		{
			temp->Attribute("x", &trackX);
			temp->Attribute("y", &trackY);
			temp->Attribute("w", &trackWidth);
			temp->Attribute("h", &trackHeight);
		}

		temp = elem->FirstChildElement("equalizer");

		if (temp)
		{
			temp->Attribute("y", &equalizerY);
			temp->Attribute("cropLeft", &eqCropLeft);
			temp->Attribute("cropRight", &eqCropRight);
		}

		///////////////////////////////////////////////////////
		// 
		temp = elem->FirstChildElement("resources");

		while (temp)
		{
			const char* id = temp->Attribute("id");

			if (!id)
				break;

			if (strcmp(id, "beep") == 0)
			{
				beepSound = temp->Attribute("sound");
			}

			temp = temp->NextSiblingElement("resources");
		}

		///////////////////////////////////////////////////////
	// 
		temp = elem->FirstChildElement("checker");

		while (temp)
		{
			const char* id = temp->Attribute("id");

			if (!id)
				break;

			if (strcmp(id, "basslib") == 0)
			{
				bassLibImage = temp->Attribute("image1");
				bassLibOverImage = temp->Attribute("image2");
				temp->Attribute("x", &bassLibX);
				temp->Attribute("y", &bassLibY);
			}

			if (strcmp(id, "portytracklib") == 0)
			{
				portyLibImage = temp->Attribute("image1");
				portyLibOverImage = temp->Attribute("image2");
				temp->Attribute("x", &portyLibX);
				temp->Attribute("y", &portyLibY);
			}


			if (strcmp(id, "delayslow") == 0)
			{
				delaySlowImage = temp->Attribute("image1");
				delaySlowOverImage = temp->Attribute("image2");
				temp->Attribute("x", &delaySlowX);
				temp->Attribute("y", &delaySlowY);
			}

			if (strcmp(id, "delayfast") == 0)
			{
				delayFastImage = temp->Attribute("image1");
				delayFastOverImage = temp->Attribute("image2");
				temp->Attribute("x", &delayFastX);
				temp->Attribute("y", &delayFastY);
			}



			temp = temp->NextSiblingElement("checker");
		}
	}

	RecorderSetColoration(cursettings.coloration);


	//////////////////////////////////////////////////////////////

	if (doloadsettings)
	{
		temp = elem->FirstChildElement("icon");

		if (temp)
		{
			DeleteFile("PortableTapeRecorder.backup.exe");

			//
			std::string iconName;
			iconName = temp->Attribute("image");

			// current dir
			char currentDir[256] = { 0 };

			GetCurrentDirectory(256, currentDir);

			// current exe
			char currentExe[256] = { 0 };

			GetModuleFileName(0, currentExe, 256);

			std::string newExe;

			newExe = currentDir;
			newExe += "\\PortableTapeRecorder.backup.exe";

			MoveFile(currentExe, newExe.c_str());

			CopyFile(newExe.c_str(), currentExe, FALSE);

			// code by ryadovoy
			// http://forum.sources.ru/index.php?showtopic=129351

			ResourceUpdater updater;
			updater.SetExecutableFileName(currentExe);

			std::string iconFileName;
			iconFileName = currentDir;
			iconFileName += "/images/" + iconName;

			updater.SetIconFileName(iconFileName.c_str());

			LONG err = updater.UpdateResources();

			if (err)
			{
				FILE* log;
				log = fopen("IconChangeError.txt", "w+");
				fprintf(log, "Error code: %i\n", err);
				fclose(log);
			}

		}


	}
	//////////////////////////////////////////////////////////////

	///////////////////////////////////////////////////////////////

	back = LoadPicture("images/back.png");
	//back = LoadPicture("images/back.png");

	//back = picturesNumber++;
	//RetrievePictureFromCode("images/back.png", pictures[back] );

	//BakePictureToCode(pictures[back], "images/back.png");

	info = LoadPicture("images/info.png");

	settingsback = LoadPicture("images/settings.png");

	statsback = LoadPicture("images/statsback.png");

	soloback = LoadPicture("images/soloback.png");
	rcal = LoadPicture("images/rcal.png");
	rcar = LoadPicture("images/rcar.png");
	mon = LoadPicture("images/mon.png");
	monbut = LoadPicture("images/monbut.png");
	mondone[0] = LoadPicture("images/mondone.png");
	mondone[1] = LoadPicture("images/mondone_over.png");

	mfxmenu = LoadPicture("images/mfxmenu.png");

	quit[0] = LoadPicture("images/" + quitImage);
	quit[1] = LoadPicture("images/" + quitOverImage);

	quitinfo[0] = LoadPicture("images/" + quitinfoImage);
	quitinfo[1] = LoadPicture("images/" + quitinfoOverImage);

	fillnote[0] = LoadPicture("images/" + fillnoteImage);
	fillnote[1] = LoadPicture("images/" + fillnoteOverImage);

	butmfx[0] = LoadPicture("images/" + butmfxImage);
	butmfx[1] = LoadPicture("images/" + butmfxOverImage);

	butmfx2[0] = LoadPicture("images/" + butmfx2Image);
	butmfx2[1] = LoadPicture("images/" + butmfx2OverImage);

	monitor[0] = LoadPicture("images/" + monitorImage);
	monitor[1] = LoadPicture("images/" + monitorOverImage);

	scrollback[0] = LoadPicture("images/" + scrollbackImage);
	scrollback[1] = LoadPicture("images/" + scrollbackOverImage);

	hide[0] = LoadPicture("images/" + hideImage);
	hide[1] = LoadPicture("images/" + hideOverImage);

	infobut[0] = LoadPicture("images/" + infobutImage);
	infobut[1] = LoadPicture("images/" + infobutOverImage);

	specbut[0] = LoadPicture("images/" + specbutImage);
	specbut[1] = LoadPicture("images/" + specbutOverImage);


	normalize[0] = LoadPicture("images/" + normalizeImage);
	normalize[1] = LoadPicture("images/" + normalizeOverImage);

	limit[0] = LoadPicture("images/" + limitImage);
	limit[1] = LoadPicture("images/" + limitOverImage);

	exportWav[0] = LoadPicture("images/" + exportWavImage);
	exportWav[1] = LoadPicture("images/" + exportWavOverImage);

	exportMp3[0] = LoadPicture("images/" + exportMp3Image);
	exportMp3[1] = LoadPicture("images/" + exportMp3OverImage);

	import[0] = LoadPicture("images/" + importImage);
	import[1] = LoadPicture("images/" + importOverImage);


	addriaa[0] = LoadPicture("images/" + addriaaImage);
	addriaa[1] = LoadPicture("images/" + addriaaOverImage);

	undofx[0] = LoadPicture("images/" + undofxImage);
	undofx[1] = LoadPicture("images/" + undofxOverImage);

	rec[0] = LoadPicture("images/" + recImage);
	rec[1] = LoadPicture("images/" + recOverImage);

	play[0] = LoadPicture("images/" + playImage);
	play[1] = LoadPicture("images/" + playOverImage);

	stopplay[0] = LoadPicture("images/" + stopplayImage);
	stopplay[1] = LoadPicture("images/" + stopplayOverImage);

	zoomIn[0] = LoadPicture("images/" + zoomInImage);
	zoomIn[1] = LoadPicture("images/" + zoomInOverImage);

	zoomOut[0] = LoadPicture("images/" + zoomOutImage);
	zoomOut[1] = LoadPicture("images/" + zoomOutOverImage);

	zoomFull[0] = LoadPicture("images/" + zoomFullImage);
	zoomFull[1] = LoadPicture("images/" + zoomFullOverImage);

	remaster[0] = LoadPicture("images/" + remasterImage);
	remaster[1] = LoadPicture("images/" + remasterOverImage);

	remasterplaying[0] = LoadPicture("images/" + remasterplayingImage);
	remasterplaying[1] = LoadPicture("images/" + remasterplayingOverImage);

	meter = LoadPicture("images/" + meterImage);

	scissors = LoadPicture("images/scissors.png");

	stop[0] = LoadPicture("images/" + stopImage);
	stop[1] = LoadPicture("images/" + stopOverImage);

	apply[0] = LoadPicture("images/" + applyImage);
	apply[1] = LoadPicture("images/" + applyOverImage);

	clean[0] = LoadPicture("images/" + cleanImage);
	clean[1] = LoadPicture("images/" + cleanOverImage);

	settings[0] = LoadPicture("images/" + settingsImage);
	settings[1] = LoadPicture("images/" + settingsOverImage);

	reverb[0] = LoadPicture("images/" + reverbImage);
	reverb[1] = LoadPicture("images/" + reverbOverImage);

	superfi[0] = LoadPicture("images/" + superfiImage);
	superfi[1] = LoadPicture("images/" + superfiOverImage);

	master[0] = LoadPicture("images/" + masterImage);
	master[1] = LoadPicture("images/" + masterOverImage);

	fftnorm[0] = LoadPicture("images/" + fftnormImage);
	fftnorm[1] = LoadPicture("images/" + fftnormOverImage);

	savescreen[0] = LoadPicture("images/" + savescreenImage);
	savescreen[1] = LoadPicture("images/" + savescreenOverImage);

	liftup[0] = LoadPicture("images/" + liftupImage);
	liftup[1] = LoadPicture("images/" + liftupOverImage);

	invert[0] = LoadPicture("images/" + invertImage);
	invert[1] = LoadPicture("images/" + invertOverImage);

	cutto[0] = LoadPicture("images/" + cuttoImage);
	cutto[1] = LoadPicture("images/" + cuttoOverImage);

	cutout[0] = LoadPicture("images/" + cutoutImage);
	cutout[1] = LoadPicture("images/" + cutoutOverImage);

	mute[0] = LoadPicture("images/" + muteImage);
	mute[1] = LoadPicture("images/" + muteOverImage);

	autonote[0] = LoadPicture("images/" + autonoteImage);
	autonote[1] = LoadPicture("images/" + autonoteOverImage);

	capnoise[0] = LoadPicture("images/" + capnoiseImage);
	capnoise[1] = LoadPicture("images/" + capnoiseOverImage);

	remnoise[0] = LoadPicture("images/" + remnoiseImage);
	remnoise[1] = LoadPicture("images/" + remnoiseOverImage);

	loopOn[0] = LoadPicture("images/" + loopOnImage);
	loopOn[1] = LoadPicture("images/" + loopOnOverImage);

	loopOff[0] = LoadPicture("images/" + loopOffImage);
	loopOff[1] = LoadPicture("images/" + loopOffOverImage);

	buton[0] = LoadPicture("images/" + butonImage);
	buton[1] = LoadPicture("images/" + butonOverImage);

	butoff[0] = LoadPicture("images/" + butoffImage);
	butoff[1] = LoadPicture("images/" + butoffOverImage);

	regulatorimg = LoadPicture("images/" + regulatorImage);
	regulatorpressimg = LoadPicture("images/" + regulatorPressImage);
	regulatorptrimg = LoadPicture("images/" + regulatorPtrImage);

	arrowup = LoadPicture("images/arrowup.png");
	arrowdown = LoadPicture("images/arrowdown.png");

	bassLib[0] = LoadPicture("images/" + bassLibImage);
	bassLib[1] = LoadPicture("images/" + bassLibOverImage);

	portyLib[0] = LoadPicture("images/" + portyLibImage);
	portyLib[1] = LoadPicture("images/" + portyLibOverImage);

	delaySlow[0] = LoadPicture("images/" + delaySlowImage);
	delaySlow[1] = LoadPicture("images/" + delaySlowOverImage);

	delayFast[0] = LoadPicture("images/" + delayFastImage);
	delayFast[1] = LoadPicture("images/" + delayFastOverImage);


	px1 = LoadPicture("images/1px.png");

	/////////////////////////////////////////////////////////del//////
	
	DWORD bassSpectrumLength;

	if ( windowWidth < 512 ) 
	{
		spectrumLength = 512;
		bassSpectrumLength = BASS_DATA_FFT1024;
	}
	else
	if ( windowWidth < 1024 )
	{
		spectrumLength = 1024;
		bassSpectrumLength = BASS_DATA_FFT2048;
	}
	else
	if( windowWidth < 2048 ) 
	{
		spectrumLength = 2048;
		bassSpectrumLength = BASS_DATA_FFT4096;
	}

	ZeroMemory(spectrum, sizeof(spectrum));
	ZeroMemory(pointsX, sizeof(pointsX));
	ZeroMemory(pointsY, sizeof(pointsY));
	ZeroMemory(prevPointsY, sizeof(prevPointsY));

	//////////////////////////////////

	beepforme = LoadSound("sounds/" + beepSound);

	if ( beepforme != -1 )
	{
		RecorderLoadBeepSound(sounds[beepforme].sampledata, sounds[beepforme].length);
	}

	//WriteToLog("Sound len: %i", sounds[beepforme].length);

	///////////////////////////////////////////////////////////////

	/*if (!BASS_RecordInit(-1))
	{
		MessageBoxA(0, "Recording failed!", "Sorry!", MB_ICONERROR | MB_OK);
		return -1;
	}*/

	/*if (!BASS_SetConfig(BASS_CONFIG_BUFFER, 250))
	{
		WriteToLog("BASS SetConfig at app init failed.");
	}*/
	
	/*if (!BASS_SetConfig(BASS_CONFIG_REC_BUFFER, RECBUFFERDELAYMS))
	{
		WriteToLog("BASS SetConfig at app init failed.");
	}*/

	InitRec(baserec);

	////////////////////////////////////////////////////////////////

	InitialDeviceCheck();

	//static DWORD bassdevice = BASS_GetDevice();
	
	//static DWORD bassrecorddevice = BASS_RecordGetDevice();

	BuildResourceLink("precompiledresources/resources.cpp");

	///////////////////////////////////////////////////////////////

	LoadMFXs("mfxlist.xml");

	///////////////////////////////////////////////////////////////
 
	loadingtime = timeGetTime() - loadingtime;

	WriteToLog("Loading time: %i ms", loadingtime);

	///////////////////////////////////////////////////////////////
	
	MSG msg = { 0 };

	while(msg.message != WM_QUIT) 
	{
		if(PeekMessage(&msg, 0, 0, 0, 0)) 
		{
			if(GetMessage(&msg, 0, 0, 0)) 
			{
				TranslateMessage(&msg);
				DispatchMessage (&msg);
			}
		} 
		else 
		{
			DWORD time0 = timeGetTime();

			currentInputFrame = 0;

			UpdateInput(mainWnd);
			
			RecorderDebugCheck();

			if (IsRecorderWriting())
				normalize_mode = 1;

			d3dd->Clear(0,0, D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER, 0xFF000000, 0, 0);
			d3dd->BeginScene();

			DrawPicture(back, 0, 0, windowWidth, windowHeight);
			
			static int n = 0;
			
			disableWindowMovement = false;

			noButtonIsOver = true;

			//
			uint transitionAlpha = 255;

			ResetColor(); // set alpha back

			//
			//spFrame = 1;//( spFrame + 1 ) % 2;
			//

			if (spFrame == 1)
			{
				DrawMainScreen();
			}
			else if (spFrame == 2)
			{
				//RecorderDeviceRetrieve(-1, -1);
				DrawSettingsScreen();
			}
			else if (spFrame == 3)
			{
				DrawInfoScreen();
			}
			else if (spFrame == 4)
			{
				DrawStatisticsScreen();
			}
			if (KeyTrig(DIK_F1))
			{
				//spFrame = 3;
				ChangeAppFrame(3);
			}
		
			/////////////////////////////////////////////////////////////
			
			/*
			does work
			if (KeyPressed(DIK_R))
			{
				RecorderDeviceRetrieve();
			}*/



			// window move

			static int mouseDownTime = 0;
			static int mouseRemX = 0;
			static int mouseRemY = 0;

			if( MouseL() && noButtonIsOver && !disableWindowMovement)
			{
				bool rem = false;

				if ( mouseDownTime < 200 )
				{
					rem = true;
				}

				mouseDownTime += timeDt;

				if( mouseDownTime > 200 )
				{					
					if ( rem ) 
					{
						mouseRemX = mouseX;
						mouseRemY = mouseY;
						rem = false;
					}

					windowLeft = cursorX - mouseRemX;
					windowTop = cursorY - mouseRemY;

					SetWindowPos
					(
						mainWnd, 
						GetTopWindow(0), 
						windowLeft, 
						windowTop, 
						0, 
						0, 
						SWP_NOSIZE | SWP_SHOWWINDOW 
					);

				}
			}
			else
			{
				mouseDownTime = 0;
			}

			if (KeyPressed(DIK_LCONTROL) && KeyTrig(DIK_D))
			{
				drawdebugscreen = !drawdebugscreen;
			}

			if (drawdebugscreen)
			{
				SetColor(150, 150, 150, 255);

				DrawPicture(px1, 0, 0, 200, 85);

				DrawText(font, 0, 0, 200, 25, D3DCOLOR_RGBA(255, 128, 128, 255), "[debugscreen ctrl+d]");

				DrawText(font, 0, 20, 200, 40, D3DCOLOR_RGBA(255, 255, 255, 255), "FPS: %0.3f sec", timeFps);

				DrawText(font, 0, 40, 200, 60, D3DCOLOR_RGBA(255, 255, 255, 255), "Samples: %i", RecorderGetLastSamplesNumber());

				int trollorjoush = RecorderGetTrollOrJoushState();

				D3DCOLOR clr = 0;
				if (trollorjoush == 1)
					clr = D3DCOLOR_RGBA(0, 0, 255, 255);//SetColor(0, 0, 255, 255);
				else
					if (trollorjoush == -1)
						clr = D3DCOLOR_RGBA(255, 0, 0, 255);//SetColor(255, 0, 0, 255);
					else
						if (trollorjoush == 0)
							clr = D3DCOLOR_RGBA(0, 255, 0, 255);

				DrawText(font, 0, 60, 200, 80, clr, (trollorjoush > 0) ? "Stab: Troll" : ((trollorjoush < 0) ? "Stab: Joush" : "Stab: Knight"));
			}

			DrawFireworks();

			DrawFrameChange();

			SetBlendNormal();
			ResetColor();

			d3dd->EndScene();
			if(d3dd->Present(0, 0, 0, 0) == D3DERR_DEVICELOST ) {
			#ifndef _DEBUG
				PostQuitMessage(0);
			#endif
			}

			if (KeyTrig(DIK_F11))
			{
				MakeScreenshot();
			}


//			if (KeyTrig(DIK_F4))
//			{
//			}

			//
			if (KeyPressed(DIK_ESCAPE))
			{
				if (spFrame == 1)
				{
					if (MessageBox(mainWnd, "Quit the Recorder?", "Qutting", MB_YESNO | MB_ICONQUESTION) == IDYES)
						PostQuitMessage(0);
				}
			}

			DWORD error = gaudio->GetError();

			if (error != 0)
			{
				WriteToLog("Audio Library error at the cycle: %i", error);

				if (!RecorderDeviceRetrieve(curDevNum, curRecDevNum))
				{
					WriteToLog("Failed to retrieve the device with the current device choice");
					if (!RecorderDeviceRetrieve(-1, -1))
					{
						WriteToLog("Failed to retrieve the device with the default device choice");
						static char errmessage[256];
						sprintf(errmessage, "Device error: %i and failed to retrieve!", error);
						MessageBoxA(mainWnd, errmessage, "Error", MB_OK);
						PostQuitMessage(0);
					}
				}
			}

			//
			WriteRec();

			//std::this_thread::sleep_for(std::chrono::microseconds(6));

			// calc time

			float deltaInSeconds;
			

			timeDt = timeGetTime() - time0;
			deltaInSeconds = (float) timeDt / 1000.0f; 
			timeFps = (1.0f / deltaInSeconds);

		  float sleep = ( 1.0f / timeMaximumFps ) - deltaInSeconds;

			 if(sleep > 0.0f )//&& IsRecorderIdling())
			 {
				Sleep( sleep * 1000.0f);			
			 }
			 /*else
			 {
				 //int mcssleep = (int)(sleep * 1000000.0f);
				 std::this_thread::sleep_for(std::chrono::microseconds(2500));
			 }*/

			// recalc after sleep

			timeDt = timeGetTime() - time0;
			deltaInSeconds = (float) timeDt / 1000.0f; 
			timeFps = (1.0f / deltaInSeconds);
			
			timeTicks += timeDt;

			RecorderUpdate(deltaInSeconds);
		}
	}

	if( !IsWindowVisible( mainWnd ) )
  {
    Shell_NotifyIcon(NIM_DELETE, &notifyIconData);
  }
	
	FreeMFXs();

	//SaveRec();

	FreeSounds();

	gaudio->Free();

	DestroyWindow(mainWnd);

	SaveCurrentSettings();

	CloseLog();

	return 0;
}

//////////////////////////////////////////////////////////////////////////////////////
//// MORNING PORTABLE TAPE RECORDER FOR YOU
//////////////////////////////////////////////////////////////////////////////////////

int MyAppInterface::LoadPicture(const char* filename)
{
	return ::LoadPicture(filename);
}

void MyAppInterface::DrawPicture(int n, float x, float y, float w, float h)
{
	::DrawPicture(n, x, y, w, h);
}

int MyAppInterface::GetWindowWidth()
{
	return windowWidth;
}

int MyAppInterface::GetWindowHeight()
{
	return windowHeight;
}

bool MyAppInterface::DrawButton(int* pics, float x, float y)
{
	return (bool)(::DrawButton(pics, x, y) == 1);
}

void MyAppInterface::DrawString(const char* str, float l, float t, float r, float b)
{
	::DrawText(font, l, t, r, b, curclr, str);
}

void MyAppInterface::ApplyEffect(MorningFX* fx, bool longorshotop)
{
	RecorderSetMFX(fx);
	if (longorshotop)
	{
		RECLONGOP(RecorderApplyMFX, fx->GetEffectName());
	}
	else
	{
		RecorderApplyMFX();
	}
//	CloseEffect();
}

void MyAppInterface::CloseEffect()
{
	curmfx = -1;
	ChangeInputFrame(0);
}

void MyAppInterface::ReportEffectProgress(float prog)
{
	RecorderReportProgress(prog);
}

bool MyAppInterface::KeyPressed(int k)
{
	return ::KeyPressed(k);
}

bool MyAppInterface::KeyTrigged(int k)
{
	return ::KeyTrig(k);
}

bool MyAppInterface::MouseL()
{
	return ::MouseL();
}

bool MyAppInterface::MouseClick()
{
	return ::MouseClick();
}

bool MyAppInterface::MouseDoubleClick()
{
	return ::MouseDoubleClick();
}

int MyAppInterface::MouseX()
{
	return (int)mouseX;
}

int MyAppInterface::MouseY()
{
	return (int)mouseY;
}

int MyAppInterface::MouseMoveX()
{
	return ::MouseMoveX();
}

int MyAppInterface::MouseMoveY()
{
	return ::MouseMoveY();
}

bool MyAppInterface::MouseInBox(int x, int y, int w, int h)
{
	return ::MouseInBox_WH(x, y, w, h);
}

void MyAppInterface::SetColor(int r, int g, int b, int a)
{
	curclr = D3DCOLOR_RGBA(r, g, b, a);
	::SetColor(r, g, b, a);
}

void MyAppInterface::ResetColor()
{
	curclr = 0xffffffff;
	::ResetColor();
}

MyAppInterface appinterface;