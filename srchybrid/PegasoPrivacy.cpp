// Pegaso: what protects the user of this computer. See PegasoPrivacy.h.
#include "stdafx.h"
#include <winhttp.h>
#include <wincrypt.h>
#include <iphlpapi.h>
#include <ws2tcpip.h>
#include <string>
#include <thread>
#include <vector>
#include "emule.h"
#include "emuleDlg.h"
#include "PegasoPrivacy.h"
#include "PegasoStrings.h"
#include "PegasoBridge.h"
#include "PegasoIPv6.h"
#include "NetGuard.h"
#include "TorrentQueue.h"
#include "WebDownload.h"
#include "Preferences.h"
#include "Opcodes.h"
#include "OtherFunctions.h"
#include "StringConversion.h"
#include "KnownFileList.h"
#include "SearchDlg.h"
#include "ServerWnd.h"
#include "TransferDlg.h"
#include "DownloadListCtrl.h"
#include "Log.h"
#include "MenuCmds.h"
#include "cryptopp/sha.h"
#include "Version.h"

#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "iphlpapi.lib")

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif

namespace
{
	const TCHAR PROTECTED_PREFIX[] = _T("dpapi:");
	const TCHAR UPDATE_URL[] = _T("https://api.github.com/repos/Draev-developer/Pegaso/releases/latest");
}

// ---------------------------------------------------------------- secrets

CString PegasoProtect(const CString &sSecret)
{
	if (sSecret.IsEmpty())
		return sSecret;
	const CStringA sUtf8(StrToUtf8(sSecret));
	DATA_BLOB in;
	in.pbData = (BYTE*)(LPCSTR)sUtf8;
	in.cbData = (DWORD)sUtf8.GetLength();
	DATA_BLOB out = {};
	if (!::CryptProtectData(&in, L"Pegaso", NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out))
		return sSecret;		// better in clear than lost
	CString sResult(sSecret);
	DWORD dwChars = 0;
	if (::CryptBinaryToString(out.pbData, out.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, NULL, &dwChars)) {
		CString sText;
		if (::CryptBinaryToString(out.pbData, out.cbData, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, sText.GetBuffer((int)dwChars), &dwChars)) {
			sText.ReleaseBuffer();
			sResult = PROTECTED_PREFIX + sText;
		} else
			sText.ReleaseBuffer(0);
	}
	::LocalFree(out.pbData);
	return sResult;
}

CString PegasoUnprotect(const CString &sStored)
{
	const int iPrefix = _countof(PROTECTED_PREFIX) - 1;
	if (sStored.Left(iPrefix) != PROTECTED_PREFIX)
		return sStored;
	const CString sText(sStored.Mid(iPrefix));
	DWORD dwSize = 0;
	if (!::CryptStringToBinary(sText, 0, CRYPT_STRING_BASE64, NULL, &dwSize, NULL, NULL) || dwSize == 0)
		return CString();
	std::vector<BYTE> data(dwSize);
	if (!::CryptStringToBinary(sText, 0, CRYPT_STRING_BASE64, data.data(), &dwSize, NULL, NULL))
		return CString();
	DATA_BLOB in;
	in.pbData = data.data();
	in.cbData = dwSize;
	DATA_BLOB out = {};
	if (!::CryptUnprotectData(&in, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out))
		return CString();	// another account, another computer
	const CString sResult(OptUtf8ToStr(CStringA(reinterpret_cast<LPCSTR>(out.pbData), (int)out.cbData)));
	::SecureZeroMemory(out.pbData, out.cbData);
	::LocalFree(out.pbData);
	return sResult;
}

void PegasoMigrateSecrets()
{
	const int iPrefix = _countof(PROTECTED_PREFIX) - 1;
	// kept as they were typed
	static const LPCTSTR s_apszPlain[] = {_T("ApiToken")};
	for (LPCTSTR pszKey : s_apszPlain) {
		const CString sValue(theApp.GetProfileString(_T("eMule"), pszKey, _T("")));
		if (!sValue.IsEmpty() && sValue.Left(iPrefix) != PROTECTED_PREFIX)
			theApp.WriteProfileString(_T("eMule"), pszKey, PegasoProtect(sValue));
	}
	// kept URL-encoded
	CStringArray asKeys;
	asKeys.Add(_T("RenameKeyTmdb"));
	asKeys.Add(_T("RenameKeyOmdb"));
	asKeys.Add(_T("RenameKeyTvdb"));
	const int iSites = min(64, (int)theApp.GetProfileInt(_T("eMule"), _T("TorznabCount"), 0));
	for (int i = 0; i < iSites; ++i) {
		CString sKey;
		sKey.Format(_T("Torznab%dKey"), i);
		asKeys.Add(sKey);
	}
	for (INT_PTR i = 0; i < asKeys.GetCount(); ++i) {
		const CString sValue(theApp.GetProfileString(_T("eMule"), asKeys[i], _T("")));
		if (!sValue.IsEmpty() && sValue.Left(iPrefix) != PROTECTED_PREFIX)
			theApp.WriteProfileString(_T("eMule"), asKeys[i], PegasoProtect(CString(OptUtf8ToStr(URLDecode(sValue)))));
	}
}

