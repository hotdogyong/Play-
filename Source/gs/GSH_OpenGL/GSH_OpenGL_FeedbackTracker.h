#pragma once

#include <algorithm>
#include <cmath>
#include <vector>
#include "Types.h"

//Games can use the framebuffer they're drawing into as a texture, which requires making a copy of it.
//Making copies is very costly on GPUs that render by tiles: everything that has been drawn needs to be written
//to memory and then read back. This keeps track of what was drawn since the last copy to only make a new one
//when a part that changed is about to be sampled.
class CFeedbackTracker
{
public:
	//In pixels, without considering the resolution factor. Right and bottom are excluded.
	struct RECT
	{
		int32 x0 = 0;
		int32 y0 = 0;
		int32 x1 = 0;
		int32 y1 = 0;

		bool IsEmpty() const
		{
			return (x0 >= x1) || (y0 >= y1);
		}

		bool Intersects(const RECT& other) const
		{
			return (x0 < other.x1) && (other.x0 < x1) && (y0 < other.y1) && (other.y0 < y1);
		}

		bool Contains(const RECT& other) const
		{
			return (x0 <= other.x0) && (y0 <= other.y0) && (x1 >= other.x1) && (y1 >= other.y1);
		}

		RECT Union(const RECT& other) const
		{
			return RECT{std::min(x0, other.x0), std::min(y0, other.y0), std::max(x1, other.x1), std::max(y1, other.y1)};
		}

		RECT Intersection(const RECT& other) const
		{
			return RECT{std::max(x0, other.x0), std::max(y0, other.y0), std::min(x1, other.x1), std::min(y1, other.y1)};
		}
	};

	void Invalidate()
	{
		m_framebuffer = 0;
		m_dirtyRects.clear();
	}

	void OnCopy(uint32 framebuffer, const RECT& copiedRect)
	{
		m_framebuffer = framebuffer;
		m_copiedRect = copiedRect;
		m_dirtyRects.clear();
	}

	bool IsTracking(uint32 framebuffer) const
	{
		return (m_framebuffer != 0) && (m_framebuffer == framebuffer);
	}

	void OnDraw(uint32 framebuffer, RECT rect)
	{
		if(!IsTracking(framebuffer)) return;
		rect = rect.Intersection(m_copiedRect);
		if(rect.IsEmpty()) return;

		//Screens are usually processed in strips made of small areas, those can be merged without including
		//anything that was not drawn
		for(size_t i = 0; i < m_dirtyRects.size();)
		{
			const auto& dirtyRect = m_dirtyRects[i];
			if(dirtyRect.Contains(rect)) return;
			bool sameRows = (dirtyRect.y0 == rect.y0) && (dirtyRect.y1 == rect.y1) && (dirtyRect.x0 <= rect.x1) && (rect.x0 <= dirtyRect.x1);
			bool sameColumns = (dirtyRect.x0 == rect.x0) && (dirtyRect.x1 == rect.x1) && (dirtyRect.y0 <= rect.y1) && (rect.y0 <= dirtyRect.y1);
			if(sameRows || sameColumns || rect.Contains(dirtyRect))
			{
				rect = rect.Union(dirtyRect);
				m_dirtyRects[i] = m_dirtyRects.back();
				m_dirtyRects.pop_back();
				i = 0;
				continue;
			}
			i++;
		}

		if(m_dirtyRects.size() >= MAX_DIRTY_RECTS)
		{
			for(const auto& dirtyRect : m_dirtyRects)
			{
				rect = rect.Union(dirtyRect);
			}
			m_dirtyRects.clear();
		}
		m_dirtyRects.push_back(rect);
	}

	bool IsCopyUpToDate(uint32 framebuffer, const RECT& sampledRect) const
	{
		if(!IsTracking(framebuffer)) return false;
		if(!m_copiedRect.Contains(sampledRect)) return false;
		return std::none_of(m_dirtyRects.begin(), m_dirtyRects.end(),
		                    [&](const RECT& dirtyRect) { return dirtyRect.Intersects(sampledRect); });
	}

	//Returns false if area can't be determined
	static bool MakeRect(RECT& rect, float x0, float y0, float x1, float y1)
	{
		static const float limit = 65536.0f;
		for(float value : {x0, y0, x1, y1})
		{
			//Also fails if it's not a number
			if(!(std::fabs(value) <= limit)) return false;
		}
		rect.x0 = static_cast<int32>(std::floor(x0));
		rect.y0 = static_cast<int32>(std::floor(y0));
		rect.x1 = static_cast<int32>(std::ceil(x1));
		rect.y1 = static_cast<int32>(std::ceil(y1));
		return true;
	}

private:
	enum
	{
		MAX_DIRTY_RECTS = 64,
	};

	uint32 m_framebuffer = 0;
	RECT m_copiedRect;
	std::vector<RECT> m_dirtyRects;
};
