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
	constexpr const char *SERVER_TAGS_FILE = "justclient_server_tags.txt";
}
// =========================================================================
// #40 Unlimited Custom Favorite Server Folders (Create / Rename / Delete)
// =========================================================================
void CJustClient::LoadServerTags()
{
	m_vFavFolders.clear();
	m_ServerFolderMap.clear();
	IOHANDLE File = Storage()->OpenFile(SERVER_TAGS_FILE, IOFLAG_READ, IStorage::TYPE_SAVE);
	if(!File)
	{
		// Clean starter folders on fresh install (user can rename, delete, or create unlimited folders)
		m_vFavFolders = {"KoG", "Practice"};
		return;
	}
	char aBuf[16384];
	const unsigned Read = io_read(File, aBuf, sizeof(aBuf) - 1);
	io_close(File);
	aBuf[Read] = '\0';

	bool HasNewFormat = false;
	char *pLine = aBuf;
	while(pLine && *pLine)
	{
		char *pNext = strchr(pLine, '\n');
		if(pNext)
			*pNext++ = '\0';
		if(char *pCr = strchr(pLine, '\r'))
			*pCr = '\0';

		if(pLine[0] == 'F' && pLine[1] == '\t' && pLine[2] != '\0')
		{
			HasNewFormat = true;
			std::string Name = pLine + 2;
			if(std::find(m_vFavFolders.begin(), m_vFavFolders.end(), Name) == m_vFavFolders.end())
				m_vFavFolders.push_back(std::move(Name));
		}
		else if(pLine[0] == 'S' && pLine[1] == '\t')
		{
			HasNewFormat = true;
			char *pAddr = pLine + 2;
			if(char *pTab = strchr(pAddr, '\t'))
			{
				*pTab = '\0';
				const char *pFolder = pTab + 1;
				if(pAddr[0] != '\0' && pFolder[0] != '\0')
				{
					m_ServerFolderMap[pAddr] = pFolder;
					if(std::find(m_vFavFolders.begin(), m_vFavFolders.end(), std::string(pFolder)) == m_vFavFolders.end())
						m_vFavFolders.emplace_back(pFolder);
				}
			}
		}
		else if(!HasNewFormat)
		{
			// Legacy numeric tag migration
			if(char *pTab = strchr(pLine, '\t'))
			{
				*pTab = '\0';
				const int Tag = str_toint(pTab + 1);
				static const char *s_apLegacy[] = {"", "KoG", "Practice", "Friends", "Custom"};
				if(pLine[0] != '\0' && Tag >= 1 && Tag <= 4)
				{
					const std::string Folder = s_apLegacy[Tag];
					m_ServerFolderMap[pLine] = Folder;
					if(std::find(m_vFavFolders.begin(), m_vFavFolders.end(), Folder) == m_vFavFolders.end())
						m_vFavFolders.push_back(Folder);
				}
			}
		}
		pLine = pNext;
	}

	if(m_vFavFolders.empty())
		m_vFavFolders = {"KoG", "Practice"};
}

void CJustClient::SaveServerTags()
{
	IOHANDLE File = Storage()->OpenFile(SERVER_TAGS_FILE, IOFLAG_WRITE, IStorage::TYPE_SAVE);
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
	for(const auto &Folder : m_vFavFolders)
	{
		char aLine[256];
		str_format(aLine, sizeof(aLine), "F\t%s\n", Sanitize(Folder).c_str());
		io_write(File, aLine, str_length(aLine));
	}
	for(const auto &Pair : m_ServerFolderMap)
	{
		char aLine[320];
		str_format(aLine, sizeof(aLine), "S\t%s\t%s\n", Sanitize(Pair.first).c_str(), Sanitize(Pair.second).c_str());
		io_write(File, aLine, str_length(aLine));
	}
	io_close(File);
}

