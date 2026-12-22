// Pegaso: the duplicate files of the shared folders. See PegasoDupes.h.
#include "stdafx.h"
#include <algorithm>
#include "emule.h"
#include "PegasoDupes.h"
#include "PegasoStrings.h"
#include "SharedFileList.h"
#include "KnownFile.h"
#include "OtherFunctions.h"
#include "Log.h"

#ifdef _DEBUG
#define new DEBUG_NEW
#undef THIS_FILE
static char THIS_FILE[] = __FILE__;
#endif

IMPLEMENT_DYNAMIC(CPegasoDupesDlg, CDialog)

BEGIN_MESSAGE_MAP(CPegasoDupesDlg, CDialog)
	ON_BN_CLICKED(IDC_DU_MARK, OnBnClickedMark)
	ON_BN_CLICKED(IDC_DU_DELETE, OnBnClickedDelete)
	ON_BN_CLICKED(IDC_DU_RESCAN, OnBnClickedRescan)
END_MESSAGE_MAP()

CPegasoDupesDlg::CPegasoDupesDlg(CWnd *pParent)
	: CDialog(CPegasoDupesDlg::IDD, pParent)
	, m_iGroups()
{
}

CPegasoDupesDlg::~CPegasoDupesDlg()
{
}

void CPegasoDupesDlg::OnOK()
{
	// Deleting files is what the button is for: Enter does not do it by accident.
}

BOOL CPegasoDupesDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	InitWindowStyles(this);
	m_list.SubclassDlgItem(IDC_DU_LIST, this);
	m_list.SetExtendedStyle(LVS_EX_FULLROWSELECT | LVS_EX_CHECKBOXES | LVS_EX_GRIDLINES);

	SetWindowText(GetPegasoString(PS_DU_MENU));
	SetDlgItemText(IDC_DU_HINT, GetPegasoString(PS_DU_HINT));
	SetDlgItemText(IDC_DU_MARK, GetPegasoString(PS_DU_MARK));
	SetDlgItemText(IDC_DU_DELETE, GetPegasoString(PS_DU_DELETE));
	SetDlgItemText(IDC_DU_RESCAN, GetPegasoString(PS_DU_RESCAN));
	SetDlgItemText(IDCANCEL, GetPegasoString(PS_WS_CLOSE));

	CRect rc;
	m_list.GetClientRect(&rc);
	const int iGroup = 50;
	const int iSize = 80;
	const int iState = 90;
	const int iRest = rc.Width() - iGroup - iSize - iState - ::GetSystemMetrics(SM_CXVSCROLL);
	m_list.InsertColumn(0, GetPegasoString(PS_DU_COL_GROUP), LVCFMT_LEFT, iGroup);
	m_list.InsertColumn(1, GetPegasoString(PS_DU_COL_FILE), LVCFMT_LEFT, (iRest * 2) / 5);
	m_list.InsertColumn(2, GetPegasoString(PS_DU_COL_FOLDER), LVCFMT_LEFT, iRest - (iRest * 2) / 5);
	m_list.InsertColumn(3, GetPegasoString(PS_DU_COL_SIZE), LVCFMT_RIGHT, iSize);
	m_list.InsertColumn(4, GetPegasoString(PS_DU_COL_STATE), LVCFMT_LEFT, iState);

	Fill();
	return TRUE;
}

CString CPegasoDupesDlg::GroupText(int iGroup)
{
	CString s;
	s.Format(_T("%d"), iGroup + 1);
	return s;
}

