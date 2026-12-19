// Pegaso: what protects the user of this computer.
//
//  - Secrets of preferences.ini (the token of the local API, the keys of the video databases
//    and of the search sites, the password of the proxy) are kept encrypted by Windows for
//    the user account (DPAPI): "dpapi:<base64>". A value in clear is still read, and written
//    encrypted at the next start. Copied to another account or computer they cannot be read
//    and count as empty.
//  - "Check my connection": by which way each protocol leaves this computer right now.
//  - "Clear local traces": the search history, the finished and cancelled downloads, the
//    memory of files which are no longer shared, the logs.
//    preferences.ini, [eMule]: ClearTracesOnExit (0).
//  - The check for a new version, off unless the user turns it on (Preferences - General), and
//    by hand whenever the user asks for it: one request to the releases of the project, by the
//    same way as every other web request. When there is a newer one and Pegaso was put here by
//    its installer, it offers to update itself: it downloads that release's installer - only a
//    file of this project, named as its installer is named - checks that it weighs what the
//    project says, and that it matches the fingerprint if the release notes publish one, shows
//    it to the antivirus, and runs it. Nothing is downloaded and nothing is run without being
//    asked first.
//    preferences.ini, [eMule]: PegasoUpdateCheck (0), UpdateCheckUrl (for tests).
#pragma once
#include "resource.h"

CString PegasoProtect(const CString &sSecret);
CString PegasoUnprotect(const CString &sStored);
void	PegasoMigrateSecrets();		// at startup: whatever is still in clear is written encrypted

CString PegasoConnectionReport();	// lines ending in \r\n; main thread
// How hidden the address is, in one word and three colours: 0 nothing leaves but through the VPN or
// the proxy, 1 the address of the connection is in sight, 2 everything is stopped. Main thread.
int		PegasoPrivacyState(CString &sText);

void	PegasoClearTraces();
void	PegasoClearTracesAsk(CWnd *pParent);	// says what goes, asks, clears, says so
bool	PegasoClearTracesOnExit();
void	PegasoSetClearTracesOnExit(bool bOn);

void	PegasoUpdateCheck();		// main thread; does nothing until the days of the preferences have passed
void	PegasoUpdateCheckNow(CWnd *pParent);	// the user asked: now, and it answers even when there is nothing new
// Main thread: deals with what the check or the download found - tells, asks, installs. Called
// when MP_PEGASO_UPDATE_DONE arrives at the main window.
void	PegasoUpdateStep(CWnd *pParent);

class CPegasoConnDlg : public CDialog
{
	DECLARE_DYNAMIC(CPegasoConnDlg)

	enum
	{
		IDD = IDD_PEGASO_CONN
	};

public:
	explicit CPegasoConnDlg(CWnd *pParent = NULL);

protected:
	virtual BOOL OnInitDialog();

	DECLARE_MESSAGE_MAP()
	afx_msg void OnBnClickedRefresh();
	afx_msg void OnBnClickedCopy();
	afx_msg void OnTimer(UINT_PTR nIDEvent);
};
