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
	constexpr const char *PLAYER_NOTES_FILE = "justclient_notes.txt";
}
const char *CJustClient::GetPlayerNote(const char *pName) const
{
	if(!pName || pName[0] == '\0')
		return nullptr;
	const auto It = m_PlayerNotes.find(pName);
	if(It == m_PlayerNotes.end() || It->second.empty())
		return nullptr;
	return It->second.c_str();
}

void CJustClient::SetPlayerNote(const char *pName, const char *pNote)
{
	if(!pName || pName[0] == '\0')
		return;
	if(!pNote || pNote[0] == '\0')
	{
		RemovePlayerNote(pName);
		return;
	}
	m_PlayerNotes[pName] = pNote;
	SavePlayerNotes();
}

void CJustClient::RemovePlayerNote(const char *pName)
{
	if(!pName || pName[0] == '\0')
		return;
	if(m_PlayerNotes.erase(pName) > 0)
		SavePlayerNotes();
}

void CJustClient::LoadPlayerNotes()
{
	m_PlayerNotes.clear();
	IOHANDLE File = Storage()->OpenFile(PLAYER_NOTES_FILE, IOFLAG_READ, IStorage::TYPE_SAVE);
	if(!File)
		return;

	char aBuf[8192];
	const unsigned ReadBytes = io_read(File, aBuf, sizeof(aBuf) - 1);
	io_close(File);
	aBuf[ReadBytes] = '\0';

	const char *pCur = aBuf;
	while(*pCur)
	{
		const char *pEnd = str_find(pCur, "\n");
		std::string Line = pEnd ? std::string(pCur, pEnd - pCur) : std::string(pCur);
		if(!Line.empty() && Line.back() == '\r')
			Line.pop_back();
		const size_t Tab = Line.find('\t');
		if(Tab != std::string::npos && Tab > 0 && Tab + 1 < Line.size())
		{
			m_PlayerNotes[Line.substr(0, Tab)] = Line.substr(Tab + 1);
		}
		if(!pEnd)
			break;
		pCur = pEnd + 1;
	}
}

void CJustClient::SavePlayerNotes()
{
	IOHANDLE File = Storage()->OpenFile(PLAYER_NOTES_FILE, IOFLAG_WRITE, IStorage::TYPE_SAVE);
	if(!File)
		return;
	for(const auto &[Name, Note] : m_PlayerNotes)
	{
		if(Name.empty() || Note.empty())
			continue;
		std::string Line = Name + "\t" + Note + "\n";
		io_write(File, Line.c_str(), (unsigned)Line.size());
	}
	io_close(File);
}

