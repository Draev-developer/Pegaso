// Pegaso: glue between the application and the BitTorrent engine.
#include "stdafx.h"
#include "emule.h"
#include "TorrentQueue.h"
#include "Opcodes.h"
#include "Preferences.h"
#include "OtherFunctions.h"
#include "Log.h"
#include "NetGuard.h"
#include "PegasoIPv6.h"
#include "AsyncProxySocketLayer.h"
#include "WebDownload.h"
#include "PartFile.h"
#include "DownloadQueue.h"
#include "SharedFileList.h"
#include "HybridSwarm.h"
#include "StringConversion.h"
#include "emuleDlg.h"
#include "TransferDlg.h"
#include "PegasoAuto.h"
#include "PegasoStrings.h"
#include "SharedFileList.h"
#include "Opcodes.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif

CTorrentQueue theTorrents;

namespace
{
	int LimitFromPrefs(uint64 uBytesPerSec)
	{
		return (uBytesPerSec == UNLIMITED * 1024ull || uBytesPerSec > INT_MAX) ? 0 : (int)uBytesPerSec;
	}

	LPCTSTR StateName(ETorrentState state)
	{
		switch (state) {
		case TS_METADATA:
			return _T("getting metadata");
		case TS_CHECKING:
			return _T("checking");
		case TS_DOWNLOADING:
			return _T("downloading");
		case TS_SEEDING:
			return _T("seeding");
		case TS_PAUSED:
			return _T("paused");
		default:
			return _T("error");
		}
	}
}

CTorrentQueue::CTorrentQueue()
	: m_dwLastPoll()
	, m_dwLastReport()
	, m_uDatarate()
	, m_uUpDatarate()
	, m_dwReloadShared()
	, m_bStartTried()
	, m_bNetPaused()
{
}

UINT CTorrentQueue::SeedRatioInPrefs()
{
	return (UINT)max(0, (int)theApp.GetProfileInt(_T("eMule"), _T("TorrentSeedRatio"), 200));
}

bool CTorrentQueue::IsEnabledInPrefs()
{
	return theApp.GetProfileInt(_T("eMule"), _T("TorrentEnabled"), 1) != 0;
}

UINT CTorrentQueue::PortInPrefs()
{
	const UINT uPort = theApp.GetProfileInt(_T("eMule"), _T("TorrentPort"), 6881);
	return (uPort >= 1024 && uPort <= 65535) ? uPort : 6881;
}

bool CTorrentQueue::RequireEncryptionInPrefs()
{
	return theApp.GetProfileInt(_T("eMule"), _T("TorrentRequireEncryption"), 0) != 0;
}

bool CTorrentQueue::NoFolderInPrefs()
{
	return theApp.GetProfileInt(_T("eMule"), _T("TorrentNoFolder"), 0) != 0;
}

void CTorrentQueue::SetNoFolder(bool bNoFolder)
{
	theApp.WriteProfileInt(_T("eMule"), _T("TorrentNoFolder"), bNoFolder ? 1 : 0);
	m_engine.SetNoRootFolder(bNoFolder);
}

void CTorrentQueue::ApplyPrefs(bool bEnabled, UINT uPort, bool bRequireEncryption)
{
	const bool bChanged = bEnabled != IsEnabledInPrefs() || uPort != PortInPrefs() || bRequireEncryption != RequireEncryptionInPrefs();
	theApp.WriteProfileInt(_T("eMule"), _T("TorrentEnabled"), bEnabled ? 1 : 0);
	theApp.WriteProfileInt(_T("eMule"), _T("TorrentPort"), (int)uPort);
	theApp.WriteProfileInt(_T("eMule"), _T("TorrentRequireEncryption"), bRequireEncryption ? 1 : 0);
	if (bChanged || bEnabled != m_engine.IsRunning()) {
		Stop();
		Start();
	}
}

void CTorrentQueue::SetFilesWanted(const std::string &id, const std::vector<bool> &wanted)
{
	// 'wanted' follows the order of GetFiles()
	const std::vector<STorrentFile> files(m_engine.GetFiles(id));
	std::vector<std::pair<int, bool> > changes;
	for (size_t i = 0; i < files.size() && i < wanted.size(); ++i)
		if (files[i].wanted != wanted[i])
			changes.push_back(std::make_pair(files[i].index, (bool)wanted[i]));
	if (!changes.empty())
		m_engine.SetFilesWanted(id, changes);
}

