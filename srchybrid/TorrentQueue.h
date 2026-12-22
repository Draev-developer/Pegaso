// Pegaso: glue between the application and the BitTorrent engine (TorrentEngine.h).
// Main thread only.
#pragma once
#include <map>
#include <set>
#include "TorrentEngine.h"

class CTorrentQueue
{
public:
	CTorrentQueue();

	// preferences.ini, section [eMule]:
	//   TorrentEnabled (1), TorrentPort (6881), TorrentRequireEncryption (0)
	static bool IsEnabledInPrefs();
	static UINT PortInPrefs();
	// The files of a torrent are saved without the folder it brings. preferences.ini: TorrentNoFolder (0)
	static bool NoFolderInPrefs();
	void	SetNoFolder(bool bNoFolder);
	static bool RequireEncryptionInPrefs();
	// Stores the settings and restarts the engine if they differ from the running ones.
	void	ApplyPrefs(bool bEnabled, UINT uPort, bool bRequireEncryption);

	std::vector<STorrentFile> GetFiles(const std::string &id) { return m_engine.GetFiles(id); }
	void	SetFilesWanted(const std::string &id, const std::vector<bool> &wanted);

	void	Start();
	void	Stop();
	bool	IsRunning() const							{ return m_engine.IsRunning(); }

	// Magnet link with a BitTorrent hash, or the path of a .torrent file.
	static bool IsTorrentLink(const CString &sLink);
	// Returns false if the link is not a torrent at all; errors are logged.
	// bUserFile: the path is a .torrent of the user's own, handed over from the command
	// line, from Explorer or typed in, and it is theirs to be taken away once it is in the
	// list. False for the copies Pegaso writes for itself and for the watched folder, which
	// moves what it took to "added" by itself.
	bool	AddLink(const CString &sLink, bool bUserFile = false);

	void	Process();									// called from CDownloadQueue::Process()
	uint32	GetDatarate() const							{ return m_uDatarate; }	// download, bytes per second
	uint32	GetUpDatarate() const						{ return m_uUpDatarate; }
	// Seeding stops when this much has been given back, in percent of the size; 0 = never.
	// preferences.ini: TorrentSeedRatio (default 200)
	static UINT SeedRatioInPrefs();
	const std::vector<STorrentStatus>& GetStatus() const { return m_status; }

	CTorrentEngine& Engine()							{ return m_engine; }
	bool	AddWebSeed(const std::string &id, const CString &sUrl);
	// Plays the largest video or audio of the torrent while it downloads: the pieces are fetched
	// in order and the file is opened as soon as its beginning is there. false: sMessage says
	// why not, or that it will open by itself. preferences.ini: PlayDryRun (tests: nothing is opened)
	bool	Play(const std::string &id, CString &sMessage);
	// A finished torrent whose videos have all been renamed or moved elsewhere by the user leaves
	// the download list - shown there, it would look as if they had not been moved. It stays
	// seeded until it has given back the ratio of the preferences, and is then let go of; with
	// no ratio set (seeding for ever) it stays in the list, so that nothing is seeded out of
	// sight without an end. Kept in <config>\torrents\hidden.txt.
	void	HideIfMoved(const std::string &id);
	int		HiddenSeeds() const;	// how many are being seeded out of the list right now
	void	Pause(const std::string &id)				{ m_engine.Pause(id); }
	void	Resume(const std::string &id)				{ m_engine.Resume(id); }
	void	Remove(const std::string &id, bool bDeleteFiles) { m_engine.Remove(id, bDeleteFiles); }

private:
	void	SyncDownloadList();
	void	RemoveProxies();

	CTorrentEngine m_engine;
	std::map<std::string, class CPartFile*> m_proxies;	// the rows of the download list
	std::vector<STorrentStatus> m_status;	// refreshed once per second
	DWORD	m_dwLastPoll;
	DWORD	m_dwLastReport;
	uint32	m_uDatarate;
	uint32	m_uUpDatarate;
	std::set<std::string> m_ratioStopped;	// stopped once for having reached the seed ratio
	std::set<std::string> m_hidden;			// finished torrents which are not shown in the download list
	std::set<std::string> m_checking;		// torrents whose files the engine is going through, said once
	void	LoadHidden();
	void	SaveHidden() const;
	std::map<std::string, int> m_play;		// torrents to be played when the beginning of that file is there
	std::set<std::string> m_unfinished;		// seen downloading in this session: the ones which go to the folder of their type
	// Going over the shared folders is not cheap, and several torrents finishing close
	// together used to ask for one pass each. They ask here, and it is done once, shortly
	// after the last of them.
	void	ReloadSharedSoon();
	DWORD	m_dwReloadShared;				// when that pass is due; 0 when none is wanted
	// Finished torrents on their way to the folder of their type. A file may be in use for a
	// moment (the antivirus, a player): the move is tried again a few times.
	struct SMove
	{
		CString	folder;
		DWORD	due;		// when to ask the engine
		int		tries;
		bool	asked;		// the engine has been asked and has not answered yet
	};
	std::map<std::string, SMove> m_moves;
	bool	m_bStartTried;
	bool	m_bNetPaused;		// VPN protection has stopped the engine's traffic
	CString	m_sBoundTo;			// bind address the engine was started with
	bool	m_bIPv6;			// whether it was started with IPv6
	CString	m_sProxy;			// the proxy it was started with, as one text
};

extern CTorrentQueue theTorrents;
