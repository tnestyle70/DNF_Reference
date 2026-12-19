#include "KeyBindings.h"

NS_BEGIN(Client)

static constexpr CKeyBindings::TABLE g_Keys{VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_SPACE, 'Q', VK_CONTROL,
											'W',     'E',      'R',   'A',     'S',      'D', 'F',
											'G',     VK_MENU,  'T',   'Y',     'H'};

static bool_t Is_Bindable(int iKey)
{
	if (iKey == 'M' || iKey == 'N' || iKey == 'K' || iKey == 'I' || iKey == 'U' || iKey == 'X' ||
		(iKey >= '1' && iKey <= '6'))
	{
		return false;
	}

	return (iKey >= 'A' && iKey <= 'Z') || (iKey >= '0' && iKey <= '9') || (iKey >= VK_LEFT && iKey <= VK_DOWN) ||
		   iKey == VK_SPACE || iKey == VK_CONTROL || iKey == VK_MENU;
}

// 이미 쓰는 키를 선택하면 두 슬롯의 키를 맞바꾼다. 범위 밖 슬롯과 예약 키는 기존 표를 유지한다.
bool_t CKeyBindings::Try_Bind(int slot, int key)
{
	if (slot < 0 || static_cast<size_t>(slot) >= m_Keys.size() || !Is_Bindable(key))
	{
		return false;
	}

	const auto found = find(m_Keys.begin(), m_Keys.end(), key);

	if (found != m_Keys.end())
	{
		*found = m_Keys[slot];
	}

	m_Keys[slot] = key;

	return true;
}

wstring CKeyBindings::Get_KeyName(int iIndex) const
{
	const int iKey = m_Keys.at(iIndex);

	switch (iKey)
	{
	case VK_CONTROL:
		return L"Ctrl";
	case VK_MENU:
		return L"Alt";
	case VK_SPACE:
		return L"Space";
	case VK_UP:
		return L"↑";
	case VK_DOWN:
		return L"↓";
	case VK_LEFT:
		return L"←";
	case VK_RIGHT:
		return L"→";
	default:
		return wstring(1, static_cast<wchar_t>(iKey));
	}
}

const CKeyBindings::TABLE& CKeyBindings::Get_Keys() const
{
	return m_Keys;
}

void CKeyBindings::Reset()
{
	m_Keys = g_Keys;
}

// 임시 파일을 같은 디렉터리에 쓴 뒤 교체해서 저장 오류가 나도 기존 프로필을 유지한다.
void CKeyBindings::Load_Profile(int profile)
{
	ifstream input("Save/Keys-p" + to_string(profile) + ".json", ios::binary);

	Load(json::parse(input, nullptr, false));
}

bool_t CKeyBindings::Save_Profile(int profile) const
{
	error_code error;
	filesystem::create_directories("Save", error);

	if (error)
	{
		return false;
	}

	const auto path = L"Save/Keys-p" + to_wstring(profile) + L".json";
	const auto temp = path + L"." + to_wstring(GetCurrentProcessId()) + L".tmp";
	ofstream out(filesystem::path(temp), ios::binary | ios::trunc);
	out << json(m_Keys).dump(2);
	out.close();

	if (!out || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
	{
		DeleteFileW(temp.c_str());
		return false;
	}

	return true;
}

// 유효하지 않은 프로필은 기본 키로 시작한다. 검사가 끝난 뒤에만 저장 슬롯을 복사한다.
void CKeyBindings::Load(const json& Saved)
{
	Reset();

	// 구버전의 이동 4개와 공격 11개는 그대로 보존한다. 새 슬롯에서만 아직 사용하지 않은 키를 배정한다.
	constexpr size_t iOriginalKeyCount = 15;

	if (!Saved.is_array() || (Saved.size() != iOriginalKeyCount && Saved.size() != m_Keys.size()))
	{
		return;
	}

	set<int> Seen;

	for (const auto& Key : Saved)
	{
		if (!Key.is_number_integer())
		{
			return;
		}

		// 이전에 내정보와 월드맵 단축키를 쓰던 슬롯만 빈 기본 키로 바꾼다.
		const int code = Key.get<int>();

		if ((code != 'M' && code != 'N' && !Is_Bindable(code)) || !Seen.insert(code).second)
		{
			return;
		}
	}

	for (size_t slot = 0; slot < m_Keys.size(); ++slot)
	{
		if (slot < Saved.size() && Saved.at(slot).get<int>() != 'M' && Saved.at(slot).get<int>() != 'N')
		{
			m_Keys[slot] = Saved.at(slot).get<int>();
			continue;
		}

		int key = g_Keys[slot];

		if (Seen.contains(key))
		{
			for (const int candidate : g_Keys)
			{
				if (!Seen.contains(candidate))
				{
					key = candidate;
					break;
				}
			}
		}

		m_Keys[slot] = key;
		Seen.insert(key);
	}
}

NS_END
