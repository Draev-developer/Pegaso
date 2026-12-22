//this file is part of Pegaso, a fork of eMule
//
//This program is free software; you can redistribute it and/or
//modify it under the terms of the GNU General Public License
//as published by the Free Software Foundation; either
//version 2 of the License, or (at your option) any later version.
//
//This program is distributed in the hope that it will be useful,
//but WITHOUT ANY WARRANTY; without even the implied warranty of
//MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//GNU General Public License for more details.
//
//You should have received a copy of the GNU General Public License
//along with this program; if not, write to the Free Software
//Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
#include "stdafx.h"
#include "emule.h"
#include "PegasoLink.h"
#include "PegasoStrings.h"
#include "ED2KLink.h"
#include "DownloadQueue.h"
#include "TorrentQueue.h"
#include "WebDownload.h"
#include "Preferences.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif


namespace
{
	const INT_PTR MAX_LINKS = 500;	// a window for links, not a catalogue
	const int MAX_TEXT = 64 * 1024;	// more than this is not a list of links somebody copied
	const size_t MAX_TORRENT = 16u * 1024 * 1024;

	bool IsHex(const CString &s, int nLen)
	{
		if (s.GetLength() != nLen)
			return false;
		for (int i = 0; i < nLen; ++i) {
			const TCHAR c = s[i];
			if (!((c >= _T('0') && c <= _T('9')) || (c >= _T('a') && c <= _T('f')) || (c >= _T('A') && c <= _T('F'))))
				return false;
		}
		return true;
	}

	bool IsBase32(const CString &s, int nLen)
	{
		if (s.GetLength() != nLen)
			return false;
		for (int i = 0; i < nLen; ++i) {
			const TCHAR c = s[i];
			if (!((c >= _T('a') && c <= _T('z')) || (c >= _T('A') && c <= _T('Z')) || (c >= _T('2') && c <= _T('7'))))
				return false;
		}
		return true;
	}

	// a size in bytes: all digits, and not zero
	bool IsSize(const CString &s)
	{
		if (s.IsEmpty() || s.GetLength() > 20)
			return false;
		bool bNotZero = false;
		for (int i = 0; i < s.GetLength(); ++i) {
			if (s[i] < _T('0') || s[i] > _T('9'))
				return false;
			bNotZero |= (s[i] != _T('0'));
		}
		return bNotZero;
	}

	void SplitBy(const CString &s, TCHAR cSep, CStringArray &a)
	{
		for (int iPos = 0;;) {
			const int iNext = s.Find(cSep, iPos);
			if (iNext < 0) {
				a.Add(s.Mid(iPos));
				break;
			}
			a.Add(s.Mid(iPos, iNext - iPos));
			iPos = iNext + 1;
		}
	}

	// ed2k://|file|name|size|hash|/ and the other kinds of ed2k link
	EPegasoLinkKind ClassifyEd2k(const CString &s, CString &sWhy)
	{
		CStringArray a;
		SplitBy(s, _T('|'), a);	// a[0] is "ed2k://"
		const CString sKind(a.GetCount() > 1 ? a[1] : CString());
		if (sKind.CompareNoCase(_T("file")) == 0) {
			if (a.GetCount() < 5 || a[2].IsEmpty()) {
				sWhy = GetPegasoString(PS_LK_FORM);
				return PLK_BROKEN;
			}
			bool bEnd = false;
			for (INT_PTR i = a.GetUpperBound(); i >= 5 && !bEnd; --i)
				bEnd = (a[i] == _T("/"));
			if (!bEnd)
				sWhy = GetPegasoString(PS_LK_CUT);	// the usual damage of a link copied by hand
			else if (!IsSize(a[3]))
				sWhy = GetPegasoString(PS_LK_SIZE);
			else if (!IsHex(a[4], 32))
				sWhy = GetPegasoString(PS_LK_HASH);
			else
				return PLK_ED2K_FILE;
			return PLK_BROKEN;
		}
		if (sKind.CompareNoCase(_T("server")) == 0) {
			sWhy = GetPegasoString(PS_LK_SERVER);
			return PLK_ED2K_SERVER;
		}
		if (sKind.CompareNoCase(_T("serverlist")) == 0) {
			sWhy = GetPegasoString(PS_LK_SERVERLIST);
			return PLK_ED2K_SERVERLIST;
		}
		if (sKind.CompareNoCase(_T("nodeslist")) == 0) {
			sWhy = GetPegasoString(PS_LK_NODES);
			return PLK_ED2K_NODESLIST;
		}
		if (sKind.CompareNoCase(_T("search")) == 0) {
			sWhy = GetPegasoString(PS_LK_SEARCH);
			return PLK_ED2K_SEARCH;
		}
		sWhy = GetPegasoString(sKind.IsEmpty() ? PS_LK_FORM : PS_LK_KIND);
		return PLK_BROKEN;
	}