// ---------------------------------------------------------------- the way out, right now

namespace
{
	// The adapter the system would send a packet to the internet through. Nothing is sent.
	bool BestRoute(int iFamily, CString &sName, CString &sAddress)
	{
		SOCKADDR_STORAGE dest = {};
		if (iFamily == AF_INET) {
			sockaddr_in *p = reinterpret_cast<sockaddr_in*>(&dest);
			p->sin_family = AF_INET;
			::inet_pton(AF_INET, "1.1.1.1", &p->sin_addr);
		} else {
			sockaddr_in6 *p = reinterpret_cast<sockaddr_in6*>(&dest);
			p->sin6_family = AF_INET6;
			::inet_pton(AF_INET6, "2606:4700:4700::1111", &p->sin6_addr);
		}
		DWORD dwIndex = 0;
		if (::GetBestInterfaceEx(reinterpret_cast<sockaddr*>(&dest), &dwIndex) != NO_ERROR)
			return false;
		ULONG uSize = 32 * 1024;
		std::vector<BYTE> buffer(uSize);
		const ULONG uFlags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
		ULONG uResult = ::GetAdaptersAddresses(AF_UNSPEC, uFlags, NULL, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &uSize);
		if (uResult == ERROR_BUFFER_OVERFLOW) {
			buffer.resize(uSize);
			uResult = ::GetAdaptersAddresses(AF_UNSPEC, uFlags, NULL, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()), &uSize);
		}
		if (uResult != NO_ERROR)
			return false;
		for (const IP_ADAPTER_ADDRESSES *p = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data()); p != NULL; p = p->Next) {
			if ((iFamily == AF_INET ? p->IfIndex : p->Ipv6IfIndex) != dwIndex)
				continue;
			sName = p->FriendlyName;
			sAddress.Empty();
			for (const IP_ADAPTER_UNICAST_ADDRESS *pAddr = p->FirstUnicastAddress; pAddr != NULL; pAddr = pAddr->Next) {
				const sockaddr *sa = pAddr->Address.lpSockaddr;
				if (sa == NULL || sa->sa_family != iFamily)
					continue;
				TCHAR szText[INET6_ADDRSTRLEN] = {};
				if (iFamily == AF_INET)
					::InetNtop(AF_INET, const_cast<IN_ADDR*>(&reinterpret_cast<const sockaddr_in*>(sa)->sin_addr), szText, _countof(szText));
				else {
					const in6_addr &addr = reinterpret_cast<const sockaddr_in6*>(sa)->sin6_addr;
					if (IN6_IS_ADDR_LINKLOCAL(&addr))
						continue;
					::InetNtop(AF_INET6, const_cast<in6_addr*>(&addr), szText, _countof(szText));
				}
				sAddress = szText;
				break;
			}
			return true;
		}
		return false;
	}

	CString Formatted(EPegasoString id, LPCTSTR psz1, LPCTSTR psz2 = _T(""))
	{
		CString s;
		s.Format(GetPegasoString(id), psz1, psz2);
		return s;
	}
}

