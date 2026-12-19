//this file is part of eMule
//Copyright (C)2002-2026 Merkur ( strEmail.Format("%s@%s", "devteam", "emule-project.net") / https://www.emule-project.net )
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
#include "DirectDownloadDlg.h"
#include "WebDownload.h"
#include "TorrentQueue.h"
#include "ED2KLink.h"
#include "DownloadQueue.h"
#include "Preferences.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif


#include "PegasoStrings.h"
#include "PegasoLink.h"

#define	PREF_INI_SECTION	_T("DirectDownloadDlg")

IMPLEMENT_DYNAMIC(CDirectDownloadDlg, CDialog)

BEGIN_MESSAGE_MAP(CDirectDownloadDlg, CResizableDialog)
	ON_EN_KILLFOCUS(IDC_ELINK, OnEnKillfocusElink)
	ON_EN_UPDATE(IDC_ELINK, OnEnUpdateElink)
END_MESSAGE_MAP()

CDirectDownloadDlg::CDirectDownloadDlg(CWnd *pParent /*=NULL*/)
	: CResizableDialog(CDirectDownloadDlg::IDD, pParent)
	, m_bFromClipboard()
	, m_icoWnd()
{
}

// Pegaso: the links in a piece of text (the clipboard, the field of the top bar), one per
// line. PegasoLink decides what counts as a link and what is merely an address of a page.
CString CDirectDownloadDlg::ExtractLinks(const CString &sText)
{
	CStringArray aLinks;
	PegasoFindLinks(sText, aLinks);
	CString sOut;
	for (INT_PTR i = 0; i < aLinks.GetCount(); ++i)
		sOut += aLinks[i] + _T("\r\n");
	return sOut;
}

void CDirectDownloadDlg::AppendLinks(const CString &sLinks)
{
	if (m_hWnd == NULL)
		return;
	CString sHave;
	GetDlgItemText(IDC_ELINK, sHave);
	if (!sHave.IsEmpty() && sHave.Right(1) != _T("\n"))
		sHave += _T("\r\n");
	bool bAdded = false;
	for (int iPos = 0; iPos >= 0;) {
		const CString &sToken(sLinks.Tokenize(_T("\r\n"), iPos));
		if (sToken.IsEmpty())
			break;
		if ((_T("\r\n") + sHave).Find(_T("\r\n") + sToken + _T("\r\n")) < 0) {
			sHave += sToken + _T("\r\n");
			bAdded = true;
		}
	}
	if (bAdded) {
		SetDlgItemText(IDC_ELINK, sHave);
		static_cast<CEdit*>(GetDlgItem(IDC_ELINK))->LineScroll(0x7FFF);
		UpdateControls();
		FlashWindow(TRUE);
	}
}

CDirectDownloadDlg::~CDirectDownloadDlg()
{
	if (m_icoWnd)
		VERIFY(::DestroyIcon(m_icoWnd));
}

void CDirectDownloadDlg::DoDataExchange(CDataExchange *pDX)
{
	CResizableDialog::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_DDOWN_FRM, m_ctrlDirectDlFrm);
	DDX_Control(pDX, IDC_CATS, m_cattabs);
}

void CDirectDownloadDlg::UpdateControls()
{
	GetDlgItem(IDOK)->EnableWindow(GetDlgItem(IDC_ELINK)->GetWindowTextLength() > 0);

	// Pegaso: what Pegaso makes of what is in the box, while it is being written or pasted,
	// in place of the hint. The reason of each line which is not a link is told on "Download".
	CString sText;
	GetDlgItemText(IDC_ELINK, sText);
	if (sText.Trim().IsEmpty()) {
		SetDlgItemText(IDC_FSTATIC2, GetPegasoString(PS_ADD_LINKS_HINT));
		return;
	}
	int iGood = 0, iBad = 0;
	for (int iPos = 0; iPos >= 0;) {
		const CString sLine(sText.Tokenize(_T("\r\n"), iPos));
		if (sLine.IsEmpty())
			continue;
		CStringArray aLinks;
		PegasoLinksOfLine(sLine, aLinks);
		for (INT_PTR i = 0; i < aLinks.GetCount(); ++i) {
			CString sWhy;
			if (PegasoLinkIsDownload(PegasoClassifyLink(aLinks[i], sWhy)))
				++iGood;
			else
				++iBad;
		}
	}
	CString sSummary;
	if (iBad == 0)
		sSummary.Format(GetPegasoString(PS_LK_FOUND), iGood);
	else
		sSummary.Format(GetPegasoString(PS_LK_FOUND_BAD), iGood, iBad);
	SetDlgItemText(IDC_FSTATIC2, sSummary);
}

void CDirectDownloadDlg::OnEnUpdateElink()
{
	UpdateControls();
}

void CDirectDownloadDlg::OnEnKillfocusElink()
{
	CString strLinks;
	GetDlgItemText(IDC_ELINK, strLinks);
	if (!strLinks.IsEmpty()) {
		strLinks.Replace(_T("\n"), _T("\r\n"));
		strLinks.Replace(_T("\r\r"), _T("\r"));
		SetDlgItemText(IDC_ELINK, strLinks);
	}
}

