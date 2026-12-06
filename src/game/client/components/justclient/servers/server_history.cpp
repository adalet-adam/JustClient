#include "../justclient.h"

#include <base/io.h>
#include <base/log.h>
#include <base/math.h>
#include <base/os.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/demo.h>
#include <engine/font_icons.h>
#include <engine/friends.h>
#include <engine/graphics.h>
#include <engine/map.h>
#include <engine/serverbrowser.h>
#include <engine/shared/config.h>
#include <engine/storage.h>
#include <engine/textrender.h>

#include <generated/client_data.h>
#include <generated/protocol.h>

#include <game/client/animstate.h>
#include <game/client/components/bestclient/settings_search.h>
#include <game/client/components/bestclient/ui_theme/style.h>
#include <game/client/components/camera.h>
#include <game/client/components/chat.h>
#include <game/client/components/menus.h>
#include <game/client/components/sounds.h>
#include <game/client/gameclient.h>
#include <game/client/laser_data.h>
#include <game/client/pickup_data.h>
#include <game/client/prediction/entities/character.h>
#include <game/client/projectile_data.h>
#include <game/client/render.h>
#include <game/client/ui.h>
#include <game/client/ui_listbox.h>
#include <game/collision.h>
#include <game/localization.h>
#include <game/mapitems.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
	constexpr const char *HISTORY_FILE = "justclient_history.txt";
}
// =========================================================================
// #31 Server & Map History (Last 30 Played)
// =========================================================================
void CJustClient::LoadServerHistory()
{
	m_vHistory.clear();
	IOHANDLE File = Storage()->OpenFile(HISTORY_FILE, IOFLAG_READ, IStorage::TYPE_SAVE);
	if(!File)
		return;

	char aBuf[16384];
	const unsigned Read = io_read(File, aBuf, sizeof(aBuf) - 1);
	io_close(File);
	aBuf[Read] = '\0';

	char *pLine = aBuf;
	while(pLine && *pLine)
	{
		char *pNext = strchr(pLine, '\n');
		if(pNext)
			*pNext++ = '\0';
		if(char *pCr = strchr(pLine, '\r'))
			*pCr = '\0';

		// Format: addr\tserver\tmap\ttimestamp\tduration
		char *apCols[5] = {};
		char *pCur = pLine;
		for(int c = 0; c < 5 && pCur; ++c)
		{
			apCols[c] = pCur;
			char *pTab = strchr(pCur, '\t');
			if(pTab)
			{
				*pTab = '\0';
				pCur = pTab + 1;
			}
			else
			{
				pCur = nullptr;
			}
		}
		if(apCols[0] && apCols[0][0] != '\0')
		{
			SHistoryEntry E;
			E.m_Addr = apCols[0];
			E.m_ServerName = apCols[1] ? apCols[1] : "";
			E.m_MapName = apCols[2] ? apCols[2] : "";
			E.m_LastPlayed = apCols[3] ? apCols[3] : "";
			E.m_DurationSec = apCols[4] ? str_toint(apCols[4]) : 0;
			m_vHistory.push_back(std::move(E));
			if(m_vHistory.size() >= 30)
				break;
		}
		pLine = pNext;
	}
}

void CJustClient::SaveServerHistory()
{
	IOHANDLE File = Storage()->OpenFile(HISTORY_FILE, IOFLAG_WRITE, IStorage::TYPE_SAVE);
	if(!File)
		return;
	auto Sanitize = [](const std::string &In) {
		std::string Out = In;
		for(char &Ch : Out)
		{
			if(Ch == '\t' || Ch == '\n' || Ch == '\r')
				Ch = ' ';
		}
		return Out;
	};
	for(const auto &E : m_vHistory)
	{
		char aLine[512];
		str_format(aLine, sizeof(aLine), "%s\t%s\t%s\t%s\t%d\n",
			Sanitize(E.m_Addr).c_str(),
			Sanitize(E.m_ServerName).c_str(),
			Sanitize(E.m_MapName).c_str(),
			Sanitize(E.m_LastPlayed).c_str(),
			E.m_DurationSec);
		io_write(File, aLine, str_length(aLine));
	}
	io_close(File);
}

void CJustClient::FlushActiveHistoryDuration()
{
	if(m_HistorySessionStart <= 0 || m_HistoryActiveAddr.empty())
		return;
	const int Elapsed = (int)((time_get() - m_HistorySessionStart) / time_freq());
	m_HistorySessionStart = 0;
	if(Elapsed <= 0)
		return;
	for(auto &E : m_vHistory)
	{
		if(E.m_Addr == m_HistoryActiveAddr && E.m_MapName == m_HistoryActiveMap)
		{
			E.m_DurationSec += Elapsed;
			break;
		}
	}
	SaveServerHistory();
}

void CJustClient::RecordServerHistory(const char *pAddr, const char *pServerName, const char *pMapName)
{
	if(!pAddr || !pAddr[0])
		return;
	const std::string Addr = pAddr;
	const std::string Map = pMapName ? pMapName : "";
	const std::string Name = (pServerName && pServerName[0]) ? pServerName : pAddr;

	if(m_HistoryActiveAddr == Addr && m_HistoryActiveMap == Map && m_HistorySessionStart > 0)
	{
		// Update server name if it arrived late
		if(!m_vHistory.empty() && m_vHistory[0].m_Addr == Addr && m_vHistory[0].m_MapName == Map && m_vHistory[0].m_ServerName == Addr && Name != Addr)
		{
			m_vHistory[0].m_ServerName = Name;
			SaveServerHistory();
		}
		return;
	}

	FlushActiveHistoryDuration();

	char aTime[32];
	str_timestamp_format(aTime, sizeof(aTime), "%Y-%m-%d %H:%M");

	int PrevDur = 0;
	for(size_t i = 0; i < m_vHistory.size(); ++i)
	{
		if(m_vHistory[i].m_Addr == Addr && m_vHistory[i].m_MapName == Map)
		{
			PrevDur = m_vHistory[i].m_DurationSec;
			m_vHistory.erase(m_vHistory.begin() + i);
			break;
		}
	}

	SHistoryEntry Entry;
	Entry.m_Addr = Addr;
	Entry.m_ServerName = Name;
	Entry.m_MapName = Map;
	Entry.m_LastPlayed = aTime;
	Entry.m_DurationSec = PrevDur;
	m_vHistory.insert(m_vHistory.begin(), std::move(Entry));
	if(m_vHistory.size() > 30)
		m_vHistory.resize(30);

	m_HistoryActiveAddr = Addr;
	m_HistoryActiveMap = Map;
	m_HistorySessionStart = time_get();
	SaveServerHistory();
}

void CJustClient::ClearServerHistory()
{
	m_vHistory.clear();
	m_HistorySessionStart = 0;
	m_HistoryActiveAddr.clear();
	m_HistoryActiveMap.clear();
	SaveServerHistory();
}

