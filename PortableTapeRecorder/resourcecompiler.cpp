
#include "resourcecompiler.h"

#include "main.h"

#include <fstream>

PrecompiledResource* precompiledresources[256];
int precompiledResourcesNumber;

bool RetrieveSoundFromCode(const char* filename, Sound& snd)
{
	bool found = false;
	for (int i = 0; i < precompiledResourcesNumber; ++i)
	{
		PrecompiledResource* rc = precompiledresources[i];
		if (rc->filename == filename)
		{
			PrecompiledSound* rcsnd = reinterpret_cast<PrecompiledSound*>(rc);
			snd = rcsnd->snd;
			found = true;
		}
	}
	return found;
}

bool RetrievePictureFromCode(const char* filename, Picture& pic)
{
	bool found = false;
	for (int i = 0; i < precompiledResourcesNumber; ++i)
	{
		PrecompiledResource* rc = precompiledresources[i];
		if (rc->filename == filename)
		{
			PrecompiledPicture* rcpic = reinterpret_cast<PrecompiledPicture*>(rc);
			IDirect3DTexture9* texture;
			HRESULT hr = D3DXCreateTextureFromFileInMemory(d3dd, rcpic->picdata, rcpic->piclength, &texture);
				//Ex//rcpic->picdata, rcpic->piclength, D3DX_FROM_FILE, D3DX_FROM_FILE, 1, 0,
				//D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, D3DX_FILTER_NONE,
				//D3DX_FILTER_NONE, 0x00000000, 0, 0, &texture);

			if (FAILED(hr))
			{
				found = false;
			}
			else
			{
				pic = rcpic->pic;
				pic.texture = texture;
				found = true;
			}
		}
	}
	return found;
}

static int bakedResourcesNumber = 0;

bool BakeSoundToCode(Sound& snd, const char* filename)
{
#ifndef DOBAKERESOURCES
	return false;
#endif
	char resfilename[256];
	sprintf(resfilename, "precompiledresources/resource%04i.cpp", bakedResourcesNumber);

	std::ofstream fout;
	fout.open(resfilename, std::ios_base::out | std::ios_base::trunc);

	fout << "#include \"../resourcecompiler.h\"" << std::endl;
	fout << std::endl;
	fout << "static int RES_LEN" << bakedResourcesNumber << " = " << snd.length << "; " << std::endl;
	fout << std::endl;
	fout << "static float RES_DATA" << bakedResourcesNumber << "[" << snd.length << "] = {" << std::endl;
	for (int i = 0; i < snd.length; ++i)
	{
		char fvbuf[256];
		sprintf(fvbuf, "%1.96ff", snd.sampledata[i]);
		fout << fvbuf << ", " << std::endl;
	}
	fout << "}; " << std::endl;
	fout << std::endl;
	fout << "PrecompiledSound res" << bakedResourcesNumber << "( \"" << filename << "\", RES_LEN" << bakedResourcesNumber << ", RES_DATA" << bakedResourcesNumber << ");" << std::endl;

	bakedResourcesNumber += 1;

	fout << std::endl;
	fout.close();
	return true;
}

bool BakePictureToCode(Picture& pic, const char* filename)
{
#ifndef DOBAKERESOURCES
	return false;
#endif

	ID3DXBuffer* dbuffer;
	HRESULT hr = D3DXSaveTextureToFileInMemory(&dbuffer, D3DXIFF_PNG, pic.texture, 0);
	if (FAILED(hr))
		return false;

	char resfilename[256];
	sprintf(resfilename, "precompiledresources/resource%04i.cpp", bakedResourcesNumber);

	std::ofstream fout;
	fout.open(resfilename, std::ios_base::out | std::ios_base::trunc);

	fout << "#include \"../resourcecompiler.h\"" << std::endl;
	fout << std::endl;
	fout << "static int PIC_W" << bakedResourcesNumber << " = " << pic.width << "; " << std::endl;
	fout << "static int PIC_H" << bakedResourcesNumber << " = " << pic.height << "; " << std::endl;
	fout << "static int RES_LEN" << bakedResourcesNumber << " = " << dbuffer->GetBufferSize() << "; " << std::endl;
	fout << std::endl;

	int ressize = dbuffer->GetBufferSize();
	unsigned char* res = (unsigned char*)dbuffer->GetBufferPointer();

	int datasize = ressize / 4;
	if (ressize - datasize * 4 > 0)
		datasize += 1;

	fout << "static unsigned RES_DATA" << bakedResourcesNumber << "[" << datasize << "] = {" << std::endl;
	for (int i = 0, j = 0; i < ressize; ++j)
	{
		unsigned unv = 0;
		unsigned char c1 = 0, c2 = 0, c3 = 0, c4 = 0;
		if (i < ressize)
			c1 = res[i++];
		if (i < ressize)
			c2 = res[i++];
		if (i < ressize)
			c3 = res[i++];
		if (i < ressize)
			c4 = res[i++];
		unv = c1 | (c2 << 8) | (c3 << 16) | (c4 << 24);
		fout << unv << ", ";
		if (j % 16 == 15)
			fout << std::endl;
	}
	fout << "}; " << std::endl;
	fout << std::endl;
	fout << "PrecompiledPicture res" << bakedResourcesNumber<< "( \"" << filename << "\", PIC_W" << bakedResourcesNumber << ", PIC_H" << bakedResourcesNumber << ", RES_DATA" << bakedResourcesNumber << ", RES_LEN" << bakedResourcesNumber << ");" << std::endl;

	bakedResourcesNumber += 1;

	fout << std::endl;
	fout.close();
	return true;

}

void BuildResourceLink(const char* filename)
{
	if (bakedResourcesNumber <= 0)
		return;

	std::ofstream fout;
	fout.open(filename, std::ios_base::out | std::ios_base::trunc);
	for (int i = 0; i < bakedResourcesNumber; ++i)
	{
		char resfilename[256];
		sprintf(resfilename, "resource%04i.cpp", i);
		fout << "#include \"" << resfilename << "\"" << std::endl;
	}
	fout.close();
}