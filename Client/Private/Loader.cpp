#include "Loader.h"

NS_BEGIN(Client)

CLoader::CLoader(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext)
	: m_Device(move(pDevice)), m_Context(move(pContext))
{
}

CLoader::~CLoader()
{
	if (m_Worker.joinable())
	{
		m_Worker.join();
	}
}

bool_t CLoader::Is_Finished() const
{
	return m_Result.load(memory_order_acquire) != E_PENDING;
}

HRESULT CLoader::Get_Result() const
{
	return m_Result.load(memory_order_acquire);
}

// 작업이 끝난 텍스처의 소유권은 한 번만 넘긴다. 이후 로더를 해제해도 로비의 텍스처는 살아 있다.
unique_ptr<Engine::CTexture> CLoader::Take_Texture()
{
	if (!Is_Finished() || FAILED(Get_Result()))
	{
		return nullptr;
	}

	if (m_Worker.joinable())
	{
		m_Worker.join();
	}

	return move(m_Texture);
}

// 작업자가 읽는 경로와 장치가 확정된 뒤 스레드를 시작한다. 시작에 실패하면 Create가 사본을 폐기한다.
HRESULT CLoader::Initialize(LEVEL eNextLevel, const wstring& strImage)
{
	if (!m_Device || !m_Context || eNextLevel != LEVEL::LOBBY || strImage.empty())
	{
		return E_FAIL;
	}

	m_Image = strImage;

	try
	{
		m_Worker = thread(&CLoader::Load, this);
	}
	catch (const system_error&)
	{
		return E_FAIL;
	}

	return S_OK;
}

void CLoader::Load()
{
	HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

	if (SUCCEEDED(result))
	{
		try
		{
			m_Texture = Engine::CTexture::Create(m_Device, m_Context, m_Image, 1);
			result = m_Texture ? S_OK : E_FAIL;
		}
		catch (const bad_alloc&)
		{
			result = E_OUTOFMEMORY;
		}
		catch (const exception&)
		{
			result = E_FAIL;
		}

		CoUninitialize();
	}

	m_Result.store(result, memory_order_release);
}

unique_ptr<CLoader> CLoader::Create(ComPtr<ID3D11Device> pDevice, ComPtr<ID3D11DeviceContext> pContext,
									LEVEL eNextLevel, const wstring& strImage)
{
	auto pInstance = unique_ptr<CLoader>(new CLoader(pDevice, pContext));

	if (FAILED(pInstance->Initialize(eNextLevel, strImage)))
	{
		return nullptr;
	}

	return pInstance;
}

NS_END