	// magnet:?xt=urn:btih:... (a torrent) or magnet:?xt=urn:ed2k:...&xl=...&dn=... (ed2k)
	EPegasoLinkKind ClassifyMagnet(const CString &s, CString &sWhy)
	{
		const int iQuery = s.Find(_T('?'));
		if (iQuery < 0) {
			sWhy = GetPegasoString(PS_LK_MAGNET_FORM);
			return PLK_BROKEN;
		}
		CString sTorrent, sEd2k, sSize, sName;
		bool bMultiHash = false;	// urn:btmh:, the second version of BitTorrent
		CStringArray aParams;
		SplitBy(s.Mid(iQuery + 1), _T('&'), aParams);
		for (INT_PTR i = 0; i < aParams.GetCount(); ++i) {
			const int iEqual = aParams[i].Find(_T('='));
			if (iEqual <= 0)
				continue;
			CString sParam(aParams[i].Left(iEqual));
			sParam.MakeLower();
			const CString sValue(aParams[i].Mid(iEqual + 1));
			// a magnet link may carry several topics, written xt, xt.1, xt.2 ...
			if (sParam == _T("xt") || sParam.Left(3) == _T("xt.")) {
				if (_tcsnicmp(sValue, _T("urn:btih:"), 9) == 0)
					sTorrent = sValue.Mid(9);
				else if (_tcsnicmp(sValue, _T("urn:btmh:"), 9) == 0)
					bMultiHash = true;
				else if (_tcsnicmp(sValue, _T("urn:ed2k:"), 9) == 0)
					sEd2k = sValue.Mid(9);
				else if (_tcsnicmp(sValue, _T("urn:ed2khash:"), 13) == 0)
					sEd2k = sValue.Mid(13);
			} else if (sParam == _T("xl"))
				sSize = sValue;
			else if (sParam == _T("dn"))
				sName = sValue;
		}
		if (!sTorrent.IsEmpty()) {
			if (!IsHex(sTorrent, 40) && !IsBase32(sTorrent, 32)) {
				sWhy = GetPegasoString(PS_LK_MAGNET_BTIH);
				return PLK_BROKEN;
			}
			return PLK_MAGNET_TORRENT;
		}
		if (bMultiHash)
			return PLK_MAGNET_TORRENT;	// the engine says whether it can take it
		if (!sEd2k.IsEmpty()) {
			if (!IsHex(sEd2k, 32))
				sWhy = GetPegasoString(PS_LK_HASH);
			else if (sName.IsEmpty())
				sWhy = GetPegasoString(PS_LK_MAGNET_NONAME);
			else if (!IsSize(sSize))
				sWhy = GetPegasoString(PS_LK_MAGNET_NOSIZE);
			else
				return PLK_MAGNET_ED2K;
			return PLK_BROKEN;
		}
		sWhy = GetPegasoString(PS_LK_MAGNET_NOHASH);
		return PLK_BROKEN;
	}

	// A .torrent file behind a web address: fetched and handed to the engine, the way the
	// web search does with its results.
	bool FetchTorrent(const CString &sUrl, CString &sWhy)
	{
		CWaitCursor wait;
		std::vector<BYTE> data;
		CString sError;
		if (!PegasoHttpGet(sUrl, data, sError, MAX_TORRENT)) {
			sWhy.Format(GetPegasoString(PS_LK_TORRENT_FETCH), (LPCTSTR)sError);
			return false;
		}
		if (data.empty() || data[0] != 'd') {	// a torrent file is a bencoded dictionary
			sWhy = GetPegasoString(PS_LK_TORRENT_BAD);
			return false;
		}
		const CString sDir(thePrefs.GetMuleDirectory(EMULE_CONFIGDIR) + _T("torrents\\"));
		::CreateDirectory(sDir, NULL);
		static UINT s_uCount;
		CString sPath;
		sPath.Format(_T("%spasted-%u.torrent"), (LPCTSTR)sDir, ++s_uCount % 16);
		FILE *f = _tfsopen(sPath, _T("wb"), _SH_DENYWR);
		bool bOk = (f != NULL);
		if (bOk) {
			bOk = (fwrite(data.data(), 1, data.size(), f) == data.size());
			fclose(f);
		}
		if (!bOk || !theTorrents.AddLink(sPath)) {
			sWhy = GetPegasoString(PS_LK_TORRENT_BAD);
			return false;
		}
		return true;
	}
}

