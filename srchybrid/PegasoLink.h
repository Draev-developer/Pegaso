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
#pragma once

// Pegaso: the one place which says what a pasted piece of text is and, when it cannot be
// downloaded, why - in words the user can act on. Used by the window for links, by the watch
// over the clipboard and by the field of the top bar.

enum EPegasoLinkKind
{
	PLK_NOTLINK = 0,	// not a link at all
	PLK_BROKEN,	// meant as a link (ed2k://, magnet:) but not usable as it stands
	PLK_ED2K_FILE,
	PLK_ED2K_SERVER,
	PLK_ED2K_SERVERLIST,
	PLK_ED2K_NODESLIST,
	PLK_ED2K_SEARCH,
	PLK_MAGNET_ED2K,	// magnet link which carries an ed2k identifier
	PLK_MAGNET_TORRENT, // magnet link of a torrent
	PLK_TORRENT_FILE,	// a .torrent on this computer
	PLK_TORRENT_URL,	// the web address of a .torrent
	PLK_WEB_FILE,	// web address which looks like a file
	PLK_WEB_PAGE	// web address which looks like a page
};

// The kinds the window for links can put in the download list. A page counts: the web engine
// asks the server about it and looks in it for a video.
bool PegasoLinkIsDownload(EPegasoLinkKind kind);

// What somebody clearly copied in order to download it: something which can be downloaded, or
// a link which tried to be one. Addresses of pages are left out, so that copying any address
// does not open the window for links.
bool PegasoLinkIsIntended(EPegasoLinkKind kind);

// The web address of a .torrent file, as far as the address tells.
bool PegasoIsTorrentAddress(const CString &sUrl);

// Takes away what travels with a link copied from a page or a chat: blanks around it, quotation
// marks and brackets, punctuation at the end. Blanks inside the name of an ed2k link become %20.
CString PegasoTidyLink(const CString &sText);

// What the text is. 'sWhy' is given the reason, in the language of the interface, for everything
// which cannot be downloaded; it is left empty for the kinds which can.
EPegasoLinkKind PegasoClassifyLink(const CString &sText, CString &sWhy);

// Every link in a piece of text (a page, a chat, the clipboard), tidied and without repetitions.
void PegasoFindLinks(const CString &sText, CStringArray &aLinks, bool bIntendedOnly = true);

// The links of one line written in the window for links - a line may hold more than one - or the
// line itself when it holds none, so that it can be said what is wrong with it.
void PegasoLinksOfLine(const CString &sLine, CStringArray &aLinks);

// Puts one link in the download list. false: 'sWhy' tells why it could not be done.
bool PegasoAddLink(const CString &sText, int cat, CString &sWhy);