CString PegasoConnectionReport()
{
	const ProxySettings &proxy = thePrefs.GetProxySettings();
	const bool bBound = theNetGuard.IsActive() && theNetGuard.IsUp();
	CString sReport;

	// ---- what is set
	if (!theNetGuard.IsActive())
		sReport += GetPegasoString(PS_CC_VPN_OFF);
	else if (theNetGuard.IsUp())
		sReport += Formatted(PS_CC_VPN_ON, theNetGuard.GetAdapter(), theNetGuard.GetBindAddress());
	else
		sReport += Formatted(PS_CC_VPN_DOWN, theNetGuard.GetAdapter());
	sReport += _T("\r\n");
	if (theNetGuard.IsActive())
		sReport += GetPegasoString(theNetGuard.HasKillSwitch() ? PS_CC_KILL_ON : PS_CC_KILL_OFF) + CString(_T("\r\n"));
	CString sProxy;
	if (proxy.bUseProxy) {
		static const LPCTSTR s_apszType[] = {_T(""), _T("SOCKS4"), _T("SOCKS4a"), _T("SOCKS5"), _T("HTTP"), _T("HTTP")};
		sProxy.Format(_T("%s %s:%u"), proxy.type < _countof(s_apszType) ? s_apszType[proxy.type] : _T(""), (LPCTSTR)proxy.host, (unsigned)proxy.port);
		sReport += Formatted(PS_CC_PROXY, sProxy);
	} else
		sReport += GetPegasoString(PS_CC_PROXY_NONE);
	sReport += _T("\r\n");
	if (theNetGuard.IsBlocked())
		sReport += GetPegasoString(PS_CC_HELD) + CString(_T("\r\n"));
	sReport += _T("\r\n");

	// ---- the way of each protocol
	CString sRouteName, sRouteAddress;
	const bool bRoute = BestRoute(AF_INET, sRouteName, sRouteAddress);
	const CString sSystem(bRoute ? Formatted(PS_CC_VIA_SYSTEM, sRouteName, sRouteAddress) : CString(GetPegasoString(PS_CC_NOT_USED)));
	const CString sAdapter(bBound ? Formatted(PS_CC_VIA_ADAPTER, theNetGuard.GetAdapter(), theNetGuard.GetBindAddress()) : sSystem);
	const CString sByProxy(Formatted(PS_CC_VIA_PROXY, sProxy));
	const CString sNotUsed(GetPegasoString(PS_CC_NOT_USED));
	const CString sHeld(GetPegasoString(PS_CC_STOPPED));
	const bool bHeld = theNetGuard.IsBlocked();

	auto line = [&sReport](const CString &sWhat, const CString &sHow) {
		sReport += sWhat + _T(": ") + sHow + _T("\r\n");
	};
	line(_T("eD2K (TCP)"), bHeld ? sHeld : (proxy.bUseProxy ? sByProxy : sAdapter));
	line(_T("eD2K (UDP), Kad"), bHeld ? sHeld : (CNetGuard::UdpHeldByProxy() ? sNotUsed : sAdapter));
	if (!theTorrents.IsRunning())
		line(_T("BitTorrent"), sNotUsed);
	else {
		line(_T("BitTorrent"), bHeld ? sHeld : (proxy.bUseProxy ? sByProxy : sAdapter));
		line(_T("BitTorrent DHT"), bHeld ? sHeld : (!proxy.bUseProxy ? sAdapter : (proxy.type == PROXYTYPE_SOCKS5 ? sByProxy : sNotUsed)));
	}
	line(GetPegasoString(PS_CC_WEB), bHeld ? sHeld : (PegasoBridge::Port() < 0 ? sNotUsed : (proxy.bUseProxy ? sByProxy : sAdapter)));
	// who is asked for the address behind the name of a website
	line(GetPegasoString(PS_CC_DNS), bHeld ? sHeld : (PegasoBridge::Port() < 0 ? sNotUsed : (proxy.bUseProxy ? sByProxy
		: ((bBound && theNetGuard.HasAdapterDns()) ? sAdapter : CString(GetPegasoString(PS_CC_DNS_SYSTEM))))));
	CString sRoute6Name, sRoute6Address;
	if (Pegaso6::Enabled() && !bHeld && BestRoute(AF_INET6, sRoute6Name, sRoute6Address))
		line(_T("IPv6"), Formatted(PS_CC_VIA_SYSTEM, sRoute6Name, sRoute6Address));
	else
		line(_T("IPv6"), sNotUsed);

	// ---- what it means
	if (!proxy.bUseProxy && !theNetGuard.IsActive())
		sReport += _T("\r\n") + CString(GetPegasoString(PS_CC_UNPROTECTED)) + _T("\r\n");
	else if (proxy.bUseProxy && !CNetGuard::UdpHeldByProxy())
		sReport += _T("\r\n") + CString(GetPegasoString(PS_CC_UDP_ROUND)) + _T("\r\n");
	return sReport;
}

int PegasoPrivacyState(CString &sText)
{
	const ProxySettings &proxy = thePrefs.GetProxySettings();
	EPegasoString id;
	int iState;
	if (theNetGuard.IsHeld()) {
		id = PS_UI_PRIV_STOPPED;
		iState = 2;
	} else if (theNetGuard.IsBlocked()) {
		id = PS_UI_VPN_BLOCKED;
		iState = 2;
	} else if (theNetGuard.IsActive() && theNetGuard.IsUp()) {
		id = PS_UI_VPN_OK;
		iState = 0;
	} else if (proxy.bUseProxy) {
		iState = CNetGuard::UdpHeldByProxy() ? 0 : 1;
		id = iState == 0 ? PS_UI_PRIV_PROXY : PS_UI_PRIV_PROXY_UDP;
	} else {
		// a VPN on this computer which Pegaso is not tied to is worth a word of its own
		id = (!theNetGuard.IsActive() && CNetGuard::KasperskyInstalled()) ? PS_UI_VPN_UNTIED : PS_UI_PRIV_NONE;
		iState = 1;
	}
	sText = GetPegasoString(id);
	return iState;
}

// ---------------------------------------------------------------- CPegasoConnDlg

IMPLEMENT_DYNAMIC(CPegasoConnDlg, CDialog)

BEGIN_MESSAGE_MAP(CPegasoConnDlg, CDialog)
	ON_BN_CLICKED(IDC_CC_REFRESH, OnBnClickedRefresh)
	ON_BN_CLICKED(IDC_CC_COPY, OnBnClickedCopy)
	ON_WM_TIMER()
END_MESSAGE_MAP()

CPegasoConnDlg::CPegasoConnDlg(CWnd *pParent)
	: CDialog(CPegasoConnDlg::IDD, pParent)
{
}

BOOL CPegasoConnDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	InitWindowStyles(this);
	SetWindowText(GetPegasoString(PS_CC_MENU));
	SetDlgItemText(IDC_CC_REFRESH, GetPegasoString(PS_CC_REFRESH));
	SetDlgItemText(IDC_CC_COPY, GetPegasoString(PS_CC_COPY));
	SetDlgItemText(IDCANCEL, GetPegasoString(PS_WS_CLOSE));
	OnBnClickedRefresh();
	SetTimer(1, 3000, NULL);	// a VPN which drops shows here without being asked
	GetDlgItem(IDCANCEL)->SetFocus();	// not the text: it would show up all selected
	return FALSE;
}