void CJustClient::SetActiveFavFolderIndex(int Index)
{
	m_FavFolderFilter = std::clamp(Index, 0, (int)m_vFavFolders.size());
}

bool CJustClient::CreateFavFolder(const char *pName)
{
	if(!pName)
		return false;
	char aClean[48];
	str_copy(aClean, str_utf8_skip_whitespaces(pName), sizeof(aClean));
	str_utf8_trim_right(aClean);
	if(aClean[0] == '\0')
		return false;
	for(const auto &Existing : m_vFavFolders)
	{
		if(str_comp_nocase(Existing.c_str(), aClean) == 0)
			return false;
	}
	m_vFavFolders.emplace_back(aClean);
	m_FavFolderFilter = (int)m_vFavFolders.size();
	SaveServerTags();
	return true;
}

bool CJustClient::RenameFavFolder(int FolderIdx, const char *pNewName)
{
	if(FolderIdx < 0 || FolderIdx >= (int)m_vFavFolders.size() || !pNewName)
		return false;
	char aClean[48];
	str_copy(aClean, str_utf8_skip_whitespaces(pNewName), sizeof(aClean));
	str_utf8_trim_right(aClean);
	if(aClean[0] == '\0')
		return false;
	for(int i = 0; i < (int)m_vFavFolders.size(); ++i)
	{
		if(i != FolderIdx && str_comp_nocase(m_vFavFolders[i].c_str(), aClean) == 0)
			return false;
	}
	const std::string OldName = m_vFavFolders[FolderIdx];
	m_vFavFolders[FolderIdx] = aClean;
	for(auto &Pair : m_ServerFolderMap)
	{
		if(Pair.second == OldName)
			Pair.second = aClean;
	}
	SaveServerTags();
	return true;
}

void CJustClient::DeleteFavFolder(int FolderIdx)
{
	if(FolderIdx < 0 || FolderIdx >= (int)m_vFavFolders.size())
		return;
	const std::string Removed = m_vFavFolders[FolderIdx];
	m_vFavFolders.erase(m_vFavFolders.begin() + FolderIdx);
	for(auto It = m_ServerFolderMap.begin(); It != m_ServerFolderMap.end();)
	{
		if(It->second == Removed)
			It = m_ServerFolderMap.erase(It);
		else
			++It;
	}
	if(m_FavFolderFilter > (int)m_vFavFolders.size())
		m_FavFolderFilter = 0;
	else if(m_FavFolderFilter == FolderIdx + 1)
		m_FavFolderFilter = 0;
	SaveServerTags();
}

const char *CJustClient::GetServerFolder(const char *pAddr) const
{
	if(!pAddr || !pAddr[0])
		return "";
	const auto It = m_ServerFolderMap.find(pAddr);
	return It != m_ServerFolderMap.end() ? It->second.c_str() : "";
}

void CJustClient::SetServerFolder(const char *pAddr, const char *pFolder)
{
	if(!pAddr || !pAddr[0])
		return;
	if(!pFolder || !pFolder[0])
		m_ServerFolderMap.erase(pAddr);
	else
		m_ServerFolderMap[pAddr] = pFolder;
	SaveServerTags();
}

void CJustClient::CycleServerFolder(const char *pAddr)
{
	if(!pAddr || !pAddr[0] || m_vFavFolders.empty())
		return;
	const std::string Cur = GetServerFolder(pAddr);
	if(Cur.empty())
	{
		SetServerFolder(pAddr, m_vFavFolders[0].c_str());
		return;
	}
	for(size_t i = 0; i < m_vFavFolders.size(); ++i)
	{
		if(m_vFavFolders[i] == Cur)
		{
			if(i + 1 < m_vFavFolders.size())
				SetServerFolder(pAddr, m_vFavFolders[i + 1].c_str());
			else
				SetServerFolder(pAddr, "");
			return;
		}
	}
	SetServerFolder(pAddr, m_vFavFolders[0].c_str());
}

