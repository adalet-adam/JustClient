#include "../justclient.h"

#include <base/hash.h>
#include <base/log.h>
#include <base/str.h>
#include <base/time.h>

#include <engine/client.h>
#include <engine/shared/config.h>

#include <game/client/gameclient.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#if defined(__has_include)
#if __has_include("discord_rpc_local_secret.h")
#include "discord_rpc_local_secret.h"
#endif
#endif

#ifndef JUSTCLIENT_DISCORD_DEFAULT_APP_ID
#define JUSTCLIENT_DISCORD_DEFAULT_APP_ID "752165779117441075"
#endif

#ifndef JUSTCLIENT_DISCORD_DEFAULT_LARGE_IMAGE
#define JUSTCLIENT_DISCORD_DEFAULT_LARGE_IMAGE ""
#endif

#if defined(CONF_FAMILY_WINDOWS)
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace
{
constexpr uint32_t DISCORD_OP_HANDSHAKE = 0;
constexpr uint32_t DISCORD_OP_FRAME = 1;
constexpr uint32_t DISCORD_OP_CLOSE = 2;
constexpr uint32_t DISCORD_OP_PING = 3;
constexpr uint32_t DISCORD_OP_PONG = 4;

std::string JsonEscape(const char *pStr)
{
	std::string Out;
	if(!pStr)
		return Out;
	Out.reserve(str_length(pStr) + 8);
	for(const unsigned char *p = reinterpret_cast<const unsigned char *>(pStr); *p != '\0'; ++p)
	{
		switch(*p)
		{
		case '\"': Out += "\\\""; break;
		case '\\': Out += "\\\\"; break;
		case '\b': Out += "\\b"; break;
		case '\f': Out += "\\f"; break;
		case '\n': Out += "\\n"; break;
		case '\r': Out += "\\r"; break;
		case '\t': Out += "\\t"; break;
		default:
			if(*p < 0x20)
			{
				char aEsc[8];
				str_format(aEsc, sizeof(aEsc), "\\u%04x", (unsigned)*p);
				Out += aEsc;
			}
			else
			{
				Out.push_back((char)*p);
			}
			break;
		}
	}
	return Out;
}

uint32_t GetCurrentPid()
{
#if defined(CONF_FAMILY_WINDOWS)
	return (uint32_t)GetCurrentProcessId();
#else
	return (uint32_t)getpid();
#endif
}

bool WriteAll(intptr_t Pipe, const void *pData, size_t Size)
{
	if(Pipe < 0)
		return false;
#if defined(CONF_FAMILY_WINDOWS)
	HANDLE Handle = reinterpret_cast<HANDLE>(Pipe);
	const uint8_t *pBytes = static_cast<const uint8_t *>(pData);
	size_t WrittenTotal = 0;
	while(WrittenTotal < Size)
	{
		DWORD Written = 0;
		if(!WriteFile(Handle, pBytes + WrittenTotal, (DWORD)(Size - WrittenTotal), &Written, nullptr))
			return false;
		if(Written == 0)
			return false;
		WrittenTotal += Written;
	}
	return true;
#else
	const int Fd = (int)Pipe;
	const uint8_t *pBytes = static_cast<const uint8_t *>(pData);
	size_t WrittenTotal = 0;
	while(WrittenTotal < Size)
	{
		const ssize_t N = send(Fd, pBytes + WrittenTotal, Size - WrittenTotal, MSG_NOSIGNAL);
		if(N > 0)
		{
			WrittenTotal += (size_t)N;
		}
		else if(N < 0 && errno == EINTR)
		{
			continue;
		}
		else
		{
			return false;
		}
	}
	return true;
#endif
}

bool SendDiscordFrame(intptr_t Pipe, uint32_t OpCode, const std::string &Payload)
{
	if(Pipe < 0 || Payload.size() > 65536)
		return false;
	uint8_t aHeader[8];
	const uint32_t Len = (uint32_t)Payload.size();
	aHeader[0] = (uint8_t)(OpCode & 0xFF);
	aHeader[1] = (uint8_t)((OpCode >> 8) & 0xFF);
	aHeader[2] = (uint8_t)((OpCode >> 16) & 0xFF);
	aHeader[3] = (uint8_t)((OpCode >> 24) & 0xFF);
	aHeader[4] = (uint8_t)(Len & 0xFF);
	aHeader[5] = (uint8_t)((Len >> 8) & 0xFF);
	aHeader[6] = (uint8_t)((Len >> 16) & 0xFF);
	aHeader[7] = (uint8_t)((Len >> 24) & 0xFF);
	if(!WriteAll(Pipe, aHeader, sizeof(aHeader)))
		return false;
	if(Len > 0 && !WriteAll(Pipe, Payload.data(), Len))
		return false;
	return true;
}

void CloseDiscordPipe(intptr_t &Pipe)
{
	if(Pipe < 0)
		return;
#if defined(CONF_FAMILY_WINDOWS)
	CloseHandle(reinterpret_cast<HANDLE>(Pipe));
#else
	close((int)Pipe);
#endif
	Pipe = -1;
}

intptr_t TryOpenDiscordPipe()
{
#if defined(CONF_FAMILY_WINDOWS)
	for(int i = 0; i < 10; ++i)
	{
		char aPath[64];
		str_format(aPath, sizeof(aPath), "\\\\.\\pipe\\discord-ipc-%d", i);
		HANDLE Handle = CreateFileA(aPath, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
		if(Handle != INVALID_HANDLE_VALUE)
			return reinterpret_cast<intptr_t>(Handle);
	}
	return -1;
#else
	std::vector<std::string> vBaseDirs;
	auto AddEnvDir = [&](const char *pEnv) {
		const char *pVal = std::getenv(pEnv);
		if(pVal && pVal[0] != '\0')
		{
			std::string Dir(pVal);
			while(!Dir.empty() && Dir.back() == '/')
				Dir.pop_back();
			if(!Dir.empty())
			{
				vBaseDirs.push_back(Dir);
				vBaseDirs.push_back(Dir + "/app/com.discordapp.Discord");
				vBaseDirs.push_back(Dir + "/snap.discord");
			}
		}
	};
	AddEnvDir("XDG_RUNTIME_DIR");
	AddEnvDir("TMPDIR");
	AddEnvDir("TMP");
	AddEnvDir("TEMP");
	vBaseDirs.emplace_back("/tmp");

	for(const std::string &Dir : vBaseDirs)
	{
		for(int i = 0; i < 10; ++i)
		{
			char aPath[256];
			str_format(aPath, sizeof(aPath), "%s/discord-ipc-%d", Dir.c_str(), i);

			struct sockaddr_un Addr{};
			if(str_length(aPath) >= (int)sizeof(Addr.sun_path))
				continue;

			const int Fd = socket(AF_UNIX, SOCK_STREAM, 0);
			if(Fd < 0)
				continue;

			Addr.sun_family = AF_UNIX;
			str_copy(Addr.sun_path, aPath, sizeof(Addr.sun_path));

			if(connect(Fd, reinterpret_cast<struct sockaddr *>(&Addr), sizeof(Addr)) == 0)
			{
				const int Flags = fcntl(Fd, F_GETFL, 0);
				if(Flags >= 0)
					fcntl(Fd, F_SETFL, Flags | O_NONBLOCK);
				return (intptr_t)Fd;
			}
			close(Fd);
		}
	}
	return -1;
#endif
}
}

void CJustClient::OnDiscordRpcStateChange(int NewState, int OldState)
{
	(void)OldState;
	if(NewState == IClient::STATE_ONLINE)
	{
		const char *pAddr = Client()->ConnectAddressString();
		const std::string NewAddr = pAddr ? pAddr : "";
		if(NewAddr != m_DiscordActiveServerAddr || m_DiscordServerJoinTimestamp <= 0)
		{
			m_DiscordActiveServerAddr = NewAddr;
			m_DiscordServerJoinTimestamp = time_timestamp();
		}
		m_DiscordLastPayloadHash.clear();
		m_DiscordLastSendTime = 0;
	}
	else
	{
		m_DiscordActiveServerAddr.clear();
		m_DiscordServerJoinTimestamp = 0;
		m_DiscordLastPayloadHash.clear();
		m_DiscordLastSendTime = 0;
	}
}

void CJustClient::ShutdownDiscordRpc()
{
	if(m_DiscordPipe >= 0)
	{
		if(m_DiscordReady)
		{
			char aClear[256];
			str_format(aClear, sizeof(aClear),
				"{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%u,\"activity\":null},\"nonce\":\"jc-%u\"}",
				GetCurrentPid(), m_DiscordNonce++);
			SendDiscordFrame(m_DiscordPipe, DISCORD_OP_FRAME, aClear);
		}
		SendDiscordFrame(m_DiscordPipe, DISCORD_OP_CLOSE, "{}");
		CloseDiscordPipe(m_DiscordPipe);
	}
	m_DiscordHandshakeSent = false;
	m_DiscordReady = false;
	m_vDiscordReadBuf.clear();
	m_DiscordLastPayloadHash.clear();
}

void CJustClient::UpdateDiscordRpc()
{
	if(!g_Config.m_JcDiscordRpc)
	{
		if(m_DiscordPipe >= 0)
			ShutdownDiscordRpc();
		return;
	}

	// Throttle IPC polling to 5 Hz instead of running recv() syscalls 15,000 times/sec at ultra-high FPS
	static int64_t s_NextDiscordPoll = 0;
	const int64_t Now = time_get();
	if(Now < s_NextDiscordPoll)
		return;
	const int64_t Freq = time_freq();
	s_NextDiscordPoll = Now + Freq / 5;

	const char *pConfiguredAppId = (g_Config.m_JcDiscordAppId[0] != '\0') ? g_Config.m_JcDiscordAppId : JUSTCLIENT_DISCORD_DEFAULT_APP_ID;
	if(m_DiscordPipe >= 0 && m_DiscordActiveAppId != pConfiguredAppId)
	{
		ShutdownDiscordRpc();
	}

	// 1. Connect to local Discord IPC pipe if disconnected
	if(m_DiscordPipe < 0)
	{
		if(Now < m_DiscordNextConnectTry)
			return;
		m_DiscordNextConnectTry = Now + Freq * 5;

		m_DiscordPipe = TryOpenDiscordPipe();
		if(m_DiscordPipe < 0)
			return;

		m_DiscordActiveAppId = pConfiguredAppId;
		m_DiscordHandshakeSent = false;
		m_DiscordReady = false;
		m_vDiscordReadBuf.clear();
		m_DiscordLastPayloadHash.clear();

		char aHandshake[128];
		str_format(aHandshake, sizeof(aHandshake), "{\"v\":1,\"client_id\":\"%s\"}", JsonEscape(pConfiguredAppId).c_str());
		if(!SendDiscordFrame(m_DiscordPipe, DISCORD_OP_HANDSHAKE, aHandshake))
		{
			CloseDiscordPipe(m_DiscordPipe);
			return;
		}
		m_DiscordHandshakeSent = true;
		log_info("justclient/discord", "Connected to local Discord IPC (app_id=%s)", pConfiguredAppId);
		return;
	}

	// 2. Non-blocking read of incoming IPC frames (READY / PING / CLOSE / ERROR)
	bool Disconnected = false;
#if defined(CONF_FAMILY_WINDOWS)
	HANDLE Handle = reinterpret_cast<HANDLE>(m_DiscordPipe);
	DWORD Avail = 0;
	while(PeekNamedPipe(Handle, nullptr, 0, nullptr, &Avail, nullptr) && Avail > 0)
	{
		uint8_t aTmp[1024];
		DWORD ToRead = std::min<DWORD>(Avail, sizeof(aTmp));
		DWORD ReadBytes = 0;
		if(!ReadFile(Handle, aTmp, ToRead, &ReadBytes, nullptr) || ReadBytes == 0)
		{
			Disconnected = true;
			break;
		}
		m_vDiscordReadBuf.insert(m_vDiscordReadBuf.end(), aTmp, aTmp + ReadBytes);
		if(m_vDiscordReadBuf.size() > 65536)
		{
			Disconnected = true;
			break;
		}
		Avail = 0;
	}
#else
	const int Fd = (int)m_DiscordPipe;
	for(;;)
	{
		uint8_t aTmp[1024];
		const ssize_t N = recv(Fd, aTmp, sizeof(aTmp), 0);
		if(N > 0)
		{
			m_vDiscordReadBuf.insert(m_vDiscordReadBuf.end(), aTmp, aTmp + N);
			if(m_vDiscordReadBuf.size() > 65536)
			{
				Disconnected = true;
				break;
			}
		}
		else if(N == 0)
		{
			Disconnected = true;
			break;
		}
		else
		{
			if(errno == EAGAIN || errno == EWOULDBLOCK)
				break;
			if(errno == EINTR)
				continue;
			Disconnected = true;
			break;
		}
	}
#endif

	while(!Disconnected && m_vDiscordReadBuf.size() >= 8)
	{
		const uint32_t Op = (uint32_t)m_vDiscordReadBuf[0] |
				    ((uint32_t)m_vDiscordReadBuf[1] << 8) |
				    ((uint32_t)m_vDiscordReadBuf[2] << 16) |
				    ((uint32_t)m_vDiscordReadBuf[3] << 24);
		const uint32_t Len = (uint32_t)m_vDiscordReadBuf[4] |
				     ((uint32_t)m_vDiscordReadBuf[5] << 8) |
				     ((uint32_t)m_vDiscordReadBuf[6] << 16) |
				     ((uint32_t)m_vDiscordReadBuf[7] << 24);
		if(Len > 65536)
		{
			Disconnected = true;
			break;
		}
		if(m_vDiscordReadBuf.size() < 8 + (size_t)Len)
			break;

		std::string Msg(reinterpret_cast<const char *>(m_vDiscordReadBuf.data() + 8), Len);
		m_vDiscordReadBuf.erase(m_vDiscordReadBuf.begin(), m_vDiscordReadBuf.begin() + 8 + (size_t)Len);

		if(Op == DISCORD_OP_CLOSE)
		{
			Disconnected = true;
			break;
		}
		else if(Op == DISCORD_OP_PING)
		{
			if(!SendDiscordFrame(m_DiscordPipe, DISCORD_OP_PONG, Msg))
			{
				Disconnected = true;
				break;
			}
		}
		else if(Op == DISCORD_OP_FRAME)
		{
			if(Msg.find("\"READY\"") != std::string::npos)
			{
				m_DiscordReady = true;
				m_DiscordLastPayloadHash.clear();
				m_DiscordLastSendTime = 0;
				log_info("justclient/discord", "Discord Rich Presence READY");
			}
			else if(Msg.find("\"ERROR\"") != std::string::npos)
			{
				log_warn("justclient/discord", "Discord IPC error: %s", Msg.c_str());
			}
		}
	}

	if(Disconnected)
	{
		CloseDiscordPipe(m_DiscordPipe);
		m_DiscordHandshakeSent = false;
		m_DiscordReady = false;
		m_vDiscordReadBuf.clear();
		m_DiscordNextConnectTry = Now + Freq * 5;
		return;
	}

	if(!m_DiscordReady)
		return;

	// Throttle updates cleanly (at most every 3 seconds unless first send)
	if(m_DiscordLastSendTime > 0 && Now < m_DiscordLastSendTime + Freq * 3)
		return;

	// 3. Build activity payload:
	//    - Played server name
	//    - Live player count on server (Cur / Max)
	//    - Time elapsed on server (NO speed record!)
	//    - Large image: JustClient logo (empty by default until a logo is added)
	const bool IsOnline = Client()->State() == IClient::STATE_ONLINE;
	const char *pLargeImage = (g_Config.m_JcDiscordLargeImage[0] != '\0') ? g_Config.m_JcDiscordLargeImage : JUSTCLIENT_DISCORD_DEFAULT_LARGE_IMAGE;

	std::string Details;
	std::string State;
	int CurPlayers = 0;
	int MaxPlayers = 0;
	int64_t StartTs = 0;
	std::string PartyId;

	if(IsOnline)
	{
		const CServerInfo &Info = Client()->ServerInfo();
		if(Info.m_aName[0] != '\0')
			Details = Info.m_aName;
		else if(Client()->ConnectAddressString()[0] != '\0')
			Details = Client()->ConnectAddressString();
		else
			Details = "DDNet Server";

		const char *pMap = GameClient()->Map()->BaseName();
		if(!pMap || pMap[0] == '\0')
			pMap = Info.m_aMap;

		int SnapPlayers = 0;
		for(int i = 0; i < MAX_CLIENTS; ++i)
		{
			if(GameClient()->m_aClients[i].m_Active)
				SnapPlayers++;
		}
		CurPlayers = std::max(1, SnapPlayers > 0 ? SnapPlayers : Info.m_NumClients);
		MaxPlayers = std::max(CurPlayers, Info.m_MaxClients > 0 ? Info.m_MaxClients : 64);

		if(pMap && pMap[0] != '\0')
			State = pMap;
		else
			State = "Playing";

		if(m_DiscordServerJoinTimestamp <= 0)
			m_DiscordServerJoinTimestamp = time_timestamp();
		StartTs = m_DiscordServerJoinTimestamp;

		// Stable party id per server address so Discord displays native "(Cur of Max)" player count
		const char *pAddr = Client()->ConnectAddressString();
		const char *pHashSrc = (pAddr && pAddr[0] != '\0') ? pAddr : Details.c_str();
		char aSha[SHA256_MAXSTRSIZE];
		sha256_str(sha256(pHashSrc, str_length(pHashSrc)), aSha, sizeof(aSha));
		PartyId = aSha;
	}
	else
	{
		Details = "In Main Menu";
	}

	// Build Activity JSON
	std::string Act = "{";
	Act += "\"details\":\"" + JsonEscape(Details.c_str()) + "\"";
	if(!State.empty())
		Act += ",\"state\":\"" + JsonEscape(State.c_str()) + "\"";
	if(StartTs > 0)
	{
		char aTs[64];
		str_format(aTs, sizeof(aTs), ",\"timestamps\":{\"start\":%" PRId64 "}", StartTs);
		Act += aTs;
	}
	if(IsOnline && MaxPlayers > 0)
	{
		char aParty[192];
		str_format(aParty, sizeof(aParty), ",\"party\":{\"id\":\"%s\",\"size\":[%d,%d]}", JsonEscape(PartyId.c_str()).c_str(), CurPlayers, MaxPlayers);
		Act += aParty;
	}
	if(pLargeImage && pLargeImage[0] != '\0')
	{
		Act += ",\"assets\":{";
		Act += "\"large_image\":\"" + JsonEscape(pLargeImage) + "\"";
		Act += ",\"large_text\":\"JustClient\"";
		Act += "}";
	}
	Act += "}";

	if(Act == m_DiscordLastPayloadHash)
		return;

	char aPrefix[128];
	str_format(aPrefix, sizeof(aPrefix), "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%u,\"activity\":", GetCurrentPid());
	char aSuffix[64];
	str_format(aSuffix, sizeof(aSuffix), "},\"nonce\":\"jc-%u\"}", m_DiscordNonce++);

	std::string Frame = std::string(aPrefix) + Act + std::string(aSuffix);
	if(!SendDiscordFrame(m_DiscordPipe, DISCORD_OP_FRAME, Frame))
	{
		CloseDiscordPipe(m_DiscordPipe);
		m_DiscordHandshakeSent = false;
		m_DiscordReady = false;
		m_vDiscordReadBuf.clear();
		m_DiscordNextConnectTry = Now + Freq * 5;
		return;
	}

	m_DiscordLastPayloadHash = Act;
	m_DiscordLastSendTime = Now;
}