void CPegasoConnDlg::OnBnClickedRefresh()
{
	const CString sReport(PegasoConnectionReport());
	CString sShown;
	GetDlgItemText(IDC_CC_TEXT, sShown);
	if (sShown != sReport)
		SetDlgItemText(IDC_CC_TEXT, sReport);
}

void CPegasoConnDlg::OnTimer(UINT_PTR nIDEvent)
{
	if (nIDEvent == 1)
		OnBnClickedRefresh();
	else
		CDialog::OnTimer(nIDEvent);
}

void CPegasoConnDlg::OnBnClickedCopy()
{
	CString sText;
	GetDlgItemText(IDC_CC_TEXT, sText);
	::CopyTextToClipboard(sText);
}

// ---------------------------------------------------------------- traces

bool PegasoClearTracesOnExit()
{
	return theApp.GetProfileInt(_T("eMule"), _T("ClearTracesOnExit"), 0) != 0;
}

void PegasoSetClearTracesOnExit(bool bOn)
{
	theApp.WriteProfileInt(_T("eMule"), _T("ClearTracesOnExit"), bOn ? 1 : 0);
}

void PegasoClearTraces()
{
	CemuleDlg *pDlg = theApp.emuledlg;
	if (pDlg == NULL || pDlg->m_hWnd == NULL)
		return;
	// what was searched, and the addresses typed for the lists of servers
	if (pDlg->searchwnd != NULL && pDlg->searchwnd->m_hWnd != NULL) {
		pDlg->searchwnd->ResetHistory();
		pDlg->searchwnd->DeleteAllSearches();
	}
	if (pDlg->serverwnd != NULL && pDlg->serverwnd->m_hWnd != NULL)
		pDlg->serverwnd->ResetHistory();
	// what was downloaded: finished entries of the list, cancelled files, files no longer shared
	if (pDlg->transferwnd != NULL && pDlg->transferwnd->m_hWnd != NULL)
		pDlg->transferwnd->GetDownloadList().ClearCompleted();
	if (theApp.knownfiles != NULL)
		theApp.knownfiles->ClearHistory();
	// what was done
	pDlg->ResetLog();
	pDlg->ResetDebugLog();
	pDlg->ResetServerInfo();
	theLog.Close();
	theVerboseLog.Close();
	theErrorLog.Close();	// open, it would not let itself be deleted; it opens again by itself
	const CString sLogDir(thePrefs.GetMuleDirectory(EMULE_LOGDIR));
	CFileFind finder;
	for (BOOL bFound = finder.FindFile(sLogDir + _T("*.log")); bFound;) {
		bFound = finder.FindNextFile();
		if (!finder.IsDirectory())
			::DeleteFile(finder.GetFilePath());
	}
	finder.Close();
	if (!theApp.IsClosing()) {
		if (thePrefs.GetLog2Disk())
			theLog.Open();
		if (thePrefs.GetDebug2Disk())
			theVerboseLog.Open();
	}
}