// The proxy of the preferences as one text: a change of it starts the engine again.
static CString ProxyText()
{
	const ProxySettings &proxy = thePrefs.GetProxySettings();
	CString s;
	if (proxy.bUseProxy)
		s.Format(_T("%u|%s|%u|%d|%s|%s"), proxy.type, (LPCTSTR)proxy.host, proxy.port, (int)proxy.bEnablePassword, (LPCTSTR)proxy.user, (LPCTSTR)proxy.password);
	return s;
}

void CTorrentQueue::Start()
{
	m_bStartTried = true;
	if (m_engine.IsRunning() || !IsEnabledInPrefs())
		return;

	STorrentSettings settings;
	settings.savePath = (LPCTSTR)thePrefs.GetMuleDirectory(EMULE_INCOMINGDIR);
	settings.stateDir = (LPCTSTR)(thePrefs.GetMuleDirectory(EMULE_CONFIGDIR) + _T("torrents\\"));
	settings.userAgent = CStringA(PEGASO_NAME _T("/") PEGASO_VERSION_NAME);
	settings.listenPort = (int)PortInPrefs();
	settings.requireEncryption = RequireEncryptionInPrefs();
	settings.noRootFolder = NoFolderInPrefs();
	m_sBoundTo = theNetGuard.GetBindAddress();	// VPN protection
	settings.bindAddress = CStringA(m_sBoundTo);
	m_bNetPaused = false;
	settings.ipv6 = m_bIPv6 = Pegaso6::Allowed();
	m_sProxy = ProxyText();
	LoadHidden();
	const ProxySettings &proxy = thePrefs.GetProxySettings();
	if (proxy.bUseProxy) {
		// the proxy of the preferences is for everything, not for eD2K alone
		settings.proxyType = proxy.type == PROXYTYPE_SOCKS5 ? 5 : (proxy.type == PROXYTYPE_SOCKS4 || proxy.type == PROXYTYPE_SOCKS4A) ? 4 : 1;
		settings.proxyHost = CStringA(proxy.host);
		settings.proxyPort = proxy.port;
		if (proxy.bEnablePassword) {
			settings.proxyUser = CStringA(StrToUtf8(proxy.user));
			settings.proxyPassword = CStringA(StrToUtf8(proxy.password));
		}
	}
	settings.downloadLimit = LimitFromPrefs(thePrefs.GetMaxDownloadInBytesPerSec(false));
	settings.uploadLimit = LimitFromPrefs(thePrefs.GetMaxUpload() == UNLIMITED ? UNLIMITED * 1024ull : thePrefs.GetMaxUpload() * 1024ull);

	std::wstring error;
	if (m_engine.Start(settings, error))
		AddLogLine(false, _T("BitTorrent engine started"));
	else
		LogError(LOG_STATUSBAR, _T("BitTorrent engine failed to start: %s"), error.c_str());
}

void CTorrentQueue::Stop()
{
	if (m_engine.IsRunning()) {
		m_engine.Stop();
		AddLogLine(false, _T("BitTorrent engine stopped"));
	}
	m_status.clear();
	m_uDatarate = 0;
	// the stand-ins belong to the download queue, which deletes them when the application closes
	if (!theApp.IsClosing())
		RemoveProxies();
	m_proxies.clear();
}

void CTorrentQueue::RemoveProxies()
{
	for (const auto &entry : m_proxies) {
		theApp.downloadqueue->RemoveFile(entry.second);
		theApp.emuledlg->transferwnd->GetDownloadList().RemoveFile(entry.second);
		delete entry.second;
	}
	m_proxies.clear();
}

