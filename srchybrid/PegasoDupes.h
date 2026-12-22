// Pegaso: the files of the shared folders whose contents are already somewhere else.
//
// While Pegaso goes through the shared folders it finds files which hold exactly the same
// contents as one it has already seen (the eD2K hash says so, not the name): the same film
// kept on two discs, the same cover picture saved under two titles. eMule wrote a line in
// the log for each one and shared only the first; here they are shown together, grouped by
// contents, so that the surplus copies can be picked and deleted to get the space back.
//
// What the list holds comes from the last pass over the shared folders; "Search again" asks
// for a new pass. Only shared folders are looked at. Deleting the copy which is the one
// being offered takes the whole group off the list: the files left over are found again by
// the next pass.
#pragma once
#include <vector>
#include "resource.h"

class CPegasoDupesDlg : public CDialog
{
	DECLARE_DYNAMIC(CPegasoDupesDlg)

	enum
	{
		IDD = IDD_PEGASO_DUPES
	};

public:
	explicit CPegasoDupesDlg(CWnd *pParent = NULL);
	virtual ~CPegasoDupesDlg();

protected:
	virtual BOOL OnInitDialog();
	virtual void OnOK();		// nothing: Enter must not delete anything

	DECLARE_MESSAGE_MAP()
	afx_msg void OnBnClickedMark();
	afx_msg void OnBnClickedDelete();
	afx_msg void OnBnClickedRescan();

private:
	struct SRow
	{
		int		iGroup;			// files with the same contents carry the same number
		bool	bShared;		// this is the copy Pegaso offers to the networks
		CString	sPath;
		uint64	uSize;
		uchar	aucHash[16];
	};

	void	Fill();				// reads the duplicates and puts them in the list
	void	ShowSummary();
	static CString GroupText(int iGroup);

	CListCtrl m_list;
	std::vector<SRow> m_aRows;	// in the order of the list
	int		m_iGroups;
};
