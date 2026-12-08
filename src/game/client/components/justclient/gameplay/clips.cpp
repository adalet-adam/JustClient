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
#include <engine/shared/video.h>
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

#if defined(CONF_VIDEORECORDER)
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
};
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace
{
	constexpr const char *CLIPS_SUBDIR = "demos/justclient_clips";
	constexpr const char *VIDEOS_SUBDIR = "videos/justclient_clips";

	struct SClipQualityPreset
	{
		int m_Mp4Fps;
		int m_Mp4Crf;
		int m_Mp4Preset;
		int m_GifFps;
		int m_GifWidth;
	};

	SClipQualityPreset GetClipQualityPreset(int Quality)
	{
		switch(std::clamp(Quality, 0, 2))
		{
		case 0: // Low
			return {30, 26, 0, 15, 480};
		case 2: // High
			return {60, 15, 5, 30, 960};
		default: // Medium
			return {60, 20, 3, 24, 720};
		}
	}

#if defined(CONF_VIDEORECORDER)
	bool ConvertMp4ToGifWithCli(const std::string &InMp4, const std::string &OutGif, int GifFps, int GifWidth)
	{
		// Escape quotes defensively
		auto EscapeQuote = [](const std::string &S) -> std::string {
			std::string Out;
			Out.reserve(S.size() + 8);
			for(char c : S)
			{
				if(c == '"')
					Out += "\\\"";
				else
					Out += c;
			}
			return Out;
		};

		char aCmd[IO_MAX_PATH_LENGTH * 3];
#if defined(CONF_FAMILY_WINDOWS)
		str_format(aCmd, sizeof(aCmd),
			"ffmpeg -y -v error -i \"%s\" -vf \"fps=%d,scale=%d:-1:flags=lanczos,split[s0][s1];[s0]palettegen=stats_mode=diff[p];[s1][p]paletteuse=dither=bayer:bayer_scale=3\" \"%s\" >NUL 2>&1",
			EscapeQuote(InMp4).c_str(), GifFps, GifWidth, EscapeQuote(OutGif).c_str());
#else
		str_format(aCmd, sizeof(aCmd),
			"ffmpeg -y -v error -i \"%s\" -vf \"fps=%d,scale=%d:-1:flags=lanczos,split[s0][s1];[s0]palettegen=stats_mode=diff[p];[s1][p]paletteuse=dither=bayer:bayer_scale=3\" \"%s\" >/dev/null 2>&1",
			EscapeQuote(InMp4).c_str(), GifFps, GifWidth, EscapeQuote(OutGif).c_str());
#endif
		return std::system(aCmd) == 0;
	}

	bool ConvertMp4ToGifNative(const std::string &InMp4, const std::string &OutGif, int GifFps, int GifWidth)
	{
		AVFormatContext *pInFmt = nullptr;
		if(avformat_open_input(&pInFmt, InMp4.c_str(), nullptr, nullptr) < 0)
			return false;
		if(avformat_find_stream_info(pInFmt, nullptr) < 0)
		{
			avformat_close_input(&pInFmt);
			return false;
		}

		int VideoStreamIdx = -1;
		for(unsigned i = 0; i < pInFmt->nb_streams; ++i)
		{
			if(pInFmt->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
			{
				VideoStreamIdx = (int)i;
				break;
			}
		}
		if(VideoStreamIdx < 0)
		{
			avformat_close_input(&pInFmt);
			return false;
		}

		AVStream *pInStream = pInFmt->streams[VideoStreamIdx];
		const AVCodec *pDec = avcodec_find_decoder(pInStream->codecpar->codec_id);
		AVCodecContext *pDecCtx = pDec ? avcodec_alloc_context3(pDec) : nullptr;
		if(!pDecCtx || avcodec_parameters_to_context(pDecCtx, pInStream->codecpar) < 0 || avcodec_open2(pDecCtx, pDec, nullptr) < 0)
		{
			if(pDecCtx)
				avcodec_free_context(&pDecCtx);
			avformat_close_input(&pInFmt);
			return false;
		}

		const int OutW = std::max(64, (std::min(GifWidth, pDecCtx->width)) & ~1);
		const int OutH = std::max(64, ((int)std::lround((double)pDecCtx->height * OutW / std::max(pDecCtx->width, 1))) & ~1);

		AVFormatContext *pOutFmt = nullptr;
		const AVCodec *pEnc = avcodec_find_encoder(AV_CODEC_ID_GIF);
		if(!pEnc || avformat_alloc_output_context2(&pOutFmt, nullptr, "gif", OutGif.c_str()) < 0 || !pOutFmt)
		{
			avcodec_free_context(&pDecCtx);
			avformat_close_input(&pInFmt);
			return false;
		}

		AVStream *pOutStream = avformat_new_stream(pOutFmt, nullptr);
		AVCodecContext *pEncCtx = pOutStream ? avcodec_alloc_context3(pEnc) : nullptr;
		if(!pEncCtx)
		{
			avformat_free_context(pOutFmt);
			avcodec_free_context(&pDecCtx);
			avformat_close_input(&pInFmt);
			return false;
		}

		pEncCtx->width = OutW;
		pEncCtx->height = OutH;
		pEncCtx->pix_fmt = AV_PIX_FMT_RGB8;
		pEncCtx->time_base = AVRational{1, GifFps};
		pEncCtx->framerate = AVRational{GifFps, 1};
		pOutStream->time_base = pEncCtx->time_base;

		bool Ok = false;
		SwsContext *pSws = nullptr;
		AVFrame *pInFrame = av_frame_alloc();
		AVFrame *pOutFrame = av_frame_alloc();
		AVPacket *pInPkt = av_packet_alloc();
		AVPacket *pOutPkt = av_packet_alloc();

		if(pInFrame && pOutFrame && pInPkt && pOutPkt &&
			avcodec_open2(pEncCtx, pEnc, nullptr) >= 0 &&
			avcodec_parameters_from_context(pOutStream->codecpar, pEncCtx) >= 0 &&
			avio_open(&pOutFmt->pb, OutGif.c_str(), AVIO_FLAG_WRITE) >= 0 &&
			avformat_write_header(pOutFmt, nullptr) >= 0)
		{
			pOutFrame->format = pEncCtx->pix_fmt;
			pOutFrame->width = OutW;
			pOutFrame->height = OutH;
			if(av_frame_get_buffer(pOutFrame, 0) >= 0)
			{
				pSws = sws_getContext(pDecCtx->width, pDecCtx->height, pDecCtx->pix_fmt, OutW, OutH, pEncCtx->pix_fmt, SWS_BILINEAR, nullptr, nullptr, nullptr);
				if(pSws)
				{
					int64_t OutPts = 0;
					auto FlushEncoded = [&]() {
						while(avcodec_receive_packet(pEncCtx, pOutPkt) == 0)
						{
							av_packet_rescale_ts(pOutPkt, pEncCtx->time_base, pOutStream->time_base);
							pOutPkt->stream_index = pOutStream->index;
							av_interleaved_write_frame(pOutFmt, pOutPkt);
							av_packet_unref(pOutPkt);
						}
					};

					while(av_read_frame(pInFmt, pInPkt) >= 0)
					{
						if(pInPkt->stream_index == VideoStreamIdx && avcodec_send_packet(pDecCtx, pInPkt) >= 0)
						{
							while(avcodec_receive_frame(pDecCtx, pInFrame) == 0)
							{
								av_frame_make_writable(pOutFrame);
								sws_scale(pSws, pInFrame->data, pInFrame->linesize, 0, pDecCtx->height, pOutFrame->data, pOutFrame->linesize);
								pOutFrame->pts = OutPts++;
								if(avcodec_send_frame(pEncCtx, pOutFrame) >= 0)
									FlushEncoded();
							}
						}
						av_packet_unref(pInPkt);
					}
					avcodec_send_frame(pEncCtx, nullptr);
					FlushEncoded();
					av_write_trailer(pOutFmt);
					Ok = (OutPts > 0);
				}
			}
			avio_closep(&pOutFmt->pb);
		}

		if(pSws)
			sws_freeContext(pSws);
		av_packet_free(&pOutPkt);
		av_packet_free(&pInPkt);
		av_frame_free(&pOutFrame);
		av_frame_free(&pInFrame);
		avcodec_free_context(&pEncCtx);
		avformat_free_context(pOutFmt);
		avcodec_free_context(&pDecCtx);
		avformat_close_input(&pInFmt);
		return Ok;
	}
#endif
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

	// Crisp audible capture sound (unaffected by chat mute)
	GameClient()->m_Sounds.Play(CSounds::CHN_GUI, SOUND_PICKUP_ARMOR, 1.0f);

	char aSub[160];
	if(ExportGif || g_Config.m_JcClipAutoGif)
	{
#if defined(CONF_VIDEORECORDER)
		Storage()->CreateFolder(VIDEOS_SUBDIR, IStorage::TYPE_SAVE);
		char aFullDemoRel[IO_MAX_PATH_LENGTH];
		str_format(aFullDemoRel, sizeof(aFullDemoRel), "%s/%s.demo", CLIPS_SUBDIR, aBaseName);
		m_ClipExportPendingDemoRel = aFullDemoRel;
		m_ClipExportPendingName = aBaseName;
		m_ClipExportPendingAsGif = true;
		m_ClipExportPendingStartTime = time_get();
		str_format(aSub, sizeof(aSub), "Rendering %s.gif (%ds)...", aBaseName, Length);
		ShowToast("Exporting GIF...", aSub, nullptr, false, 4.0f);
#else
		str_format(aSub, sizeof(aSub), "%s (%ds) - Open folder?", aBaseName, Length);
		ShowToast("Clip Saved!", aSub, aCompleteClipsDir, true, 8.0f);
#endif
	}
	else
	{
		str_format(aSub, sizeof(aSub), "%s (%ds) - Open folder?", aBaseName, Length);
		ShowToast("Clip Saved!", aSub, aCompleteClipsDir, true, 8.0f);
	}
}

void CJustClient::ExportClip(const char *pDemoRelPath, const char *pClipName, bool AsGif)
{
#if defined(CONF_VIDEORECORDER)
	if(!pDemoRelPath || pDemoRelPath[0] == '\0' || !pClipName || pClipName[0] == '\0')
		return;

	if(m_ClipExportActive || m_GifConverting.load() || IVideo::Current() != nullptr)
	{
		ShowToast("Clip Export", "Another export is already in progress.", nullptr, false, 3.5f);
		return;
	}

	Storage()->CreateFolder(VIDEOS_SUBDIR, IStorage::TYPE_SAVE);

	const int Quality = std::clamp(g_Config.m_JcClipQuality, 0, 2);
	const SClipQualityPreset Preset = GetClipQualityPreset(Quality);

	// Save current video recorder config so we restore it cleanly after render finishes
	m_ClipExportSavedFps = g_Config.m_ClVideoRecorderFPS;
	m_ClipExportSavedCrf = g_Config.m_ClVideoX264Crf;
	m_ClipExportSavedPreset = g_Config.m_ClVideoX264Preset;
	m_ClipExportSavedSnd = g_Config.m_ClVideoSndEnable;
	m_ClipExportQuality = Quality;

	if(AsGif)
	{
		g_Config.m_ClVideoRecorderFPS = Preset.m_GifFps;
		g_Config.m_ClVideoX264Crf = 20;
		g_Config.m_ClVideoX264Preset = 0; // ultrafast for quick temp MP4
		g_Config.m_ClVideoSndEnable = 0;
	}
	else
	{
		g_Config.m_ClVideoRecorderFPS = Preset.m_Mp4Fps;
		g_Config.m_ClVideoX264Crf = Preset.m_Mp4Crf;
		g_Config.m_ClVideoX264Preset = Preset.m_Mp4Preset;
		g_Config.m_ClVideoSndEnable = 1;
	}

	char aOutVideoRel[IO_MAX_PATH_LENGTH];
	if(AsGif)
		str_format(aOutVideoRel, sizeof(aOutVideoRel), "justclient_clips/%s_giftmp", pClipName);
	else
		str_format(aOutVideoRel, sizeof(aOutVideoRel), "justclient_clips/%s", pClipName);

	char aVideosDir[IO_MAX_PATH_LENGTH];
	Storage()->GetCompletePath(IStorage::TYPE_SAVE, VIDEOS_SUBDIR, aVideosDir, sizeof(aVideosDir));
	m_ClipExportOutFolder = aVideosDir;
	m_ClipExportDisplayName = pClipName;
	m_ClipExportAsGif = AsGif;

	char aTempMp4Full[IO_MAX_PATH_LENGTH];
	char aOutGifFull[IO_MAX_PATH_LENGTH];
	str_format(aTempMp4Full, sizeof(aTempMp4Full), "%s/%s_giftmp.mp4", aVideosDir, pClipName);
	str_format(aOutGifFull, sizeof(aOutGifFull), "%s/%s.gif", aVideosDir, pClipName);
	m_ClipExportTempMp4Full = aTempMp4Full;
	m_ClipExportOutGifFull = aOutGifFull;

	const char *pError = Client()->DemoPlayer_Render(pDemoRelPath, IStorage::TYPE_SAVE, aOutVideoRel, DEMO_SPEED_INDEX_DEFAULT, false);
	if(pError != nullptr)
	{
		// Restore config immediately on error
		g_Config.m_ClVideoRecorderFPS = m_ClipExportSavedFps;
		g_Config.m_ClVideoX264Crf = m_ClipExportSavedCrf;
		g_Config.m_ClVideoX264Preset = m_ClipExportSavedPreset;
		g_Config.m_ClVideoSndEnable = m_ClipExportSavedSnd;
		ShowToast("Export Failed", pError, nullptr, false, 5.0f);
		return;
	}

	m_ClipExportActive = true;
	m_ClipExportStartedVideo = (IVideo::Current() != nullptr);
	GameClient()->m_Menus.SetActive(false);
#else
	(void)pDemoRelPath;
	(void)pClipName;
	(void)AsGif;
	ShowToast("Clip Export", "Video/GIF recording is not enabled in this build.", nullptr, false, 4.0f);
#endif
}

void CJustClient::UpdateClipExport()
{
#if defined(CONF_VIDEORECORDER)
	// Handle deferred Save GIF (wait until save_replay writes the .demo file to disk)
	if(!m_ClipExportPendingDemoRel.empty())
	{
		const int64_t Elapsed = time_get() - m_ClipExportPendingStartTime;
		if(Elapsed >= time_freq() / 2)
		{
			if(Storage()->FileExists(m_ClipExportPendingDemoRel.c_str(), IStorage::TYPE_SAVE))
			{
				const std::string DemoRel = m_ClipExportPendingDemoRel;
				const std::string Name = m_ClipExportPendingName;
				const bool AsGif = m_ClipExportPendingAsGif;
				m_ClipExportPendingDemoRel.clear();
				m_ClipExportPendingName.clear();
				ExportClip(DemoRel.c_str(), Name.c_str(), AsGif);
			}
			else if(Elapsed > time_freq() * 5)
			{
				m_ClipExportPendingDemoRel.clear();
				m_ClipExportPendingName.clear();
				ShowToast("GIF Export", "Timed out waiting for replay file.", nullptr, false, 4.0f);
			}
		}
	}

	if(m_ClipExportActive)
	{
		if(IVideo::Current() != nullptr)
		{
			m_ClipExportStartedVideo = true;
			return;
		}
		if(m_ClipExportStartedVideo || Client()->State() != IClient::STATE_DEMOPLAYBACK)
		{
			// Restore video recorder settings
			g_Config.m_ClVideoRecorderFPS = m_ClipExportSavedFps;
			g_Config.m_ClVideoX264Crf = m_ClipExportSavedCrf;
			g_Config.m_ClVideoX264Preset = m_ClipExportSavedPreset;
			g_Config.m_ClVideoSndEnable = m_ClipExportSavedSnd;
			m_ClipExportActive = false;
			m_ClipExportStartedVideo = false;

			if(!m_ClipExportAsGif)
			{
				char aSub[192];
				str_format(aSub, sizeof(aSub), "%s.mp4 - Open folder?", m_ClipExportDisplayName.c_str());
				GameClient()->m_Sounds.Play(CSounds::CHN_GUI, SOUND_PICKUP_ARMOR, 1.0f);
				ShowToast("Video Exported!", aSub, m_ClipExportOutFolder.c_str(), true, 9.0f);
			}
			else
			{
				const SClipQualityPreset Preset = GetClipQualityPreset(m_ClipExportQuality);
				const std::string InMp4 = m_ClipExportTempMp4Full;
				const std::string OutGif = m_ClipExportOutGifFull;
				const std::string OutDir = m_ClipExportOutFolder;
				const std::string DispName = m_ClipExportDisplayName;
				m_GifConverting.store(true);
				ShowToast("Encoding GIF...", DispName.c_str(), nullptr, false, 4.0f);

				std::thread([this, InMp4, OutGif, OutDir, DispName, Preset]() {
					bool Ok = ConvertMp4ToGifWithCli(InMp4, OutGif, Preset.m_GifFps, Preset.m_GifWidth);
					if(!Ok)
						Ok = ConvertMp4ToGifNative(InMp4, OutGif, Preset.m_GifFps, Preset.m_GifWidth);
					std::remove(InMp4.c_str());
					m_GifConverting.store(false);
					if(Ok)
					{
						m_GifExportPendingPath = DispName + ".gif - Open folder?";
						m_GifExportPendingFolder = OutDir;
						m_GifExportReady.store(true);
					}
					else
					{
						m_GifExportFailed.store(true);
					}
				}).detach();
			}
		}
	}

	if(m_GifExportFailed.exchange(false))
	{
		ShowToast("GIF Export Failed", "Could not encode GIF from clip.", nullptr, false, 5.0f);
	}
#endif
}

void CJustClient::OpenClipsFolder()
{
	Storage()->CreateFolder(CLIPS_SUBDIR, IStorage::TYPE_SAVE);
	char aCompletePath[IO_MAX_PATH_LENGTH];
	Storage()->GetCompletePath(IStorage::TYPE_SAVE, CLIPS_SUBDIR, aCompletePath, sizeof(aCompletePath));
	os_open_file(aCompletePath);
}

void CJustClient::OpenVideosFolder()
{
	Storage()->CreateFolder(VIDEOS_SUBDIR, IStorage::TYPE_SAVE);
	char aCompletePath[IO_MAX_PATH_LENGTH];
	Storage()->GetCompletePath(IStorage::TYPE_SAVE, VIDEOS_SUBDIR, aCompletePath, sizeof(aCompletePath));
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