void PegasoClearTracesAsk(CWnd *pParent)
{
	const HWND hParent = pParent->GetSafeHwnd();
	if (::MessageBox(hParent, GetPegasoString(PS_CT_ASK), GetPegasoString(PS_CT_MENU), MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
		return;
	PegasoClearTraces();
	::MessageBox(hParent, GetPegasoString(PS_CT_DONE), GetPegasoString(PS_CT_MENU), MB_OK | MB_ICONINFORMATION);
}

// ---------------------------------------------------------------- new version

namespace
{
	// The body of one answer, up to 256 KB. Goes the way of every web request of Pegaso.
	bool HttpGet(const CString &sUrl, std::string &body)
	{
		URL_COMPONENTS uc = {};
		uc.dwStructSize = sizeof uc;
		TCHAR szHost[256];
		TCHAR szPath[2048];
		uc.lpszHostName = szHost;
		uc.dwHostNameLength = _countof(szHost);
		uc.lpszUrlPath = szPath;
		uc.dwUrlPathLength = _countof(szPath);
		if (!::WinHttpCrackUrl(sUrl, 0, 0, &uc))
			return false;
		bool bOk = false;
		HINTERNET hSession = PegasoHttpSession();
		HINTERNET hConnect = NULL;
		HINTERNET hRequest = NULL;
		if (hSession != NULL) {
			::WinHttpSetTimeouts(hSession, 15000, 15000, 30000, 30000);
			hConnect = ::WinHttpConnect(hSession, szHost, uc.nPort, 0);
		}
		if (hConnect != NULL)
			hRequest = ::WinHttpOpenRequest(hConnect, L"GET", szPath, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES
				, uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
		if (hRequest != NULL
			&& ::WinHttpSendRequest(hRequest, L"Accept: application/vnd.github+json\r\n", (DWORD)-1, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)
			&& ::WinHttpReceiveResponse(hRequest, NULL))
		{
			DWORD dwStatus = 0;
			DWORD dwSize = sizeof dwStatus;
			::WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &dwStatus, &dwSize, WINHTTP_NO_HEADER_INDEX);
			char buffer[8192];
			DWORD dwRead = 0;
			while (dwStatus == 200 && body.size() < 256 * 1024 && ::WinHttpReadData(hRequest, buffer, sizeof buffer, &dwRead) && dwRead > 0)
				body.append(buffer, dwRead);
			bOk = dwStatus == 200;
		}
		if (hRequest != NULL)
			::WinHttpCloseHandle(hRequest);
		if (hConnect != NULL)
			::WinHttpCloseHandle(hConnect);
		if (hSession != NULL)
			::WinHttpCloseHandle(hSession);
		return bOk;
	}

	// ------------------------------------------------- what the project offers

	// A release of the project: the version it carries and the installer which goes with it.
	struct SNewVersion
	{
		int			ver[3] = {};
		CString		tag;		// the name the release goes by
		CString		url;		// the installer, at github.com
		CString		name;		// Pegaso-<version>-setup.exe
		CString		sha256;		// the fingerprint from the release notes; empty when it gives none
		ULONGLONG	size = 0;	// what the project says the installer weighs
		CString		file;		// where it was put once downloaded
	};

	enum EUpdateStage
	{
		UP_IDLE,	// nothing going on
		UP_WORKING,	// a thread is asking or downloading
		UP_NONE,	// this version is the last one
		UP_FOUND,	// there is a newer one
		UP_READY,	// its installer is downloaded and checked
		UP_FAILED	// it could not be done; sUpdateError says why
	};

	CCriticalSection csUpdate;
	SNewVersion newVersion;		// csUpdate
	CString sUpdateError;		// csUpdate
	EUpdateStage eUpdateStage = UP_IDLE;	// csUpdate
	bool bUpdateByHand;			// csUpdate: the user asked, so the answer is shown even when there is none

	// Hands the matter to the main thread: it owns the windows and the decisions.
	void TellTheWindow()
	{
		if (theApp.emuledlg != NULL && theApp.emuledlg->m_hWnd != NULL && !theApp.IsClosing())
			::PostMessage(theApp.emuledlg->m_hWnd, WM_COMMAND, MP_PEGASO_UPDATE_DONE, 0);
	}

	void SetStage(EUpdateStage eStage, const CString &sError = CString())
	{
		CSingleLock lock(&csUpdate, TRUE);
		eUpdateStage = eStage;
		sUpdateError = sError;
	}

	// The value of the first "key" from uFrom on, text or number, without the quotes. Enough
	// for the flat answer of the releases API; a value with escapes in it is not asked for.
	CStringA JsonText(const std::string &s, const char *pszKey, size_t uFrom = 0, size_t uTo = std::string::npos)
	{
		const std::string sKey(std::string("\"") + pszKey + "\"");
		const size_t uPos = s.find(sKey, uFrom);
		if (uPos == std::string::npos || (uTo != std::string::npos && uPos >= uTo))
			return CStringA();
		size_t i = s.find(':', uPos + sKey.size());
		if (i == std::string::npos)
			return CStringA();
		for (++i; i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'); )
			++i;
		if (i >= s.size())
			return CStringA();
		if (s[i] == '"') {
			const size_t uEnd = s.find('"', i + 1);
			if (uEnd == std::string::npos || uEnd - i > 2048)
				return CStringA();
			return CStringA(s.substr(i + 1, uEnd - i - 1).c_str());
		}
		size_t uEnd = i;
		while (uEnd < s.size() && s[uEnd] >= '0' && s[uEnd] <= '9')
			++uEnd;
		return CStringA(s.substr(i, uEnd - i).c_str());
	}

	// "v0.9.1" and "0.9.1" alike; what follows the numbers is not read.
	bool VersionOf(const CStringA &sTag, int (&ver)[3])
	{
		ver[0] = ver[1] = ver[2] = 0;
		int iPart = 0;
		bool bDigits = false;
		for (int i = 0; i < sTag.GetLength(); ++i) {
			const char c = sTag[i];
			if (c >= '0' && c <= '9') {
				ver[iPart] = ver[iPart] * 10 + (c - '0');
				bDigits = true;
			} else if (c == '.' && bDigits && iPart < 2)
				++iPart;
			else if (bDigits)
				break;
		}
		return bDigits;
	}

	// > 0: the release is newer than this program
	int NewerThanOurs(const int (&ver)[3])
	{
		const int aiOurs[3] = {PEGASO_VERSION_MJR, PEGASO_VERSION_MIN, PEGASO_VERSION_UPD};
		for (int i = 0; i < 3; ++i)
			if (ver[i] != aiOurs[i])
				return ver[i] - aiOurs[i];
		return 0;
	}

	// The installer of the release, among everything else it may carry. Only a file of this
	// project, named as its installer is named: nothing else is downloaded, let alone run.
	bool InstallerOf(const std::string &body, SNewVersion &nv)
	{
		const CStringA sWanted(CStringA(CT2CA(PEGASO_URL)) + "/releases/download/");
		for (size_t uPos = body.find("\"browser_download_url\""); uPos != std::string::npos; uPos = body.find("\"browser_download_url\"", uPos + 1)) {
			const CStringA sUrl(JsonText(body, "browser_download_url", uPos));
			if (sUrl.GetLength() < sWanted.GetLength() + 8 || _strnicmp(sUrl, sWanted, sWanted.GetLength()) != 0)
				continue;
			const int iSlash = sUrl.ReverseFind('/');
			const CStringA sName(sUrl.Mid(iSlash + 1));
			if (sName.GetLength() < 12 || _stricmp(sName.Right(10), "-setup.exe") != 0 || _strnicmp(sName, "Pegaso-", 7) != 0)
				continue;
			const size_t uOpen = body.rfind('{', uPos);
			const size_t uClose = body.find('}', uPos);
			nv.url = CString(sUrl);
			nv.name = CString(sName);
			nv.size = (ULONGLONG)_atoi64(JsonText(body, "size", (uOpen == std::string::npos) ? 0 : uOpen, uClose));
			return true;
		}
		return false;
	}

	// The fingerprint of the installer, if the release notes publish one next to its name: 64
	// hexadecimal characters. Without it the download is still a file of this project fetched
	// over HTTPS, of the size the project gives; with it, that it is the very same file.
	CString FingerprintOf(const std::string &body, const CStringA &sName)
	{
		const size_t uNotes = body.find("\"body\"");
		if (uNotes == std::string::npos || sName.IsEmpty())
			return CString();
		for (size_t uPos = body.find((LPCSTR)sName, uNotes); uPos != std::string::npos; uPos = body.find((LPCSTR)sName, uPos + 1)) {
			const size_t uFrom = (uPos > 200) ? uPos - 200 : 0;
			const std::string around(body.substr(uFrom, 400 + (size_t)sName.GetLength()));
			for (size_t i = 0; i + 64 <= around.size(); ++i) {
				size_t j = 0;
				while (j < 64 && isxdigit((unsigned char)around[i + j]) != 0)
					++j;
				if (j < 64)
					continue;
				if (i > 0 && isxdigit((unsigned char)around[i - 1]) != 0)
					continue;
				if (i + 64 < around.size() && isxdigit((unsigned char)around[i + 64]) != 0)
					continue;
				return CString(around.substr(i, 64).c_str());
			}
		}
		return CString();
	}

	CString Sha256Of(const std::vector<BYTE> &data)
	{
		CryptoPP::SHA256 hash;
		CryptoPP::byte digest[CryptoPP::SHA256::DIGESTSIZE];
		hash.CalculateDigest(digest, data.empty() ? NULL : (const CryptoPP::byte*)data.data(), data.size());
		CString s;
		for (int i = 0; i < (int)sizeof digest; ++i)
			s.AppendFormat(_T("%02x"), digest[i]);
		return s;
	}

	// Where the program itself lives: a copy which carries its own settings beside it is not
	// one the installer put there, and updating it would leave two programs behind.
	bool PutByItsInstaller()
	{
		if (::GetFileAttributes(thePrefs.GetMuleDirectory(EMULE_EXECUTABLEDIR) + _T("config")) != INVALID_FILE_ATTRIBUTES)
			return false;
		static const HKEY aRoots[] = {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE};
		for (const HKEY hRoot : aRoots) {
			HKEY hKey;
			if (::RegOpenKeyEx(hRoot, _T("Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\") PEGASO_SETUP_KEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
				::RegCloseKey(hKey);
				return true;
			}
		}
		return false;
	}

	bool CanWriteIn(const CString &sFolder)
	{
		const HANDLE hProbe = ::CreateFile(sFolder + _T("pegaso-update.tmp"), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS
			, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
		if (hProbe == INVALID_HANDLE_VALUE)
			return false;
		::CloseHandle(hProbe);
		return true;
	}

	void CheckThread(CString sUrl)
	{
		SNewVersion nv;
		std::string body;
		if (!HttpGet(sUrl, body)) {
			SetStage(UP_FAILED, _T("the project could not be asked"));
		} else {
			const CStringA sTag(JsonText(body, "tag_name"));
			if (sTag.IsEmpty() || !VersionOf(sTag, nv.ver))
				SetStage(UP_FAILED, _T("the answer of the project says no version"));
			else if (NewerThanOurs(nv.ver) <= 0)
				SetStage(UP_NONE);
			else {
				nv.tag = CString(sTag);
				if (!InstallerOf(body, nv))
					nv.url.Empty();		// a release without an installer: only to be told about
				else
					nv.sha256 = FingerprintOf(body, CStringA(CT2CA(nv.name)));
				CSingleLock lock(&csUpdate, TRUE);
				newVersion = nv;
				sUpdateError.Empty();
				eUpdateStage = UP_FOUND;
			}
		}
		TellTheWindow();
	}

	void FetchThread()
	{
		SNewVersion nv;
		{
			CSingleLock lock(&csUpdate, TRUE);
			nv = newVersion;
		}
		std::vector<BYTE> data;
		CString sError;
		if (!PegasoHttpGet(nv.url, data, sError, 192u * 1024 * 1024)) {
			SetStage(UP_FAILED, sError);
			TellTheWindow();
			return;
		}
		if (nv.size > 0 && (ULONGLONG)data.size() != nv.size)
			sError.Format(_T("the file weighs %s, and the project says %s")
				, (LPCTSTR)CastItoXBytes((uint64)data.size()), (LPCTSTR)CastItoXBytes((uint64)nv.size));
		else if (data.size() < 1024u * 1024u || data[0] != 'M' || data[1] != 'Z')
			sError = _T("what came is not a program for Windows");
		else if (!nv.sha256.IsEmpty() && Sha256Of(data).CompareNoCase(nv.sha256) != 0)
			sError = _T("the file is not the one the project published (its fingerprint is another)");
		if (!sError.IsEmpty()) {
			SetStage(UP_FAILED, sError);
			TellTheWindow();
			return;
		}
		const CString sDir(thePrefs.GetMuleDirectory(EMULE_CONFIGDIR) + _T("update\\"));
		::SHCreateDirectoryEx(NULL, sDir, NULL);
		{	// what was downloaded for an earlier try is of no use any more
			CFileFind ff;
			for (BOOL bMore = ff.FindFile(sDir + _T("*.exe")); bMore; ) {
				bMore = ff.FindNextFile();
				if (!ff.IsDirectory())
					::DeleteFile(ff.GetFilePath());
			}
			ff.Close();
		}
		const CString sPath(sDir + nv.name);
		const HANDLE hFile = ::CreateFile(sPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
		DWORD dwWritten = 0;
		if (hFile == INVALID_HANDLE_VALUE || !::WriteFile(hFile, data.data(), (DWORD)data.size(), &dwWritten, NULL) || dwWritten != data.size())
			sError = _T("it could not be written to the disk");
		if (hFile != INVALID_HANDLE_VALUE)
			::CloseHandle(hFile);
		if (!sError.IsEmpty()) {
			::DeleteFile(sPath);
			SetStage(UP_FAILED, sError);
		} else {
			CSingleLock lock(&csUpdate, TRUE);
			newVersion.file = sPath;
			sUpdateError.Empty();
			eUpdateStage = UP_READY;
		}
		TellTheWindow();
	}

	void StartThread(void (*pFn)(), EUpdateStage eWas)
	{
		{
			CSingleLock lock(&csUpdate, TRUE);
			if (eUpdateStage != eWas)
				return;
			eUpdateStage = UP_WORKING;
		}
		try {
			std::thread(pFn).detach();
		} catch (...) {
			SetStage(UP_FAILED, _T("no thread could be started"));
		}
	}
}

// Asks the releases of the project, on a thread of its own. The answer comes back to the main
// thread through MP_PEGASO_UPDATE_DONE, which calls PegasoUpdateStep().
static void StartCheck(bool bByHand)
{
	{
		CSingleLock lock(&csUpdate, TRUE);
		if (eUpdateStage == UP_WORKING)
			return;				// already at it
		if (eUpdateStage == UP_FOUND || eUpdateStage == UP_READY) {
			bUpdateByHand = bByHand;
			lock.Unlock();
			TellTheWindow();	// found before: it is still waiting to be dealt with
			return;
		}
		bUpdateByHand = bByHand;
		eUpdateStage = UP_WORKING;
	}
	const CString sUrl(theApp.GetProfileString(_T("eMule"), _T("UpdateCheckUrl"), UPDATE_URL));
	try {
		std::thread(CheckThread, sUrl).detach();
	} catch (...) {
		SetStage(UP_FAILED, _T("no thread could be started"));
	}
}

void PegasoUpdateCheck()
{
	if (theNetGuard.IsBlocked())
		return;		// asked again at the next start
	if (thePrefs.GetLastVC() != 0) {
		struct tm tmTemp;
		const time_t tNow = safe_mktime(CTime::GetCurrentTime().GetLocalTm(&tmTemp));
		if (difftime(tNow, thePrefs.GetLastVC()) / DAY2S(1) < thePrefs.GetUpdateDays())
			return;
	}
	thePrefs.UpdateLastVC();
	StartCheck(false);
}

void PegasoUpdateCheckNow(CWnd *pParent)
{
	if (theNetGuard.IsBlocked()) {
		::MessageBox(pParent->GetSafeHwnd(), GetPegasoString(PS_WS_BLOCKED), PEGASO_NAME, MB_OK | MB_ICONEXCLAMATION);
		return;
	}
	thePrefs.UpdateLastVC();
	AddLogLine(true, _T("%s"), GetPegasoString(PS_UP_ASKING));
	StartCheck(true);
}

void PegasoUpdateStep(CWnd *pParent)
{
	SNewVersion nv;
	CString sError;
	EUpdateStage eStage;
	bool bByHand;
	{
		CSingleLock lock(&csUpdate, TRUE);
		eStage = eUpdateStage;
		nv = newVersion;
		sError = sUpdateError;
		bByHand = bUpdateByHand;
		if (eStage == UP_NONE || eStage == UP_FAILED)
			eUpdateStage = UP_IDLE;		// asked again whenever the user wants
	}
	const HWND hParent = pParent->GetSafeHwnd();
	CString sText;
	switch (eStage) {
	case UP_NONE:
		sText.Format(GetPegasoString(PS_UP_NONE), PEGASO_VERSION_NAME);
		AddLogLine(false, _T("%s"), (LPCTSTR)sText);
		if (bByHand)
			::MessageBox(hParent, sText, PEGASO_NAME, MB_OK | MB_ICONINFORMATION);
		break;
	case UP_FAILED:
		sText.Format(GetPegasoString(PS_UP_FAILED), (LPCTSTR)sError);
		LogWarning(LOG_STATUSBAR, _T("%s"), (LPCTSTR)sText);	// and into the error log
		if (bByHand)
			::MessageBox(hParent, sText, PEGASO_NAME, MB_OK | MB_ICONEXCLAMATION);
		break;
	case UP_FOUND:
		{
			Log(LOG_SUCCESS | LOG_STATUSBAR, _T("A new version of Pegaso is available: %s (this one is %s) - %s/releases")
				, (LPCTSTR)nv.tag, PEGASO_VERSION_NAME, PEGASO_URL);
			// Nothing is downloaded, and nothing is run, without being asked first.
			if (nv.url.IsEmpty() || !PutByItsInstaller()) {
				SetStage(UP_IDLE);
				::MessageBox(hParent, GetPegasoString(PS_UP_BYHAND), PEGASO_NAME, MB_OK | MB_ICONINFORMATION);
				if (bByHand)	// a check nobody asked for does not take over the browser
					BrowserOpen(CString(PEGASO_URL) + _T("/releases"), thePrefs.GetMuleDirectory(EMULE_EXECUTABLEDIR));
				break;
			}
			sText.Format(GetPegasoString(PS_UP_FOUND), (LPCTSTR)nv.tag, PEGASO_VERSION_NAME);
			if (::MessageBox(hParent, sText, PEGASO_NAME, MB_YESNO | MB_ICONQUESTION) != IDYES) {
				SetStage(UP_IDLE);
				break;
			}
			CString sSaying;
			sSaying.Format(GetPegasoString(PS_UP_GETTING), (LPCTSTR)nv.tag);
			AddLogLine(true, _T("%s"), (LPCTSTR)sSaying);
			StartThread(FetchThread, UP_FOUND);
		}
		break;
	case UP_READY:
		{
			// The file is marked as what it is - something which came from the Internet - and
			// shown to the antivirus of this computer before it is run.
			PegasoMarkFromInternet(nv.file, nv.url);
			CString sProgramDir(thePrefs.GetMuleDirectory(EMULE_EXECUTABLEDIR));
			if (!sProgramDir.IsEmpty() && sProgramDir[sProgramDir.GetLength() - 1] == _T('\\'))
				sProgramDir.Truncate(sProgramDir.GetLength() - 1);
			// Installed for every user of the computer, Pegaso sits in a folder it cannot
			// write to, and its installer refuses to put a copy of its own beside that one:
			// it has to be run with administrator rights, which Windows asks the user for.
			// Without this the installer came up, said no and left Pegaso closed for nothing.
			const bool bNeedsRights = !CanWriteIn(sProgramDir + _T("\\"));
			CString sArgs;
			// It is installed where this copy is, over it, keeping settings and downloads.
			// Pegaso is started again by the installer itself (see tools/installer/pegaso.iss),
			// which does it as the user, not with the rights it was given.
			sArgs.Format(_T("/SILENT /SUPPRESSMSGBOXES /NOCANCEL /CLOSEAPPLICATIONS /DIR=\"%s\"")
				, (LPCTSTR)sProgramDir);
			sText.Format(GetPegasoString(bNeedsRights ? PS_UP_READY_ADMIN : PS_UP_READY), (LPCTSTR)nv.tag);
			::MessageBox(hParent, sText, PEGASO_NAME, MB_OK | MB_ICONINFORMATION);
			SHELLEXECUTEINFO sei = {};
			sei.cbSize = sizeof sei;
			sei.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
			sei.hwnd = hParent;
			sei.lpVerb = bNeedsRights ? _T("runas") : NULL;	// "runas": Windows asks before anything is run
			sei.lpFile = nv.file;
			sei.lpParameters = sArgs;
			sei.nShow = SW_SHOWNORMAL;
			if (!::ShellExecuteEx(&sei)) {
				// The user said no to Windows, or there is nobody to say yes: what was
				// downloaded stays on the disk and Pegaso goes on as it was.
				const DWORD dwError = ::GetLastError();
				if (dwError == ERROR_CANCELLED) {
					SetStage(UP_READY);		// still there to be installed whenever they want
					AddLogLine(true, _T("%s"), GetPegasoString(PS_UP_NORIGHTS));
					::MessageBox(hParent, GetPegasoString(PS_UP_NORIGHTS), PEGASO_NAME, MB_OK | MB_ICONEXCLAMATION);
				} else {
					SetStage(UP_FAILED, _T("the installer could not be started"));
					TellTheWindow();
				}
				break;
			}
			SetStage(UP_IDLE);
			if (theApp.emuledlg != NULL && theApp.emuledlg->m_hWnd != NULL)
				theApp.emuledlg->PostMessage(WM_CLOSE);		// out of the way, so that it can be replaced
		}
		break;
	default:
		break;	// nothing to deal with
	}
}