// Keeps one row per torrent in the download list.
void CTorrentQueue::SyncDownloadList()
{
	if (theApp.IsClosing() || theApp.downloadqueue == NULL || theApp.emuledlg == NULL || theApp.emuledlg->transferwnd == NULL)
		return;
	std::map<std::string, CPartFile*> gone(m_proxies);
	for (const STorrentStatus &st : m_status) {
		if (theHybrid.IsHelper(st.id))	// a source of another download: no row of its own
			continue;
		if (st.finished && m_hidden.count(st.id) != 0)	// its files were taken elsewhere by the user: see HideIfMoved()
			continue;
		const auto it = m_proxies.find(st.id);
		if (it != m_proxies.end()) {
			it->second->UpdateFromTorrent(st);
			gone.erase(st.id);
		} else {
			CPartFile *pFile = CPartFile::CreateTorrentProxy(st);
			m_proxies[st.id] = pFile;
			theApp.downloadqueue->AddDownload(pFile, false);
		}
	}
	for (const auto &entry : gone) {
		theApp.downloadqueue->RemoveFile(entry.second);
		theApp.emuledlg->transferwnd->GetDownloadList().RemoveFile(entry.second);
		delete entry.second;
		m_proxies.erase(entry.first);
	}
}

bool CTorrentQueue::AddWebSeed(const std::string &id, const CString &sUrl)
{
	CString s(sUrl);
	s.Trim();
	if (!CWebDownloadQueue::IsWebUrl(s)) {
		LogError(LOG_STATUSBAR, _T("Not a web address: %s"), (LPCTSTR)s);
		return false;
	}
	if (!m_engine.AddWebSeed(id, std::string(CStringA(EncodeUrlUtf8(s)))))
		return false;
	AddLogLine(true, _T("Web source added to the torrent: %s"), (LPCTSTR)s);
	return true;
}

bool CTorrentQueue::IsTorrentLink(const CString &sLink)
{
	CString s(sLink);
	s.Trim(_T(" \t\r\n\""));
	if (_tcsnicmp(s, _T("magnet:?"), 8) == 0)
		return CTorrentEngine::IsTorrentMagnet(std::string(CStringA(s)));
	return s.GetLength() > 8 && s.Right(8).CompareNoCase(_T(".torrent")) == 0 && s.Find(_T("://")) < 0;
}

bool CTorrentQueue::AddLink(const CString &sLink, bool bUserFile)
{
	if (!IsTorrentLink(sLink))
		return false;
	CString s(sLink);
	s.Trim(_T(" \t\r\n\""));
	if (!m_bStartTried)
		Start();

	std::wstring error;
	bool bOk;
	const bool bFile = (_tcsnicmp(s, _T("magnet:?"), 8) != 0);
	if (!bFile)
		bOk = m_engine.AddMagnet(std::string(CStringA(s)), error);
	else
		bOk = m_engine.AddTorrentFile(std::wstring((LPCTSTR)s), error);
	if (!bOk)
		LogError(LOG_STATUSBAR, _T("Torrent not added: %s"), error.c_str());
	else if (bFile && bUserFile && theApp.GetProfileInt(_T("eMule"), _T("TorrentDeleteAdded"), 1) != 0) {
		// The .torrent has been read whole and the download does not need it any more: what
		// the user handed over is not left behind in the folder they took it from. It goes
		// to the recycle bin, where they can take it back (Preferences: RemoveFilesToBin).
		// A torrent made by Pegaso itself is not touched: that one is seeded without
		// passing through here. TorrentDeleteAdded=0 in preferences.ini leaves them all.
		if (::PathFileExists(s) && ShellDeleteFile(s))
			AddLogLine(false, _T("The torrent file is in the download list, so it has been removed: %s"), (LPCTSTR)s);
		else if (::PathFileExists(s))
			AddLogLine(false, _T("The torrent file could not be removed, it is left where it was: %s"), (LPCTSTR)s);
	}
	return true;
}

namespace
{
	bool IsMedia(const std::wstring &path)
	{
		const CString sType(GetFileTypeByName(path.c_str()));
		return sType == _T(ED2KFTSTR_VIDEO) || sType == _T(ED2KFTSTR_AUDIO);
	}

	// what has to be there of a file before a player is given it
	int64_t PlayNeeded(int64_t size)
	{
		return min(size, max((int64_t)8 * 1024 * 1024, size / 50));
	}

