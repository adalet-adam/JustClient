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
	constexpr const char *CLIPS_SUBDIR = "demos/justclient_clips";
	constexpr const char *VIDEOS_SUBDIR = "videos/justclient_clips";
}
void CJustClient::SaveClip(bool ExportGif)
{
	if(Client()->State() != IClient::STATE_ONLINE)
	{
		ShowToast("Instant Clip", "Only available while online.", nullptr, false, 3.5f);
		return;
	}

	if(!g_Config.m_ClReplays)
	{
		g_Config.m_ClReplays = 1;
		ShowToast("Instant Clip", "Enabled replay buffer! Press again in a few seconds.", nullptr, false, 4.5f);
		return;
	}

	IDemoRecorder *pReplayRecorder = DemoRecorder(RECORDER_REPLAYS);
	if(!pReplayRecorder || !pReplayRecorder->IsRecording() || pReplayRecorder->Length() < 1)
	{
		ShowToast("Instant Clip", "Replay buffer warming up (wait 1-2s).", nullptr, false, 3.5f);
		return;
	}

	Storage()->CreateFolder(CLIPS_SUBDIR, IStorage::TYPE_SAVE);

	const int WantedLength = ExportGif ? std::clamp(g_Config.m_JcClipGifSeconds, 3, 15) : std::clamp(g_Config.m_JcClipDuration, 5, 120);
	const int Length = std::min(WantedLength, pReplayRecorder->Length());

	char aTimestamp[32];
	str_timestamp(aTimestamp, sizeof(aTimestamp));

	char aBaseName[128];
	str_format(aBaseName, sizeof(aBaseName), "%s_%s", GameClient()->Map()->BaseName(), aTimestamp);

	char aRelDemo[IO_MAX_PATH_LENGTH];
	str_format(aRelDemo, sizeof(aRelDemo), "justclient_clips/%s", aBaseName);

	char aCommand[IO_MAX_PATH_LENGTH + 64];
	str_format(aCommand, sizeof(aCommand), "save_replay %d \"%s\"", Length, aRelDemo);
	Console()->ExecuteLine(aCommand, IConsole::CLIENT_ID_UNSPECIFIED);

	char aCompleteClipsDir[IO_MAX_PATH_LENGTH];
	Storage()->GetCompletePath(IStorage::TYPE_SAVE, CLIPS_SUBDIR, aCompleteClipsDir, sizeof(aCompleteClipsDir));

	if(g_Config.m_JcClipThumbnails)
	{
		char aThumbPath[IO_MAX_PATH_LENGTH];
		str_format(aThumbPath, sizeof(aThumbPath), "%s/%s.png", aCompleteClipsDir, aBaseName);
		Graphics()->TakeCustomScreenshot(aThumbPath);
	}

	m_ClipsLoaded = false;
	m_PendingClipRefreshTime = time_get() + time_freq() * 2;

	char aSub[160];
	if(ExportGif || g_Config.m_JcClipAutoGif)
	{
		Storage()->CreateFolder(VIDEOS_SUBDIR, IStorage::TYPE_SAVE);
		str_format(aSub, sizeof(aSub), "%s (%ds) - Open folder?", aBaseName, Length);
		ShowToast("Clip & Short Replay Saved!", aSub, aCompleteClipsDir, true, 9.0f);
	}
	else
	{
		str_format(aSub, sizeof(aSub), "%s (%ds) - Open folder?", aBaseName, Length);
		ShowToast("Instant Clip Saved!", aSub, aCompleteClipsDir, true, 8.0f);
	}

	GameClient()->m_Sounds.Play(CSounds::CHN_GUI, SOUND_CHAT_CLIENT, 0.7f);
}

void CJustClient::OpenClipsFolder()
{
	Storage()->CreateFolder(CLIPS_SUBDIR, IStorage::TYPE_SAVE);
	char aCompletePath[IO_MAX_PATH_LENGTH];
	Storage()->GetCompletePath(IStorage::TYPE_SAVE, CLIPS_SUBDIR, aCompletePath, sizeof(aCompletePath));
	os_open_file(aCompletePath);
}

void CJustClient::RefreshClipList()
{
	for(auto &Clip : m_vClips)
	{
		if(Clip.m_ThumbTex.IsValid())
			Graphics()->UnloadTexture(&Clip.m_ThumbTex);
	}
	m_vClips.clear();

	struct SScanCtx
	{
		std::vector<SClipEntry> *m_pClips;
		IStorage *m_pStorage;
	} Ctx{&m_vClips, Storage()};

	Storage()->ListDirectory(IStorage::TYPE_SAVE, CLIPS_SUBDIR, [](const char *pName, int IsDir, int StorageType, void *pUser) -> int {
		(void)StorageType;
		if(IsDir || !str_endswith(pName, ".demo"))
			return 0;
		auto *pCtx = static_cast<SScanCtx *>(pUser);
		SClipEntry Entry;
		const size_t Len = str_length(pName);
		Entry.m_Name = std::string(pName, Len > 5 ? Len - 5 : Len);
		Entry.m_DemoRelPath = std::string(CLIPS_SUBDIR) + "/" + pName;
		Entry.m_ThumbRelPath = std::string(CLIPS_SUBDIR) + "/" + Entry.m_Name + ".png";
		Entry.m_HasThumb = pCtx->m_pStorage->FileExists(Entry.m_ThumbRelPath.c_str(), IStorage::TYPE_SAVE);
		pCtx->m_pClips->push_back(std::move(Entry));
		return 0;
	}, &Ctx);

	std::sort(m_vClips.begin(), m_vClips.end(), [](const SClipEntry &A, const SClipEntry &B) {
		return A.m_Name > B.m_Name;
	});
	m_ClipsLoaded = true;
}

IGraphics::CTextureHandle CJustClient::GetClipThumbnail(size_t Index)
{
	if(Index >= m_vClips.size())
		return IGraphics::CTextureHandle();
	auto &Clip = m_vClips[Index];
	if(!Clip.m_HasThumb)
		return IGraphics::CTextureHandle();
	if(!Clip.m_ThumbTried)
	{
		Clip.m_ThumbTried = true;
		Clip.m_ThumbTex = Graphics()->LoadTexture(Clip.m_ThumbRelPath.c_str(), IStorage::TYPE_SAVE);
	}
	return Clip.m_ThumbTex;
}