bool PegasoLinkIsDownload(EPegasoLinkKind kind)
{
	switch (kind) {
	case PLK_ED2K_FILE:
	case PLK_MAGNET_ED2K:
	case PLK_MAGNET_TORRENT:
	case PLK_TORRENT_FILE:
	case PLK_TORRENT_URL:
	case PLK_WEB_FILE:
	case PLK_WEB_PAGE:
		return true;
	default:
		return false;
	}
}

bool PegasoLinkIsIntended(EPegasoLinkKind kind)
{
	return (PegasoLinkIsDownload(kind) && kind != PLK_WEB_PAGE) || kind == PLK_BROKEN;
}

bool PegasoIsTorrentAddress(const CString &sUrl)
{
	CString s(sUrl);
	const int iFragment = s.Find(_T('#'));
	if (iFragment >= 0)
		s.Truncate(iFragment);
	if (s.Right(8).CompareNoCase(_T(".torrent")) == 0)
		return true;
	// ".../download.php?file=name.torrent" is one as well
	const int iQuery = s.Find(_T('?'));
	return iQuery >= 0 && s.Left(iQuery).Right(8).CompareNoCase(_T(".torrent")) == 0;
}

CString PegasoTidyLink(const CString &sText)
{
	static const struct { TCHAR chOpen, chClose; } aPairs[] = {
		{_T('<'), _T('>')}, {_T('"'), _T('"')}, {_T('\''), _T('\'')}, {_T('('), _T(')')},
		{_T('['), _T(']')}, {_T('{'), _T('}')}, {_T('\xAB'), _T('\xBB')}
	};
	CString s(sText);
	s.Trim();
	// a link between brackets or quotation marks, as it is written in a chat or a forum
	for (bool bCut = true; bCut && s.GetLength() > 1;) {
		bCut = false;
		for (const auto &pair : aPairs)
			if (s[0] == pair.chOpen && s[s.GetLength() - 1] == pair.chClose) {
				s = s.Mid(1, s.GetLength() - 2).Trim();
				bCut = true;
				break;
			}
	}
	while (!s.IsEmpty() && _tcschr(_T("<\"'([{"), s[0]) != NULL)
		s = s.Mid(1);	// the other end was left behind
	// punctuation at the end of a sentence, but never the "/" an ed2k link ends with
	while (!s.IsEmpty() && _tcschr(_T(".,;:!?)]}>\"'"), s[s.GetLength() - 1]) != NULL)
		s.Truncate(s.GetLength() - 1);
	s.Trim();
	if (_tcsnicmp(s, _T("ed2k://"), 7) == 0)
		s.Replace(_T(" "), _T("%20"));	// a name written with blanks, by hand or by a page
	return s;
}

EPegasoLinkKind PegasoClassifyLink(const CString &sText, CString &sWhy)
{
	sWhy.Empty();
	const CString s(PegasoTidyLink(sText));
	if (s.IsEmpty()) {
		sWhy = GetPegasoString(PS_LK_NOTLINK);
		return PLK_NOTLINK;
	}
	if (_tcsnicmp(s, _T("ed2k://"), 7) == 0)
		return ClassifyEd2k(s, sWhy);
	if (_tcsnicmp(s, _T("magnet:"), 7) == 0)
		return ClassifyMagnet(s, sWhy);
	if (CWebDownloadQueue::IsWebUrl(s)) {
		if (PegasoIsTorrentAddress(s))
			return PLK_TORRENT_URL;
		return CWebDownloadQueue::LooksLikeFileUrl(s) ? PLK_WEB_FILE : PLK_WEB_PAGE;
	}
	if (CTorrentQueue::IsTorrentLink(s))	// a .torrent on this computer
		return PLK_TORRENT_FILE;
	sWhy = GetPegasoString(PS_LK_NOTLINK);
	return PLK_NOTLINK;
}

