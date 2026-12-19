#include "SlotViewport.h"

NS_BEGIN(Client)

static constexpr f32_t g_fFirstShelfHeight = 398.f;
static constexpr f32_t g_fSecondShelfHeight = 372.f;
static constexpr f32_t g_fRowStride = 383.f;

// 즉시 반영하는 휠 목표와 현재 위치를 분리하면 이동하는 도중에도 카드와 클릭 영역이 일치한다.
void CSlotViewport::Update(f32_t seconds)
{
	if (seconds <= 0.f || !isfinite(seconds))
	{
		return;
	}

	// 한 행 전환은 0.18초다. 렌더링과 클릭은 이 프레임에 실제 도달한 같은 위치를 쓴다.
	const f32_t step = seconds / .18f;
	const f32_t distance = m_fTarget - m_fPosition;

	m_fPosition += clamp(distance, -step, step);
}

void CSlotViewport::Reset()
{
	m_fPosition = 0.f;
	m_fTarget = 0.f;
}

// 양의 Win32 델타는 목록을 내리고 숲을 다시 드러낸다. 고해상도 휠의 부분 눈금도 그대로 누적한다.
void CSlotViewport::On_Wheel(int delta, int slotCount)
{
	const f32_t rows = static_cast<f32_t>(Row_Count(slotCount));

	m_fTarget = clamp(m_fTarget - static_cast<f32_t>(delta) / WHEEL_DELTA, 0.f, rows);
}

// 페이지 단추는 현재 방에 실제 존재하는 행까지 스크롤한다. 한 번에 최대 두 행을 볼 수 있다.
void CSlotViewport::Go_ToRow(int row, int slotCount)
{
	const int rows = Row_Count(slotCount);

	if (row >= 0 && row < rows)
	{
		m_fTarget = static_cast<f32_t>(row + 1);
	}
}

int CSlotViewport::Row_Count(int slotCount)
{
	return (max(slotCount, 0) + Columns - 1) / Columns;
}

f32_t CSlotViewport::Get_Position() const
{
	return m_fPosition;
}

f32_t CSlotViewport::Get_Target() const
{
	return m_fTarget;
}

UI_RECT CSlotViewport::Get_Clip() const
{
	const f32_t first = min(m_fPosition, 1.f);
	const f32_t second = clamp(m_fPosition - 1.f, 0.f, 1.f);
	const f32_t height = first * g_fFirstShelfHeight + second * g_fSecondShelfHeight;

	return {0.f, FooterTop - height, 1899.f, height};
}

UI_RECT CSlotViewport::Get_Card(int slot) const
{
	const int row = slot / Columns;
	const int column = slot % Columns;
	constexpr f32_t cellWidth = 268.5f;

	// 위 두 행이 모두 펼쳐진 뒤에도 클립 위·아래 경계는 고정된다. 이후 휠은 내용만 움직인다.
	const f32_t scroll = max(m_fPosition - 2.f, 0.f) * g_fRowStride;

	// 한 줄 정지 위치에서는 다음 행의 윗줄이 바닥에 비치지 않는다.
	const f32_t stride = g_fRowStride + (g_fFirstShelfHeight - g_fRowStride) * clamp(2.f - m_fPosition, 0.f, 1.f);
	const f32_t top = Get_Clip().y + 5.f + row * stride - scroll;

	return {6.f + column * cellWidth, top, 258.f, 378.f};
}

UI_RECT CSlotViewport::Get_FocusCard() const
{
	return {831.f, 345.f + Get_ForestOffset(), 258.f, 378.f};
}

f32_t CSlotViewport::Get_ForestOffset() const
{
	return -Get_Clip().h * .55f;
}

int CSlotViewport::First_VisibleRow() const
{
	return static_cast<int>(floor(max(m_fPosition - 2.f, 0.f)));
}

UI_RECT CSlotViewport::Intersect(UI_RECT a, UI_RECT b)
{
	const f32_t left = max(a.x, b.x);
	const f32_t top = max(a.y, b.y);
	const f32_t right = min(a.x + a.w, b.x + b.w);
	const f32_t bottom = min(a.y + a.h, b.y + b.h);

	return {left, top, max(0.f, right - left), max(0.f, bottom - top)};
}

NS_END