	void OpenForPlaying(const std::wstring &path)
	{
		if (theApp.GetProfileInt(_T("eMule"), _T("PlayDryRun"), 0) != 0) {
			AddLogLine(false, _T("Play: would open %s"), path.c_str());
			return;
		}
		AddLogLine(true, _T("Playing %s"), path.c_str());
		::ShellExecute(NULL, _T("open"), path.c_str(), NULL, NULL, SW_SHOWNORMAL);
	}

	const STorrentFile* LargestWanted(const std::vector<STorrentFile> &files, bool bMediaOnly)
	{
		const STorrentFile *pBest = NULL;
		for (const STorrentFile &file : files)
			if (file.wanted && (!bMediaOnly || IsMedia(file.path)) && (pBest == NULL || file.size > pBest->size))
				pBest = &file;
		return pBest;
	}
}

// see TorrentQueue.h
void CTorrentQueue::ReloadSharedSoon()
{
	m_dwReloadShared = ::GetTickCount() + 4000;
	if (m_dwReloadShared == 0)
		m_dwReloadShared = 1;	// 0 means that none is wanted; the tick count wraps round
}

void CTorrentQueue::LoadHidden()
{
	m_hidden.clear();
	CStdioFile file;
	if (!file.Open(thePrefs.GetMuleDirectory(EMULE_CONFIGDIR) + _T("torrents\\hidden.txt"), CFile::modeRead | CFile::typeText))
		return;
	CString sLine;
	while (file.ReadString(sLine))
		if (sLine.Trim().GetLength() == 40)
			m_hidden.insert(std::string(CStringA(sLine)));
}

void CTorrentQueue::SaveHidden() const
{
	CStdioFile file;
	if (!file.Open(thePrefs.GetMuleDirectory(EMULE_CONFIGDIR) + _T("torrents\\hidden.txt"), CFile::modeCreate | CFile::modeWrite | CFile::typeText))
		return;
	for (const std::string &id : m_hidden)
		file.WriteString(CString(id.c_str()) + _T("\n"));
}

void CTorrentQueue::HideIfMoved(const std::string &id)
{
	if (SeedRatioInPrefs() == 0 || m_hidden.count(id) != 0)
		return;
	bool bFinished = false;
	std::wstring name;
	for (const STorrentStatus &st : m_status)
		if (st.id == id) {
			bFinished = st.finished;
			name = st.name;
		}
	if (!bFinished)
		return;
	// every video it brought has a place of its own now (a full path, as opposed to one inside the torrent)
	int iVideos = 0;
	for (const STorrentFile &file : m_engine.GetFiles(id)) {
		if (!file.wanted || CString(GetFileTypeByName(file.path.c_str())) != _T(ED2KFTSTR_VIDEO))
			continue;
		++iVideos;
		const bool bPlaced = file.path.size() > 2 && (file.path[1] == L':' || (file.path[0] == L'\\' && file.path[1] == L'\\'));
		if (!bPlaced)
			return;
	}
	if (iVideos == 0)
		return;
	m_hidden.insert(id);
	SaveHidden();
	AddLogLine(true, _T("Torrent \"%s\": its videos have been moved, so it leaves the download list; it stays seeded until it has shared %u%% of its size"), name.c_str(), SeedRatioInPrefs());
	SyncDownloadList();
}

int CTorrentQueue::HiddenSeeds() const
{
	int iCount = 0;
	for (const STorrentStatus &st : m_status)
		iCount += static_cast<int>(st.finished && m_hidden.count(st.id) != 0);
	return iCount;
}

bool CTorrentQueue::Play(const std::string &id, CString &sMessage)
{
	const std::vector<STorrentFile> files(m_engine.GetFiles(id));
	const STorrentFile *pFile = LargestWanted(files, true);
	const int64_t iReady = pFile != NULL ? m_engine.PlayFile(id, pFile->index) : -1;
	if (iReady < 0) {
		sMessage = GetPegasoString(PS_PLAY_NONE);
		return false;
	}
	const int64_t iNeeded = PlayNeeded(pFile->size);
	if (iReady >= iNeeded) {
		m_play.erase(id);
		OpenForPlaying(pFile->fullPath);
		return true;
	}
	m_play[id] = pFile->index;
	sMessage.Format(GetPegasoString(PS_PLAY_WAIT), (LPCTSTR)CastItoXBytes((uint64)iReady), (LPCTSTR)CastItoXBytes((uint64)iNeeded));
	return false;
}