void CPegasoDupesDlg::Fill()
{
	m_aRows.clear();
	m_iGroups = 0;

	CPegasoDuplicateArray aDups;
	if (theApp.sharedfiles != NULL)
		theApp.sharedfiles->GetDuplicates(aDups);

	// The contents say which files belong together, not the name: two copies of one film
	// under different names are one group, and so are two different films which happen to
	// share a cover picture saved twice.
	CMapStringToPtr mapGroups;
	for (INT_PTR i = 0; i < aDups.GetCount(); ++i) {
		const SPegasoDuplicate &dup = aDups[i];
		const CString sKey(md4str(dup.aucHash));
		void *pGroup;
		int iGroup;
		if (mapGroups.Lookup(sKey, pGroup))
			iGroup = (int)(INT_PTR)pGroup - 1;
		else {
			iGroup = m_iGroups++;
			mapGroups.SetAt(sKey, (void*)(INT_PTR)(iGroup + 1));
			SRow row;
			row.iGroup = iGroup;
			row.bShared = true;
			row.sPath = dup.sShared;
			row.uSize = dup.uSize;
			md4cpy(row.aucHash, dup.aucHash);
			m_aRows.push_back(row);
		}
		bool bHave = false;
		for (const SRow &row : m_aRows)
			if (row.iGroup == iGroup && row.sPath.CompareNoCase(dup.sOther) == 0) {
				bHave = true;
				break;
			}
		if (!bHave) {
			SRow row;
			row.iGroup = iGroup;
			row.bShared = false;
			row.sPath = dup.sOther;
			row.uSize = dup.uSize;
			md4cpy(row.aucHash, dup.aucHash);
			m_aRows.push_back(row);
		}
	}

	// the copies of one group next to each other, the one being offered at the head
	std::stable_sort(m_aRows.begin(), m_aRows.end(), [](const SRow &a, const SRow &b) -> bool
		{
			if (a.iGroup != b.iGroup)
				return a.iGroup < b.iGroup;
			return a.bShared && !b.bShared;
		});

	m_list.SetRedraw(FALSE);
	m_list.DeleteAllItems();
	for (size_t i = 0; i < m_aRows.size(); ++i) {
		const SRow &row = m_aRows[i];
		const int iItem = m_list.InsertItem((int)i, GroupText(row.iGroup));
		if (iItem < 0)
			continue;
		const int iSlash = row.sPath.ReverseFind(_T('\\'));
		const CString sName(iSlash >= 0 ? row.sPath.Mid(iSlash + 1) : row.sPath);
		const CString sFolder(iSlash > 0 ? row.sPath.Left(iSlash) : CString());
		m_list.SetItemText(iItem, 1, sName);
		m_list.SetItemText(iItem, 2, sFolder);
		m_list.SetItemText(iItem, 3, CastItoXBytes(row.uSize));
		m_list.SetItemText(iItem, 4, GetPegasoString(row.bShared ? PS_DU_SHARED : PS_DU_COPY));
		m_list.SetItemData(iItem, (DWORD_PTR)i);
	}
	m_list.SetRedraw(TRUE);
	ShowSummary();
}

void CPegasoDupesDlg::ShowSummary()
{
	if (m_aRows.empty()) {
		SetDlgItemText(IDC_DU_INFO, GetPegasoString(theApp.sharedfiles != NULL && theApp.sharedfiles->IsReloading()
			? PS_DU_WAIT : PS_DU_NONE));
		return;
	}
	// what would be freed if every group kept one copy and no more
	uint64 uSpare = 0;
	for (const SRow &row : m_aRows)
		if (!row.bShared)
			uSpare += row.uSize;
	CString s;
	s.Format(GetPegasoString(PS_DU_SUMMARY), m_iGroups, (int)m_aRows.size() - m_iGroups, (LPCTSTR)CastItoXBytes(uSpare));
	SetDlgItemText(IDC_DU_INFO, s);
}

void CPegasoDupesDlg::OnBnClickedMark()
{
	// one copy of each group stays: the one Pegaso offers, which is the head of the group
	for (int i = 0; i < m_list.GetItemCount(); ++i) {
		const size_t iRow = (size_t)m_list.GetItemData(i);
		if (iRow < m_aRows.size())
			m_list.SetCheck(i, m_aRows[iRow].bShared ? FALSE : TRUE);
	}
}