void PegasoFindLinks(const CString &sText, CStringArray &aLinks, bool bIntendedOnly)
{
	static LPCTSTR const apszHead[] = { _T("ed2k://"), _T("magnet:"), _T("http://"), _T("https://") };
	if (sText.GetLength() > MAX_TEXT)
		return;
	CString sLower(sText);
	sLower.MakeLower();
	const int nLen = sText.GetLength();
	for (int i = 0; i < nLen && aLinks.GetCount() < MAX_LINKS;) {
		int iStart = -1;
		for (LPCTSTR pszHead : apszHead) {
			const int iFound = sLower.Find(pszHead, i);
			if (iFound >= 0 && (iStart < 0 || iFound < iStart))
				iStart = iFound;
		}
		if (iStart < 0)
			break;
		int iLine = iStart;	// a link does not go on past the end of its line
		while (iLine < nLen && sText[iLine] != _T('\r') && sText[iLine] != _T('\n'))
			++iLine;
		int iEnd;
		if (_tcsnicmp((LPCTSTR)sText + iStart, _T("ed2k://"), 7) == 0) {
			// the name of the file may hold blanks, so the link ends at its own "|/" and not
			// at the first blank; without it the whole line is taken, and the user is told
			// that the link is cut
			const int iTail = sLower.Find(_T("|/"), iStart);
			iEnd = (iTail >= 0 && iTail + 2 <= iLine) ? iTail + 2 : iLine;
		} else
			for (iEnd = iStart; iEnd < iLine && _tcschr(_T(" \t\"<>"), sText[iEnd]) == NULL;)
				++iEnd;
		const CString sLink(PegasoTidyLink(sText.Mid(iStart, iEnd - iStart)));
		i = (iEnd > iStart) ? iEnd : iStart + 1;
		if (sLink.IsEmpty())
			continue;
		CString sWhy;
		const EPegasoLinkKind kind = PegasoClassifyLink(sLink, sWhy);
		if (bIntendedOnly ? !PegasoLinkIsIntended(kind) : kind == PLK_NOTLINK)
			continue;
		bool bKnown = false;
		for (INT_PTR j = aLinks.GetCount(); --j >= 0 && !bKnown;)
			bKnown = (aLinks[j].CompareNoCase(sLink) == 0);
		if (!bKnown)
			aLinks.Add(sLink);
	}
}

void PegasoLinksOfLine(const CString &sLine, CStringArray &aLinks)
{
	PegasoFindLinks(sLine, aLinks, false);
	if (aLinks.IsEmpty()) {
		// the path of a .torrent on this computer, or something which is not a link at all
		// and about which the user is owed a word
		const CString sTidy(PegasoTidyLink(sLine));
		if (!sTidy.IsEmpty())
			aLinks.Add(sTidy);
	}
}

bool PegasoAddLink(const CString &sText, int cat, CString &sWhy)
{
	const CString sLink(PegasoTidyLink(sText));
	const EPegasoLinkKind kind = PegasoClassifyLink(sLink, sWhy);
	if (!PegasoLinkIsDownload(kind))
		return false;	// 'sWhy' already says what the text is
	switch (kind) {
	case PLK_MAGNET_TORRENT:
	case PLK_TORRENT_FILE:
		if (theTorrents.AddLink(sLink, kind == PLK_TORRENT_FILE))
			return true;
		sWhy = GetPegasoString(PS_LK_MAGNET_BTIH);
		return false;
	case PLK_TORRENT_URL:
		return FetchTorrent(sLink, sWhy);
	case PLK_WEB_FILE:
	case PLK_WEB_PAGE:
		theWebDownloads.AddUrl(sLink, cat);
		return true;
	default:
		break;
	}
	// an ed2k link of a file, or a magnet link with an ed2k identifier
	CED2KLink *pLink;
	try {
		pLink = CED2KLink::CreateLinkFromUrl(sLink);
	} catch (const CString &sError) {
		sWhy = sError;
		return false;
	}
	if (pLink == NULL) {
		sWhy = GetPegasoString(PS_LK_NOTLINK);
		return false;
	}
	bool bAdded = false;
	if (pLink->GetKind() != CED2KLink::kFile)
		sWhy = GetPegasoString(PS_LK_NOTLINK);
	else if (theApp.downloadqueue->GetFileByID(pLink->GetFileLink()->GetHashKey()) != NULL)
		sWhy = GetPegasoString(PS_LK_DUP);
	else {
		theApp.downloadqueue->AddFileLinkToDownload(*pLink->GetFileLink(), cat);
		bAdded = true;
	}
	delete pLink;
	return bAdded;
}