// Pegaso: every line is tried, and what could not be used is said in one go and left in the
// window - a bad link in the middle no longer throws away the ones below it.
void CDirectDownloadDlg::OnOK()
{
	const int MAX_SHOWN = 10;
	CString strLinks;
	GetDlgItemText(IDC_ELINK, strLinks);
	const int cat = thePrefs.GetCatCount() ? m_cattabs.GetCurSel() : 0;

	int iAdded = 0, iFailed = 0;
	CString sProblems, sLeft;
	for (int iPos = 0; iPos >= 0;) {
		const CString sLine(strLinks.Tokenize(_T("\r\n"), iPos));
		if (sLine.IsEmpty())
			continue;
		CStringArray aLinks;	// a line may hold more than one link
		PegasoLinksOfLine(sLine, aLinks);
		bool bLineDone = true;
		for (INT_PTR i = 0; i < aLinks.GetCount(); ++i) {
			CString sWhy;
			if (PegasoAddLink(aLinks[i], cat, sWhy)) {
				++iAdded;
				continue;
			}
			bLineDone = false;
			if (++iFailed <= MAX_SHOWN) {
				CString sShown(aLinks[i]);
				if (sShown.GetLength() > 80)
					sShown = sShown.Left(77) + _T("...");
				sProblems += _T("\r\n") + sShown + _T("\r\n     ") + sWhy + _T("\r\n");
			}
		}
		if (!bLineDone)
			sLeft += sLine + _T("\r\n");
	}

	if (iFailed == 0) {
		CResizableDialog::OnOK();
		return;
	}
	CString sMessage;
	if (iAdded > 0) {
		sMessage.Format(GetPegasoString(PS_LK_ADDED), iAdded);
		sMessage += _T("\r\n\r\n");
	}
	sMessage += GetPegasoString(PS_LK_PROBLEMS);
	sMessage += _T("\r\n") + sProblems;
	if (iFailed > MAX_SHOWN) {
		CString sMore;
		sMore.Format(GetPegasoString(PS_LK_MORE), iFailed - MAX_SHOWN);
		sMessage += _T("\r\n") + sMore;
	}
	SetDlgItemText(IDC_ELINK, sLeft);	// what is left can be mended or taken out
	UpdateControls();
	AfxMessageBox(sMessage, iAdded > 0 ? MB_ICONINFORMATION : MB_ICONEXCLAMATION);
}

BOOL CDirectDownloadDlg::OnInitDialog()
{
	CResizableDialog::OnInitDialog();
	InitWindowStyles(this);
	SetIcon(m_icoWnd = theApp.LoadIcon(_T("PasteLink")), FALSE);

	if (theApp.IsVistaThemeActive())
		m_cattabs.ModifyStyle(0, TCS_HOTTRACK);

	AddAnchor(IDC_DDOWN_FRM, TOP_LEFT, BOTTOM_RIGHT);
	AddAnchor(IDC_ELINK, TOP_LEFT, TOP_RIGHT);
	AddAnchor(IDCANCEL, BOTTOM_RIGHT);
	AddAnchor(IDOK, BOTTOM_RIGHT);
	AddAnchor(IDC_CATLABEL, BOTTOM_LEFT);
	AddAnchor(IDC_CATS, BOTTOM_LEFT, BOTTOM_RIGHT);

	EnableSaveRestore(PREF_INI_SECTION);

	SetWindowText(GetPegasoString(PS_ADD_LINKS));
	m_ctrlDirectDlFrm.SetIcon(_T("Download"));
	m_ctrlDirectDlFrm.SetWindowText(GetPegasoString(PS_ADD_LINKS));
	SetDlgItemText(IDOK, GetResString(IDS_DOWNLOAD));
	SetDlgItemText(IDC_FSTATIC2, GetPegasoString(PS_ADD_LINKS_HINT));
	if (!m_sInitialLinks.IsEmpty()) {
		SetDlgItemText(IDC_ELINK, m_sInitialLinks);
		// the caret goes to the end once the dialog has given the focus to the box (which
		// selects everything): what is typed next is added, not put in place of the links
		GetDlgItem(IDC_ELINK)->PostMessage(EM_SETSEL, 0x7FFF, 0x7FFF);
	}
	if (m_bFromClipboard) {	// the user is in another program, e.g. the browser
		SetWindowPos(&wndTopMost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
		SetForegroundWindow();
	}
	SetDlgItemText(IDC_CATLABEL, GetResString(IDS_CAT) + _T(':'));

	SetDlgItemText(IDOK, GetResString(IDS_DOWNLOAD));
	SetDlgItemText(IDCANCEL, GetResString(IDS_CANCEL));

	if (thePrefs.GetCatCount() == 0) {
		GetDlgItem(IDC_CATLABEL)->ShowWindow(SW_HIDE);
		GetDlgItem(IDC_CATS)->ShowWindow(SW_HIDE);
	} else {
		UpdateCatTabs();
		if (theApp.m_fontSymbol.m_hObject) {
			GetDlgItem(IDC_CATLABEL)->SetFont(&theApp.m_fontSymbol);
			SetDlgItemText(IDC_CATLABEL, (GetExStyle() & WS_EX_LAYOUTRTL) ? _T("3") : _T("4")); // show a right-arrow
		}

	}

	UpdateControls();

	return TRUE;	// return TRUE unless you set the focus to the control
					// EXCEPTION: OCX Property Pages should return FALSE
}

void CDirectDownloadDlg::UpdateCatTabs()
{
	int oldsel = m_cattabs.GetCurSel();
	m_cattabs.DeleteAllItems();
	for (INT_PTR i = thePrefs.GetCatCount(); --i >= 0;) {
		CString label(i ? thePrefs.GetCategory(i)->strTitle : GetResString(IDS_ALL));
		DupAmpersand(label);
		m_cattabs.InsertItem(0, label);
	}

	m_cattabs.SetCurSel(oldsel >= 0 && oldsel < m_cattabs.GetItemCount() ? oldsel : 0);
}