void CPegasoDupesDlg::OnBnClickedRescan()
{
	if (theApp.sharedfiles == NULL)
		return;
	if (theApp.sharedfiles->IsReloading()) {
		::MessageBox(m_hWnd, GetPegasoString(PS_DU_WAIT), PEGASO_NAME, MB_OK | MB_ICONINFORMATION);
		return;
	}
	if (::MessageBox(m_hWnd, GetPegasoString(PS_DU_RESCAN_ASK), PEGASO_NAME, MB_YESNO | MB_ICONQUESTION) != IDYES)
		return;
	CWaitCursor wait;
	theApp.sharedfiles->Reload();
	Fill();
}

void CPegasoDupesDlg::OnBnClickedDelete()
{
	// Count what is marked, group by group: a group which had everything marked would leave
	// the contents nowhere, which is not what this window is for.
	std::vector<int> aMarked((size_t)m_iGroups, 0), aTotal((size_t)m_iGroups, 0);
	std::vector<int> aItems;
	uint64 uFree = 0;
	for (int i = 0; i < m_list.GetItemCount(); ++i) {
		const size_t iRow = (size_t)m_list.GetItemData(i);
		if (iRow >= m_aRows.size())
			continue;
		const SRow &row = m_aRows[iRow];
		++aTotal[(size_t)row.iGroup];
		if (m_list.GetCheck(i)) {
			++aMarked[(size_t)row.iGroup];
			aItems.push_back((int)iRow);
			uFree += row.uSize;
		}
	}
	if (aItems.empty()) {
		::MessageBox(m_hWnd, GetPegasoString(PS_DU_NOTHING), PEGASO_NAME, MB_OK | MB_ICONINFORMATION);
		return;
	}
	for (int g = 0; g < m_iGroups; ++g)
		if (aTotal[(size_t)g] > 0 && aMarked[(size_t)g] >= aTotal[(size_t)g]) {
			CString s;
			s.Format(GetPegasoString(PS_DU_KEEPONE), g + 1);
			::MessageBox(m_hWnd, s, PEGASO_NAME, MB_OK | MB_ICONEXCLAMATION);
			return;
		}

	CString sAsk;
	sAsk.Format(GetPegasoString(PS_DU_ASK), (int)aItems.size(), (LPCTSTR)CastItoXBytes(uFree));
	if (::MessageBox(m_hWnd, sAsk, PEGASO_NAME, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
		return;

	CWaitCursor wait;
	int iDone = 0, iFailed = 0;
	uint64 uDone = 0;
	for (int iRow : aItems) {
		const SRow &row = m_aRows[(size_t)iRow];
		if (!ShellDeleteFile(row.sPath)) {
			++iFailed;
			LogError(LOG_STATUSBAR, GetResString(IDS_ERR_DELFILE) + _T(" - %s"), (LPCTSTR)row.sPath
				, (LPCTSTR)GetErrorMessage(::GetLastError()));
			continue;
		}
		++iDone;
		uDone += row.uSize;
		if (row.bShared && theApp.sharedfiles != NULL) {
			// The copy which was being offered is gone, but the contents are still on the
			// disc in another place, so it is taken out of the list without being marked as
			// unshared: the copy left over is offered after the next pass.
			CKnownFile *pFile = theApp.sharedfiles->GetFileByID(row.aucHash);
			if (pFile != NULL && pFile->GetFilePath().CompareNoCase(row.sPath) == 0)
				theApp.sharedfiles->RemoveFile(pFile, false);
		}
		if (theApp.sharedfiles != NULL)
			theApp.sharedfiles->ForgetDuplicate(row.sPath);
	}

	CString sDone;
	sDone.Format(GetPegasoString(PS_DU_DONE), iDone, (LPCTSTR)CastItoXBytes(uDone));
	if (iFailed > 0) {
		CString sBad;
		sBad.Format(GetPegasoString(PS_DU_FAILED), iFailed);
		sDone.AppendFormat(_T("\r\n%s"), (LPCTSTR)sBad);
	}
	AddLogLine(true, _T("%s"), (LPCTSTR)sDone);
	Fill();
	::MessageBox(m_hWnd, sDone, PEGASO_NAME, MB_OK | (iFailed > 0 ? MB_ICONEXCLAMATION : MB_ICONINFORMATION));
}