void CTorrentQueue::Process()
{
	if (!m_bStartTried)
		Start();
	if (!m_engine.IsRunning())
		return;
	// VPN protection: the adapter address changed (connected, reconnected, dropped) -> bind again
	if (theNetGuard.GetBindAddress() != m_sBoundTo || Pegaso6::Allowed() != m_bIPv6 || ProxyText() != m_sProxy) {
		Stop();
		Start();
		if (!m_engine.IsRunning())
			return;
	}
	if (theNetGuard.IsBlocked() != m_bNetPaused) {
		m_bNetPaused = theNetGuard.IsBlocked();
		m_engine.PauseSession(m_bNetPaused);
	}
	const DWORD dwNow = ::GetTickCount();
	if (dwNow - m_dwLastPoll < 1000)
		return;
	m_dwLastPoll = dwNow;

	// the pass over the shared folders the torrents asked for, once for all of them
	if (m_dwReloadShared != 0 && (int)(dwNow - m_dwReloadShared) >= 0 && theApp.sharedfiles != NULL) {
		if (theApp.sharedfiles->IsReloading())
			ReloadSharedSoon();		// one is running: ask again once it is over
		else {
			m_dwReloadShared = 0;
			theApp.sharedfiles->Reload();
		}
	}

	// The download limit covers ed2k, web and torrents together: the torrents get what the
	// others leave, but never less than a tenth.
	int iDownLimit = LimitFromPrefs(thePrefs.GetMaxDownloadInBytesPerSec(true));
	if (iDownLimit > 0 && theApp.downloadqueue != NULL) {
		const uint32 uTotal = theApp.downloadqueue->GetDatarate();
		const int iOther = (int)min((uint32)INT_MAX / 2, uTotal > m_uDatarate ? uTotal - m_uDatarate : 0);
		const int iFloor = max(iDownLimit / 10, 1024);
		iDownLimit = (iOther + iFloor < iDownLimit) ? iDownLimit - iOther : iFloor;
	}
	m_engine.SetLimits(iDownLimit
		, LimitFromPrefs(thePrefs.GetMaxUpload() == UNLIMITED ? UNLIMITED * 1024ull : thePrefs.GetMaxUpload() * 1024ull));

	std::vector<STorrentEvent> events;
	m_engine.Poll(events);
	for (const STorrentEvent &ev : events) {
		switch (ev.kind) {
		case TE_ADDED:
			AddLogLine(true, _T("Torrent added: %s"), ev.name.empty() ? CString(CStringA(ev.id.c_str())).GetString() : ev.name.c_str());
			break;
		case TE_METADATA:
			AddLogLine(false, _T("Torrent metadata received: %s"), ev.name.c_str());
			break;
		case TE_FINISHED:
			if (theHybrid.IsHelper(ev.id))	// not a download of its own, see HybridSwarm.h
				break;
			AddLogLine(true, _T("Torrent finished: %s"), ev.name.c_str());
			// One which was already complete when Pegaso opened has been looked over, not
			// downloaded: nothing of it is new on the disk. Marking every one of its files
			// again and going over the shared folders once per torrent was the better part of
			// what a program with many torrents did while it was starting.
			if (m_engine.WasCompleteAtLoad(ev.id)) {
				m_unfinished.erase(ev.id);
				break;
			}
			// mark what was downloaded as coming from the Internet, like any other download
			for (const STorrentFile &file : m_engine.GetFiles(ev.id))
				if (file.wanted)
					PegasoMarkFromInternet(CString(file.fullPath.c_str()));
			{
				// downloaded in this session (not one which was complete already): it goes whole to
				// the folder set for the type of its largest file
				CString sFolder;
				if (m_unfinished.erase(ev.id) != 0 || ev.text == L"downloaded") {
					const std::vector<STorrentFile> files(m_engine.GetFiles(ev.id));
					const STorrentFile *pLargest = LargestWanted(files, false);
					if (pLargest != NULL)
						sFolder = PegasoAuto::TypeFolder(pLargest->path.c_str());
				}
				if (!sFolder.IsEmpty()) {
					// its files are offered on eD2K from there, once they have arrived: looked at
					// here and now, they would be in use when the engine comes to move them
					AddLogLine(false, _T("Torrent \"%s\" goes to %s"), ev.name.c_str(), (LPCTSTR)sFolder);
					SMove move = {sFolder, ::GetTickCount() + 1500, 0, false};
					m_moves[ev.id] = move;
				} else
					ReloadSharedSoon();	// what landed in the incoming folder is offered on the ed2k and Kad networks as well
			}
			break;
		case TE_MOVE_FAILED:
			{
				const std::map<std::string, SMove>::iterator it = m_moves.find(ev.id);
				if (it != m_moves.end() && ++it->second.tries < 8) {
					it->second.asked = false;
					it->second.due = ::GetTickCount() + 8000;
				} else {
					LogError(LOG_STATUSBAR, _T("Torrent \"%s\" stays where it is, its files could not be moved: %s"), ev.name.c_str(), ev.text.c_str());
					if (it != m_moves.end())
						m_moves.erase(it);
					ReloadSharedSoon();
				}
			}
			break;
		case TE_MOVED:
			m_moves.erase(ev.id);
			// outside of the shared folders, its files are shared on eD2K one by one
			if (theApp.sharedfiles != NULL) {
				for (const STorrentFile &file : m_engine.GetFiles(ev.id)) {
					const CString sPath(file.fullPath.c_str());
					const CString sDir(sPath.Left(sPath.ReverseFind(_T('\\'))));
					if (file.wanted && !theApp.sharedfiles->ShouldBeShared(sDir, sPath, false))
						theApp.sharedfiles->AddSingleSharedFile(sPath, true);
				}
				theApp.sharedfiles->Save();
				ReloadSharedSoon();
			}
			break;
		case TE_REMOVED:
			AddLogLine(false, _T("Torrent removed: %s"), ev.name.c_str());
			break;
		case TE_ERROR:
			{
				// never an error without a reason and without saying which torrent: a message
				// which says nothing cannot be acted upon
				const CString sWhich(ev.name.empty() ? CString(CStringA(ev.id.c_str())) : CString(ev.name.c_str()));
				const CString sWhy(ev.text.empty() ? CString(_T("no reason given by the engine")) : CString(ev.text.c_str()));
				LogError(LOG_STATUSBAR, _T("Torrent error: %s - %s"), sWhich.IsEmpty() ? _T("(unknown torrent)") : (LPCTSTR)sWhich, (LPCTSTR)sWhy);
			}
			break;
		case TE_INFO:
			AddDebugLogLine(false, _T("BitTorrent: %s"), ev.text.c_str());
		}
	}

	m_status = m_engine.GetStatus();
	for (const STorrentStatus &st : m_status) {
		if (st.state == TS_DOWNLOADING && !st.finished && st.done < st.size)
			m_unfinished.insert(st.id);
		// A check is not a download, and it is not free either: it reads everything the torrent
		// has from the disk. It happens when a file of the torrent is not where, or not as, the
		// engine left it - the usual reason being that something outside Pegaso touched it.
		if (st.state == TS_CHECKING && st.readingFiles) {
			if (m_checking.insert(st.id).second)
				AddLogLine(false, _T("Torrent \"%s\": its files are being checked against what the torrent says they should be; this reads them all and takes a while. It happens when a file was moved, replaced or written to outside Pegaso.")
					, st.name.empty() ? CString(CStringA(st.id.c_str())).GetString() : st.name.c_str());
		} else if (m_checking.erase(st.id) != 0 && st.state != TS_ERROR) {
			const CString sName(st.name.empty() ? CString(CStringA(st.id.c_str())) : CString(st.name.c_str()));
			if (!st.finished && st.done < st.size && m_engine.WasCompleteAtLoad(st.id) && st.state != TS_PAUSED) {
				// It was complete and it is not any more: its files were moved, replaced or
				// written to while Pegaso was not running. Downloading them again behind the
				// user's back - gigabytes, for a file they may have moved on purpose - is not
				// Pegaso's call: the torrent waits, and they decide.
				m_engine.Pause(st.id);
				LogWarning(LOG_STATUSBAR, _T("Torrent \"%s\" is paused: it was complete, and the check found %s of it missing. Its files were moved, replaced or written to outside Pegaso. Resume it to fetch that part again, or remove the torrent to keep the files as they are.")
					, (LPCTSTR)sName, (LPCTSTR)CastItoXBytes((uint64)max((int64_t)0, st.size - st.done)));
			} else
				AddLogLine(false, _T("Torrent \"%s\": the check is done"), (LPCTSTR)sName);
		}
	}
	for (std::map<std::string, SMove>::iterator it = m_moves.begin(); it != m_moves.end(); ++it)
		if (!it->second.asked && (int)(dwNow - it->second.due) >= 0) {
			it->second.asked = true;
			m_engine.MoveStorage(it->first, std::wstring((LPCTSTR)it->second.folder));
		}
	// the torrents asked to be played: as soon as the beginning of the file is there
	for (std::map<std::string, int>::iterator it = m_play.begin(); it != m_play.end();) {
		const int64_t iReady = m_engine.PlayFile(it->first, it->second);
		const STorrentFile *pFile = NULL;
		const std::vector<STorrentFile> files(iReady >= 0 ? m_engine.GetFiles(it->first) : std::vector<STorrentFile>());
		for (const STorrentFile &file : files)
			if (file.index == it->second)
				pFile = &file;
		if (pFile == NULL)
			it = m_play.erase(it);
		else if (iReady >= PlayNeeded(pFile->size)) {
			OpenForPlaying(pFile->fullPath);
			it = m_play.erase(it);
		} else
			++it;
	}
	theHybrid.Process(m_engine, m_status);
	SyncDownloadList();
	uint32 uRate = 0;
	uint32 uUpRate = 0;
	const UINT uSeedRatio = SeedRatioInPrefs();
	for (const STorrentStatus &st : m_status) {
		uRate += (uint32)max(0, st.downloadRate);
		uUpRate += (uint32)max(0, st.uploadRate);
		// enough given back: stop seeding (once; the user may resume it)
		if (uSeedRatio > 0 && st.state == TS_SEEDING && st.size > 0 && !theHybrid.IsHelper(st.id)
			&& (double)st.uploaded * 100.0 >= (double)st.size * uSeedRatio && m_ratioStopped.insert(st.id).second)
		{
			if (m_hidden.count(st.id) != 0) {
				// out of the list, nobody could resume it or take it away: it is let go of (its files stay)
				m_engine.Remove(st.id, false);
				m_hidden.erase(st.id);	// here and nowhere else: the engine also says "removed" of every torrent when it stops
				SaveHidden();
				AddLogLine(false, _T("Torrent \"%s\": shared %u%% of its size; it is no longer seeded"), st.name.c_str(), uSeedRatio);
				continue;
			}
			m_engine.Pause(st.id);
			AddLogLine(false, _T("Torrent \"%s\": shared %u%% of its size, seeding stopped"), st.name.c_str(), uSeedRatio);
		}
	}
	m_uDatarate = uRate;
	m_uUpDatarate = uUpRate;
	if (uRate > 0)
		theApp.UpdateReceivedBytes(uRate);	// about one second worth of data: keeps the session statistics going

	// until the torrents have their place in the transfer window, the verbose log tells how they are doing
	if (thePrefs.GetVerbose() && dwNow - m_dwLastReport >= 15000) {
		m_dwLastReport = dwNow;
		for (const STorrentStatus &st : m_status)
			if (st.state != TS_SEEDING && st.state != TS_PAUSED)
				AddDebugLogLine(false, _T("Torrent \"%s\": %s, %s of %s, %s/s, %d peers (%d seeds)%s%s")
					, st.name.c_str(), StateName(st.state)
					, (LPCTSTR)CastItoXBytes((uint64)st.done), (LPCTSTR)CastItoXBytes((uint64)st.size)
					, (LPCTSTR)CastItoXBytes((uint64)max(0, st.downloadRate)), st.peers, st.seeds
					, st.error.empty() ? _T("") : _T(" - "), st.error.c_str());
	}
}
