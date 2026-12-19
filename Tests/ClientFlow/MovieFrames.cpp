#include "MoviePlayer.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <d3d10.h>
#include "../Test_Defines.h"
#include <shlwapi.h>

using namespace Engine;

#define TRY(call)                                                                                                      \
	do                                                                                                                 \
	{                                                                                                                  \
		const HRESULT checked = (call);                                                                                \
		if (FAILED(checked))                                                                                           \
		{                                                                                                              \
			std::printf("line %d HRESULT=%08lx\n", __LINE__, checked);                                                 \
			return checked;                                                                                            \
		}                                                                                                              \
	} while (false)

// 테스트에서 만든 일정한 붉은 RGB32 프레임을 시스템 H.264 인코더로 저장한다.
static HRESULT Write_Sample(const wchar_t* path)
{
	ComPtr<IMFSinkWriter> writer;
	TRY(MFCreateSinkWriterFromURL(path, nullptr, nullptr, &writer));

	ComPtr<IMFMediaType> out, input;
	TRY(MFCreateMediaType(&out));
	TRY(MFCreateMediaType(&input));

	for (auto* type : {out.Get(), input.Get()})
	{
		TRY(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
		TRY(MFSetAttributeSize(type, MF_MT_FRAME_SIZE, 64, 48));
		TRY(MFSetAttributeRatio(type, MF_MT_FRAME_RATE, 24, 1));
		TRY(MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
		TRY(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
	}

	TRY(out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264));
	TRY(out->SetUINT32(MF_MT_AVG_BITRATE, 300000));
	TRY(input->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32));
	TRY(input->SetUINT32(MF_MT_DEFAULT_STRIDE, 64 * 4));

	DWORD stream{};
	TRY(writer->AddStream(out.Get(), &stream));
	TRY(writer->SetInputMediaType(stream, input.Get(), nullptr));
	TRY(writer->BeginWriting());

	for (int i = 0; i < 24; ++i)
	{
		ComPtr<IMFSample> sample;
		ComPtr<IMFMediaBuffer> buffer;
		TRY(MFCreateSample(&sample));
		TRY(MFCreateMemoryBuffer(64 * 48 * 4, &buffer));

		BYTE* bytes{};
		TRY(buffer->Lock(&bytes, nullptr, nullptr));

		for (int p = 0; p < 64 * 48; ++p)
		{
			bytes[p * 4] = 20;
			bytes[p * 4 + 1] = 24;
			bytes[p * 4 + 2] = 230;
			bytes[p * 4 + 3] = 255;
		}

		TRY(buffer->Unlock());
		TRY(buffer->SetCurrentLength(64 * 48 * 4));
		TRY(sample->AddBuffer(buffer.Get()));

		const LONGLONG t = static_cast<LONGLONG>(i) * 10000000 / 24;
		TRY(sample->SetSampleTime(t));
		TRY(sample->SetSampleDuration(static_cast<LONGLONG>(i + 1) * 10000000 / 24 - t));
		TRY(writer->WriteSample(stream, sample.Get()));
	}

	return writer->Finalize();
}

static HRESULT Check_Frame(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11ShaderResourceView* view)
{
	ComPtr<ID3D11Resource> resource;
	view->GetResource(&resource);

	ComPtr<ID3D11Texture2D> source;
	TRY(resource.As(&source));

	D3D11_TEXTURE2D_DESC desc{};
	source->GetDesc(&desc);

	if (desc.Width != 64 || desc.Height != 48 || desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM)
	{
		return E_FAIL;
	}

	desc.Usage = D3D11_USAGE_STAGING;
	desc.BindFlags = 0;
	desc.MiscFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;

	ComPtr<ID3D11Texture2D> staging;
	TRY(device->CreateTexture2D(&desc, nullptr, &staging));
	context->CopyResource(staging.Get(), source.Get());

	D3D11_MAPPED_SUBRESOURCE map{};
	TRY(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &map));

	const auto* p = static_cast<const BYTE*>(map.pData) + 24 * map.RowPitch + 32 * 4;
	std::printf("decoded 64x48 center BGRA=%u,%u,%u,%u\n", p[0], p[1], p[2], p[3]);

	const bool red = p[2] > 185 && p[0] < 65 && p[1] < 65;
	context->Unmap(staging.Get(), 0);

	return red ? S_OK : E_FAIL;
}

static HRESULT Verify(const wchar_t* path)
{
	TRY(Write_Sample(path));

	ComPtr<ID3D11Device> device;
	ComPtr<ID3D11DeviceContext> context;
	TRY(D3D11CreateDevice(
		nullptr,
		D3D_DRIVER_TYPE_WARP,
		nullptr,
		D3D11_CREATE_DEVICE_BGRA_SUPPORT,
		nullptr,
		0,
		D3D11_SDK_VERSION,
		&device,
		nullptr,
		&context));

	wchar_t url[32768]{};
	DWORD n = static_cast<DWORD>(std::size(url));
	TRY(UrlCreateFromPathW(path, url, &n, 0));

	CMoviePlayer player(device);

	for (const bool loop : {false, true})
	{
		TRY(player.Open(url, true, loop));

		ComPtr<ID3D10Multithread> mt;
		TRY(device.As(&mt));

		if (!mt->GetMultithreadProtected())
		{
			return E_FAIL;
		}

		bool got = false;
		unsigned frames = 0;
		const auto start = GetTickCount64();

		// 미디어 콜백·타임스탬프를 실제 시간에 맞춰 진행한다. 창이나 스왑 체인은 만들지 않는다.
		while (GetTickCount64() - start < 9000)
		{
			const HRESULT hr = player.Update();
			TRY(hr);

			if (hr == S_OK)
			{
				++frames;

				if (!got && player.Get_View())
				{
					TRY(Check_Frame(device.Get(), context.Get(), player.Get_View()));
					got = true;
				}
			}

			if (!loop && player.Is_Finished())
			{
				break;
			}

			if (loop && got && GetTickCount64() - start >= 2400)
			{
				break;
			}

			Sleep(4);
		}

		std::printf("loop=%d frames=%u ended=%d\n", loop, frames, player.Is_Finished());

		if (!got || loop == player.Is_Finished() || (loop && frames < 25))
		{
			return E_FAIL;
		}

		player.Close();

		if (player.Get_View())
		{
			return E_FAIL;
		}
	}

	return S_OK;
}

int wmain(int argc, wchar_t** argv)
{
	if (argc != 2)
	{
		return 2;
	}

	if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
	{
		return 3;
	}

	HRESULT hr = MFStartup(MF_VERSION);

	if (SUCCEEDED(hr))
	{
		hr = Verify(argv[1]);
		MFShutdown();
	}

	CoUninitialize();
	std::printf("movie HRESULT=%08lx\n", hr);

	return FAILED(hr) ? 1 : 0;
}
