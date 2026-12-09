/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 */


#include "Timing.h"
#include "CinemaWindow.h"

#include <Alert.h>
#include <Invoker.h>
#include <Application.h>
#include <Autolock.h>
#include <Bitmap.h>
#include <CardLayout.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Button.h>
#include <Catalog.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <MessageQueue.h>
#include <MessageRunner.h>
#include <Notification.h>
#include <PopUpMenu.h>
#include <Url.h>

#include <algorithm>
#include <thread>
#include <netdb.h>
#include <string>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <Path.h>
#include <Roster.h>
#include <Screen.h>
#include <WindowScreen.h>
#include <ScrollView.h>
#include <TextControl.h>
#include <TranslationUtils.h>
#include <View.h>

#include "Pictures.h"
#include "CategoryBar.h"
#include "DetailView.h"
#include "Downloads.h"
#include "Favorites.h"
#include "Gamepad.h"
#include "Helper.h"
#include "Json.h"
#include "Scripting.h"
#include "History.h"
#include "LiveAddress.h"
#include "Feeds.h"
#include "NewsChannels.h"
#include "VideoLimits.h"
#include "HomeView.h"
#include "Player.h"
#include "PlayerView.h"
#include "MenuButton.h"
#include "Positions.h"
#include "PreOpen.h"
#include "SettingsWindow.h"
#include "DownloadState.h"
#include "Messages.h"
#include "Style.h"
#include "TvLists.h"
#include "VideoGrid.h"
#include "Watchdog.h"
#include "Worker.h"
#include "PictureName.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Window"


using namespace Style;


static const char* kMediaPlayer = "application/x-vnd.Haiku-MediaPlayer";
static const int32 kResultCount = 24;
static const bigtime_t kPrefetchDelay = 1200000;
	// the time a video stays chosen before its file is looked for
static const bigtime_t kHoverPrefetchDelay = 500000;
	// the mouse resting on one: shorter, as a click comes sooner after it
static const bigtime_t kStreamLifetime = 3LL * 60 * 60 * 1000000;
	// YouTube's addresses expire after about six hours


static bool
direct_enabled()
{
#ifndef CINEMA_DIRECT_WINDOW
	// the direct full screen needs a BDirectWindow (CinemaWindow.h)
	return false;
#endif
	const char* value = getenv("CINEMA_DIRECT");
	return value != NULL && value[0] != '\0' && strcmp(value, "0") != 0;
}


CinemaWindow::CinemaWindow()
	:
	CINEMA_WINDOW_BASE(BRect(S(50), S(50), S(1000), S(650)),
		B_TRANSLATE_SYSTEM_NAME("Cinema"),
		B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS | B_QUIT_ON_WINDOW_CLOSE),
	fCategories(LoadCategories()),
	fProvider("youtube"),
	fDetailsShown(false),
	fHelper(NULL),
	fGamepad(NULL),
	fGeneration(0),
	fHomeGeneration(0),
	fHomeLoaded(false),
	fDetailsReturn(0),
	fCard(2),
	fPrefetchRunner(NULL),
	fFullScreen(false),
	fDirectActive(false),
	fDirectFailed(false),
	fDirectStart(0),
	fDirectFallbackAsked(false),
	fDirectPaused(false),
	fDirectLock("direct draw"),
	fDirectConnected(false),
	fDirectBits(NULL),
	fDirectRowBytes(0),
	fDirectBpp(0),
	fDirectFormat(B_NO_COLOR_SPACE),
	fDirectBounds((clipping_rect){ 0, 0, -1, -1 }),
	fDirectUi(NULL),
	fDirectUiView(NULL),
	fDirectRunner(NULL)
{
	fCategoryBar = new CategoryBar(fCategories);
	fSearchField = new BTextControl("search", NULL, "",
		new BMessage(kMsgSearchField));
	BButton* searchButton = fSearchButton = new BButton("find",
		B_TRANSLATE("Search"),
		new BMessage(kMsgSearchField));
	// where the search goes: filled when the helper tells its providers
	BPopUpMenu* sources = new BPopUpMenu("sources");
	Style::ScaleMenu(sources);
	fSourceField = new BMenuField("source", NULL, sources);
	fSourceField->SetExplicitAlignment(BAlignment(B_ALIGN_HORIZONTAL_UNSET,
		B_ALIGN_VERTICAL_CENTER));
	fSourceField->Hide();

	fGrid = new VideoGrid;
	BScrollView* scroll = new BScrollView("scroll", fGrid, 0, false, true,
		B_NO_BORDER);
	fDetail = new DetailView(BMessenger(this));
	fHome = new HomeView;
	BScrollView* homeScroll = new BScrollView("home-scroll", fHome, 0,
		false, true, B_NO_BORDER);

	// the home, the grid and the detail view take turns in the same place
	BView* pages = new BView("pages", B_WILL_DRAW);
	pages->SetViewColor(Style::kBackground);
	fCards = new BCardLayout();
	pages->SetLayout(fCards);
	pages->AddChild(scroll);
	pages->AddChild(fDetail);
	pages->AddChild(homeScroll);
	fSettings = Settings::Load();
	fSearchProvider = fSettings.searchSource;
	_OfferTv();
	_OfferShorts();
	AddShortcut(',', B_COMMAND_KEY, new BMessage(kMsgShowSettings));

	// the player, the fourth card
	fPlayer = new Player(BMessenger(this));
	// as it was left the last time
	fPlayer->SetVolume(fSettings.volume);
	fPlayer->SetOverlayAllowed(_OverlayDecision() != 0);
	fPlayer->SetNormalized(fSettings.evenVolume);
	fPlayer->SetSubtitlePreference(fSettings.subtitleLanguage.String());
	fPlayerView = new PlayerView(fPlayer);
	fPlayerShown = false;
	fPlayerReturn = 2;
	fPlayerSaver = NULL;
	BMessage rest(kMsgHelperRest);
	fHelperRester = new BMessageRunner(BMessenger(this), &rest, 60000000);
	pages->AddChild(fPlayerView);
	fCards->SetVisibleItem(2);
	fCard = 2;

	// the field as high as the text, not as the bar
	BLayoutItem* textItem = fSearchField->CreateTextViewLayoutItem();
	textItem->SetExplicitMinSize(BSize(S(320), B_SIZE_UNSET));
	textItem->SetExplicitMaxSize(BSize(S(460),
		textItem->PreferredSize().height));
	textItem->SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH,
		B_ALIGN_VERTICAL_CENTER));
	searchButton->SetExplicitAlignment(BAlignment(B_ALIGN_HORIZONTAL_UNSET,
		B_ALIGN_VERTICAL_CENTER));

	BGroupView* top = new BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING);
	fTopBar = top;
	top->SetViewColor(Style::kBar);
	BLayoutBuilder::Group<>(top)
		.SetInsets(S(12), S(6), S(12), S(6))
		.Add(fCategoryBar, 10)
		.Add(fSourceField, 0)
		.Add(textItem)
		.Add(searchButton)
		.Add(new MenuButton);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(top)
		.Add(pages, 10);
	Style::ScaleView(top);

	fWorker = new Worker(BMessenger(this));
	fWorker->Run();
	// to the preferred handler, so that the window gives the keys to the
	// focus view as it does with the keyboard's
	fGamepad = new Gamepad(BMessenger(NULL, this));

	// the helper is next to the application
	fHelper = new Helper(BMessenger(this));
	app_info info;
	BPath script;
	if (be_app->GetAppInfo(&info) == B_OK
		&& script.SetTo(&info.ref) == B_OK && script.GetParent(&script) == B_OK)
		script.Append("cinema-helper.py");
	// CINEMA_VIDEO_HEIGHT=720, say: that size for this run, to try it
	// without changing the settings
	const char* height = getenv("CINEMA_VIDEO_HEIGHT");
	fHelper->SetHeight(height != NULL ? atoi(height) : fSettings.videoHeight);
	// the pages of the account of YouTube, for the helper about to start
	if (fSettings.youtubeAccount)
		fHelper->SetYouTubeAccount(true);
	fHelper->Start(script.Path(), fWorker->Cache());
	Watchdog::Start(fWorker->Cache(), BMessenger(this));

	// nearly the whole screen
	BRect frame = BScreen(this).Frame();
	MoveTo(frame.left + S(20), frame.top + S(30));
	ResizeTo(frame.Width() - S(40), frame.Height() - S(60));

	// which videos can be watched offline: their names only
	Downloads::Load(&fDownloaded, 0);
	_ShowHome();
	// the torrents interrupted when Cinema went away go on
	for (BMessage& download : Downloads::LoadPending()) {
		download.what = kMsgDownload;
		_Download(&download);
	}
	fGamepad->Start();
}


CinemaWindow::~CinemaWindow()
{
	// a quit that hangs is said too
	Watchdog::Enter('quit');
	delete fGamepad;
	delete fPrefetchRunner;
	delete fOverlayAsker;
	delete fPlayerSaver;
	delete fHelperRester;
	delete fDirectRunner;
	fDirectRunner = NULL;
	if (fDirectUi != NULL) {
		if (fDirectUiView != NULL) {
			fDirectUi->RemoveChild(fDirectUiView);
			delete fDirectUiView;
		}
		delete fDirectUi;
	}
	delete fPlayer;
	delete fHelper;
	TimingMark("quit: helper gone");
}


void
CinemaWindow::DispatchMessage(BMessage* message, BHandler* handler)
{
	Watchdog::Scope watched(message->what);
	// Esc goes back from the details, then leaves the full screen, and F
	// still toggles it on the details, wherever the focus is. F6 and Tab
	// move between the tabs and the videos, also with the gamepad.
	if (message->what == B_KEY_DOWN) {
		int32 key = 0;
		if (message->FindInt32("key", &key) == B_OK && key == B_F6_KEY) {
			_ToggleCategoryFocus();
			return;
		}
		const char* bytes;
		if (message->FindString("bytes", &bytes) == B_OK) {
			if (bytes[0] == B_TAB) {
				_ToggleCategoryFocus();
				return;
			}
			if (bytes[0] == B_ESCAPE) {
				if (fPlayerShown && !fPlayerHidden) {
					// still getting ready: behind, with a notification once
					// it is
					if (!fPlayer->IsOpen())
						_HidePlayer();
					else
						_ClosePlayer();
					return;
				}
				if (fCategoryBar->IsFocus()) {
					_FocusContent();
					return;
				}
				if (fDetailsShown) {
					_CloseDetails();
					return;
				}
				if (fFullScreen) {
					_SetFullScreen(false);
					return;
				}
			}
			// not while typing a search
			if (fDetailsShown && (bytes[0] == 'f' || bytes[0] == 'F')
				&& !fSearchField->TextView()->IsFocus()) {
				_SetFullScreen(!fFullScreen);
				return;
			}
		}
	}
	CINEMA_WINDOW_BASE::DispatchMessage(message, handler);
}


bool
CinemaWindow::QuitRequested()
{
	TimingMark("quit asked");
	fGamepad->Stop();
	// where it was left, and no more sound
	_ClosePlayer();
	TimingMark("quit: player closed");
	// no picture made once the application is gone; curl, which it may be
	// waiting for, is not waited for
	fWorker->Stop();
	fWorker->PostMessage(B_QUIT_REQUESTED);
	return true;
}


void
CinemaWindow::_Search(const char* query, const char* provider,
	const char* order)
{
	_CloseDetails();
	fCards->SetVisibleItem((int32)0);
	fCard = 0;
	fGeneration++;
	fGrid->ClearChannelHeader();
	fGrid->SetMessage(B_TRANSLATE("Looking for the videos" B_UTF8_ELLIPSIS));
	fHelper->Search(fGeneration, kResultCount, query, provider, order);
}


/*!	The provider a video shown came from, or the default one. */
BString
CinemaWindow::_ProviderOf(const BString& id) const
{
	auto found = fItemProviders.find(id);
	return found != fItemProviders.end() ? found->second : fProvider;
}


/*!	YouTube if the helper has it, otherwise the first provider that searches:
	the others are there for when there are more.
*/
void
CinemaWindow::_SetProviders(BMessage* message)
{
	fProviders = ProvidersFromMessage(*message);
	// a torrent that waited for aria2c to be installed
	if (!fPendingTorrent.IsEmpty()) {
		for (const Provider& provider : fProviders) {
			if (provider.id == "torrent") {
				BString source = fPendingTorrent;
				fPendingTorrent = "";
				_AddTorrent(source.String());
				break;
			}
		}
		// not installed after all: not later either
		fPendingTorrent = "";
	}

	// servers found in the home network: a tab of them, once
	for (const Provider& provider : fProviders) {
		if (provider.id == "dlna") {
			_OfferHomeNetwork();
			break;
		}
	}

	BString chosen;
	for (const Provider& provider : fProviders)
		if (provider.id == "youtube")
			chosen = provider.id;
	if (chosen.IsEmpty())
		for (const Provider& provider : fProviders)
			if (provider.Supports("search")) {
				chosen = provider.id;
				break;
			}
	if (!chosen.IsEmpty() && chosen != fProvider) {
		fProvider = chosen;
		fHelper->SetProvider(fProvider.String());
	}
	_UpdateSources();
}


/*!	The menu of where to search, with every provider that searches; it only
	shows when there is a choice.
*/
void
CinemaWindow::_UpdateSources()
{
	BMenu* menu = fSourceField->Menu();
	while (BMenuItem* item = menu->RemoveItem((int32)0))
		delete item;
	if (fSearchProvider.IsEmpty())
		fSearchProvider = fProvider;

	int32 count = 0;
	for (const Provider& provider : fProviders) {
		if (!provider.Supports("search"))
			continue;
		BMessage* message = new BMessage(kMsgSearchSource);
		message->AddString("provider", provider.id);
		BMenuItem* item = new BMenuItem(provider.name.String(), message);
		item->SetTarget(this);
		item->SetMarked(provider.id == fSearchProvider && !fSearchShorts);
		menu->AddItem(item);
		count++;
		// its shorts, searched apart
		if (provider.id == "youtube") {
			message = new BMessage(kMsgSearchSource);
			message->AddString("provider", provider.id);
			message->AddBool("shorts", true);
			item = new BMenuItem(B_TRANSLATE("YouTube Shorts"), message);
			item->SetTarget(this);
			item->SetMarked(provider.id == fSearchProvider && fSearchShorts);
			menu->AddItem(item);
			count++;
		}
	}
	Style::ScaleMenu(menu);
	if (count > 1 && fSourceField->IsHidden())
		fSourceField->Show();
	else if (count <= 1 && !fSourceField->IsHidden())
		fSourceField->Hide();
}


void
CinemaWindow::_ShowCategory(int32 index)
{
	if (index < 0 || index >= (int32)fCategories.size())
		return;
	_CloseDetails();
	fCards->SetVisibleItem((int32)0);
	fCard = 0;
	fCategoryBar->SetSelected(fCategoryBar->CategoryTab(index));
	fChannelId = "";
	const Category& category = fCategories[index];
	// the news, made of the latest videos of news channels
	BString news = category.news
		? _NewsChannel(category.order) : BString();
	if (!news.IsEmpty()) {
		fGeneration++;
		fGrid->ClearChannelHeader();
		fGrid->SetMessage(B_TRANSLATE("Looking for the videos"
			B_UTF8_ELLIPSIS));
		fHelper->Channel(fGeneration, kResultCount, news, "youtube");
	} else if (category.IsChannel()) {
		fGeneration++;
		_SetChannelHeader(category.name.String(), category.channel.String(),
			category.provider.String());
		fGrid->SetMessage(B_TRANSLATE("Looking for the videos"
			B_UTF8_ELLIPSIS));
		fHelper->Channel(fGeneration, kResultCount, category.channel,
			category.provider.String());
	} else
		_Search(category.query.String(), category.provider.String(),
			category.SearchOrder().String());
	fGrid->MakeFocus(true);
}


void
CinemaWindow::_ShowChannel(const char* name, const char* id)
{
	if (id[0] == '\0')
		return;
	_CloseDetails();
	fCards->SetVisibleItem((int32)0);
	fCard = 0;
	// one of the tabs already?
	for (size_t i = 0; i < fCategories.size(); i++) {
		if (fCategories[i].channel == id) {
			_ShowCategory(i);
			return;
		}
	}
	fCategoryBar->SetChannel(name);
	fChannelName = name;
	fChannelId = id;
	auto provider = fChannelProviders.find(id);
	fChannelProvider = provider != fChannelProviders.end()
		? provider->second : BString();
	fGeneration++;
	_SetChannelHeader(name, id, fChannelProvider.String());
	fGrid->SetMessage(B_TRANSLATE("Looking for the videos" B_UTF8_ELLIPSIS));
	fHelper->Channel(fGeneration, kResultCount, id,
		fChannelProvider.String());
	fGrid->MakeFocus(true);
}


void
CinemaWindow::_AddChannel(const char* name, const char* id)
{
	if (name[0] == '\0' || id[0] == '\0')
		return;
	for (const Category& category : fCategories) {
		if (category.channel == id)
			return;
	}
	Category category;
	category.name = name;
	category.channel = id;
	auto provider = fChannelProviders.find(id);
	if (provider != fChannelProviders.end() && provider->second != fProvider)
		category.provider = provider->second;
	fCategories.push_back(category);
	SaveCategories(fCategories);

	int32 selected = fCategoryBar->Selected();
	fCategoryBar->SetCategories(fCategories);
	if (fChannelId == id) {
		// the tab of its own becomes one of the others
		fCategoryBar->SetSelected(
			fCategoryBar->CategoryTab(fCategories.size() - 1));
		fChannelId = "";
	} else if (selected >= 0)
		fCategoryBar->SetSelected(selected);
	_HomeChanged();
}


/*!	The tabs changed: the shelves of the home, which know them by their
	place, are made again, now or when the page of a video over them closes.
*/
/*!	The pictures of a video cost more than this processor has: a video of
	YouTube is found again a size smaller, 720p for 1080p and so on down to
	360p, and goes on from where it is once found, the old one playing
	meanwhile. Not a file, nor TV: they have one size only.
*/
void
CinemaWindow::_LowerQuality(int32 height)
{
	if (!fPlayerShown || fPlayingId.IsEmpty() || fPlayingKind == "live"
		|| _ProviderOf(fPlayingId) != "youtube"
		|| fFinding.count(fPlayingId) > 0)
		return;
	static const int32 kSizes[] = { 1440, 1080, 720, 480, 360 };
	int32 smaller = 0;
	for (int32 size : kSizes) {
		if (size < height) {
			smaller = size;
			break;
		}
	}
	if (smaller == 0)
		return;
	_FindAtHeight(smaller);
}


/*!	What a video takes once open, in view. */
void
CinemaWindow::_PlayerOpened()
{
	TimingMark("player opened");
	fHelper->SetWatching(true);
	// only sound, a podcast say: its picture in place of the pictures
	if (!fPlayer->HasVideo()) {
		BString picture(fWorker->Cache());
		picture << "/" << PictureName(fPlayingId) << ".jpg";
		BBitmap* cover = Pictures::Load(picture.String());
		if (cover == NULL) {
			picture = Downloads::Folder();
			picture << "/.pictures/" << PictureName(fPlayingId) << ".jpg";
			cover = Pictures::Load(picture.String());
		}
		fPlayerView->SetCover(cover);
	} else
		fPlayerView->SetCover(NULL);
	fPlayerView->SetOpened(true);
	fPlayerView->SetOverlay(fPlayer->Overlay());
	if (fAskOverlay && fPlayer->Overlay() != NULL) {
		// asked once the video had time to show
		delete fOverlayAsker;
		BMessage ask(kMsgAskOverlay);
		fOverlayAsker = new BMessageRunner(BMessenger(this), &ask,
			4000000, 1);
	}
	fPlayerView->RefreshSubtitles();
	if (fFullScreen)
		_DirectSync();
	// a short: the file of the next one looked for now, for it to follow
	// at once
	MediaItem next;
	if (fPlayingShort && _ShortNear(fPlayingId, 1, next)) {
		fWanted = next.id;
		_PrefetchWanted();
	}
}


/*!	Esc while the video gets ready: the window is free to browse, the
	video goes on getting ready behind it, muted, and waits paused once it
	is (kMsgPlayerOpened), with a notification.
*/
void
CinemaWindow::_HidePlayer()
{
	if (!fPlayerShown || fPlayerHidden)
		return;
	fPlayerHidden = true;
	fHiddenVolume = fPlayer->Volume();
	fPlayer->SetVolume(0);
	if (fFullScreen)
		_DirectSync();
	_UpdateTopBar();
	fCards->SetVisibleItem(fPlayerReturn);
	fCard = fPlayerReturn;
	_FocusContent();
}


/*!	Its notification clicked: the video hidden while it got ready, in view
	and playing.
*/
void
CinemaWindow::_ShowHiddenPlayer()
{
	if (IsMinimized())
		Minimize(false);
	Activate();
	if (!fPlayerShown || !fPlayerHidden)
		return;
	fPlayerHidden = false;
	fPlayer->SetVolume(fHiddenVolume);
	fPlayerReturn = fCard;
	fCards->SetVisibleItem(3);
	fCard = 3;
	_UpdateTopBar();
	fPlayerView->MakeFocus(true);
	if (fPlayer->IsOpen()) {
		_PlayerOpened();
		fPlayer->SetPaused(false);
	}
}


/*!	A tab with the episodes of a podcast, from its feed; named after the
	podcast once its feed is read.
*/
void
CinemaWindow::_AddPodcast(const char* address)
{
	BString feed(address);
	feed.Trim();
	if (feed.IStartsWith("feed:"))
		feed.Remove(0, 5);
	if (feed.StartsWith("//"))
		feed.Prepend("https:");
	for (size_t i = 0; i < fCategories.size(); i++) {
		if (fCategories[i].provider == "podcast"
			&& fCategories[i].channel == feed) {
			_ShowCategory(i);
			return;
		}
	}
	Category category;
	// for now the name of the site: the podcast's once its feed is read
	BUrl url(feed.String(), true);
	category.name = url.Host();
	if (category.name.StartsWith("www."))
		category.name.Remove(0, 4);
	if (category.name.IsEmpty())
		category.name = B_TRANSLATE("Podcast");
	category.provider = "podcast";
	category.channel = feed;
	fCategories.push_back(category);
	SaveCategories(fCategories);
	fCategoryBar->SetCategories(fCategories);
	fHomeLoaded = false;
	_ShowCategory(fCategories.size() - 1);
}


/*!	Whether a command is in the PATH and can be run: a link left dangling
	by a package not activated is not.
*/
static bool
command_works(const char* name)
{
	const char* path = getenv("PATH");
	if (path == NULL)
		return false;
	BString paths(path);
	int32 start = 0;
	while (start <= paths.Length()) {
		int32 end = paths.FindFirst(':', start);
		if (end < 0)
			end = paths.Length();
		BString file(paths.String() + start, end - start);
		if (file.IsEmpty())
			file = ".";
		file << "/" << name;
		if (access(file.String(), X_OK) == 0)
			return true;
		start = end + 1;
	}
	return false;
}


/*!	The helper could not start: Python or yt-dlp missing, or broken. On
	Haiku pkgman installs them (cmd: names, whatever the version of Python
	is); on ARM there is no package of them, and the README says how.
*/
void
CinemaWindow::_OfferInstall()
{
	BString text(command_works("python3")
		? B_TRANSLATE("YouTube and the other sources need yt-dlp, which "
			"Python cannot find on this system.")
		: B_TRANSLATE("YouTube and the other sources need Python 3 and "
			"yt-dlp, which are missing or not working on this system."));
	// all of them collected for the catalogs, whatever the processor
	const char* armHow = B_TRANSLATE("Put the single-file yt-dlp in "
		"~/config/non-packaged/bin, as the README of Cinema says, then start "
		"Cinema again.");
	const char* question = B_TRANSLATE("Install them now? pkgman asks before "
		"it changes anything, in a Terminal window.");
	const char* install = B_TRANSLATE("Install");
	const char* notNow = B_TRANSLATE("Not now");
#if defined(__arm__) || defined(__aarch64__)
	(void)question;
	(void)install;
	(void)notNow;
	text << "\n\n" << armHow;
	(new BAlert(B_TRANSLATE_SYSTEM_NAME("Cinema"), text.String(),
		B_TRANSLATE("OK")))->Go(NULL);
#else
	(void)armHow;
	text << "\n\n" << question;
	BAlert* alert = new BAlert(B_TRANSLATE_SYSTEM_NAME("Cinema"),
		text.String(), install, notNow);
	// only if asked: Enter and Esc leave things as they are
	alert->SetShortcut(1, B_ESCAPE);
	BMessage* chosen = new BMessage(kMsgInstallHelper);
	chosen->AddString("packages", "cmd:python3 cmd:yt_dlp cmd:ffmpeg");
	alert->Go(new BInvoker(chosen, this));
#endif
}


/*!	pkgman in a Terminal, which stays open on what it says; once it is
	closed, the helper starts again.
*/
void
CinemaWindow::_Install(const char* packages)
{
	BString command("pkgman install ");
	command << packages << "; echo; echo 'Enter: back to Cinema'; read line";
	const char* arguments[] = { "/bin/sh", "-c", command.String(), NULL };
	team_id team = -1;
	if (be_roster->Launch("application/x-vnd.Haiku-Terminal", 3,
			arguments, &team) != B_OK || team < 0)
		return;
	BMessenger window(this);
	try {
		std::thread([team, window]() {
			team_info info;
			while (get_team_info(team, &info) == B_OK)
				snooze(500000);
			window.SendMessage(kMsgHelperInstalled);
		}).detach();
	} catch (...) {
		// no thread to wait with: the helper is tried again at once
		PostMessage(kMsgHelperInstalled);
	}
}


/*!	The + and - keys: the video of YouTube playing, a size more or less. */
void
CinemaWindow::_ChangeQuality(bool up)
{
	if (!fPlayerShown || fPlayingId.IsEmpty())
		return;
	if (fPlayingKind == "live" || _ProviderOf(fPlayingId) != "youtube"
		|| fPlayingAddress.ByteAt(0) == '/') {
		fPlayerView->SetNotice(
			B_TRANSLATE("This video comes in one quality only"), 3000000);
		return;
	}
	// being found again already
	if (fFinding.count(fPlayingId) > 0)
		return;
	// its size as YouTube names it: a 1280x536 film is 720p, from its
	// width, or + would ask for 720 and get the same one back
	PlayerStatistics stats;
	int32 current = fPlayer->Statistics(stats) && stats.height > 0
		? std::max(stats.height, stats.width * 9 / 16) : 360;
	static const int32 kSizes[] = { 360, 480, 720, 1080, 1440, 2160 };
	int32 wanted = 0;
	if (up) {
		// not above what the helper is let ask for: the screen and the
		// processor (VideoLimits.h)
		for (int32 size : kSizes) {
			if (size > current + 8) {
				if (size <= VideoHeightLimit())
					wanted = size;
				break;
			}
		}
	} else {
		for (int32 size : kSizes) {
			if (size < current - 8)
				wanted = size;
		}
	}
	if (wanted == 0) {
		fPlayerView->SetNotice(up ? B_TRANSLATE("The highest quality already")
			: B_TRANSLATE("The lowest quality already"), 3000000);
		return;
	}
	_FindAtHeight(wanted);
}


/*!	The video playing found again at that height, going on from where it is
	once found; it plays on meanwhile.
*/
void
CinemaWindow::_FindAtHeight(int32 height)
{
	BString notice(B_TRANSLATE("Changing to %height%p\xE2\x80\xA6"));
	BString number;
	number << height;
	notice.ReplaceFirst("%height%", number.String());
	fPlayerView->SetNotice(notice.String(), 0);
	_SavePosition();
	fOpenAt = fPlayer->Position();
	fLowered = fPlayingId;
	fStreams.erase(fPlayingId);
	fHelper->SetHeight(height);
	fWaiting = fPlayingId;
	fWaitingTitle = fPlayingTitle;
	_Find(fPlayingId);
}


/*!	The overlay as the settings want it, on the video playing too: its view
	gives up the key color first.
*/
void
CinemaWindow::_ApplyOverlay()
{
	int32 decision = _OverlayDecision();
	bool allowed = decision != 0;
	fAskOverlay = decision == 2;
	if (!fAskOverlay)
		fPlayerView->SetOverlayQuestion(NULL);
	// the view lets go of the overlay first, in every case: the player
	// may make another one and delete the one the view had
	if (fPlayer->Overlay() != NULL && allowed != fPlayer->IsOverlayAllowed())
		fPlayerView->ClearOverlay();
	else if (!allowed && fPlayer->Overlay() != NULL)
		fPlayerView->ClearOverlay();
	fPlayer->SetOverlayAllowed(allowed);
}


/*!	The graphics card, as its driver names it: "NVIDIA Tegra 2 (Tegra20 DC)".
*/
BString
CinemaWindow::_OverlayCard() const
{
	BScreen screen(const_cast<CinemaWindow*>(this));
	accelerant_device_info info;
	BString card;
	if (screen.GetDeviceInfo(&info) == B_OK) {
		card.SetTo(info.name, sizeof(info.name));
		BString chipset;
		chipset.SetTo(info.chipset, sizeof(info.chipset));
		if (!chipset.IsEmpty() && chipset != card)
			card << " (" << chipset << ")";
	}
	return card;
}


/*!	Whether to use the overlay: 1 yes, 0 no, 2 yes and ask whether the video
	shows. The screen cannot tell: the overlay is put over the picture as it
	goes out, after what app_server sees, and some drivers accept one and
	show only its key color.
*/
int32
CinemaWindow::_OverlayDecision() const
{
	// CINEMA_ASK_OVERLAY=1 asks on any card, to try the question
	const char* ask = getenv("CINEMA_ASK_OVERLAY");
	if (ask != NULL && strcmp(ask, "1") == 0)
		return 2;
	if (fSettings.overlayChoice == kOverlayAlways)
		return 1;
	if (fSettings.overlayChoice == kOverlayNever)
		return 0;
	BString card = _OverlayCard();
	for (const BString& failed : fSettings.overlayFails) {
		if (failed == card)
			return 0;
	}
	for (const BString& works : fSettings.overlayWorks) {
		if (works == card)
			return 1;
	}
	// the drivers seen to show it, and those seen not to
	static const char* kWorks[] = { "Tegra" };
	static const char* kFails[] = { NULL };
	for (const char* name : kWorks) {
		if (name != NULL && card.FindFirst(name) >= 0)
			return 1;
	}
	for (const char* name : kFails) {
		if (name != NULL && card.FindFirst(name) >= 0)
			return 0;
	}
#if defined(__arm__) || defined(__aarch64__)
	// a slow processor needs it, and the ARM boards have shown it
	return 1;
#else
	return card.IsEmpty() ? 0 : 2;
#endif
}


/*!	What was seen on this graphics card, for the next times. */
void
CinemaWindow::_RememberOverlay(bool works)
{
	BString card = _OverlayCard();
	if (card.IsEmpty())
		return;
	Settings saved = Settings::Load();
	for (std::vector<BString>* list : { &saved.overlayWorks,
			&saved.overlayFails }) {
		for (size_t i = 0; i < list->size(); i++) {
			if ((*list)[i] == card) {
				list->erase(list->begin() + i);
				break;
			}
		}
	}
	(works ? saved.overlayWorks : saved.overlayFails).push_back(card);
	saved.Save();
	fSettings.overlayWorks = saved.overlayWorks;
	fSettings.overlayFails = saved.overlayFails;
}


/*!	The head of the videos of a channel: what is known of it now; the rest
	comes with its videos.
*/
void
CinemaWindow::_SetChannelHeader(const char* name, const char* id,
	const char* provider)
{
	BString source(provider != NULL && provider[0] != '\0' ? provider
		: fProvider.String());
	// the channels of people and podcasts: not TV lists, folders or the
	// favorites
	if ((source != "youtube" && source != "peertube" && source != "archive"
			&& source != "podcast")
		|| strcmp(id, "series") == 0 || id[0] == ':') {
		fGrid->ClearChannelHeader();
		return;
	}
	ChannelHeader header;
	if (fGrid->HasChannelHeader() && fGrid->Header().id == id)
		header = fGrid->Header();
	header.provider = source;
	header.id = id;
	if (header.name.IsEmpty() || header.id != fGrid->Header().id)
		header.name = name;
	MediaItem channel;
	channel.provider = source;
	channel.channelId = id;
	header.followed = _Followed(channel);
	header.favorite = Favorites::Has(id);
	fGrid->SetChannelHeader(header);
}


/*!	1 when the channel of the item is one of the tabs, 0 when it is not, -1
	when it has none that can be one (a file of the library, TV).
*/
int32
CinemaWindow::_Followed(const MediaItem& item) const
{
	if (item.channelId.IsEmpty() || item.provider == "library"
		|| item.provider == "local" || item.kind == "live")
		return -1;
	for (const Category& category : fCategories) {
		if (category.channel == item.channelId)
			return 1;
	}
	return 0;
}


void
CinemaWindow::_HomeChanged()
{
	// the buttons of the page and of the channel shown follow the tabs
	if (fGrid->HasChannelHeader()) {
		ChannelHeader header = fGrid->Header();
		MediaItem channel;
		channel.provider = header.provider;
		channel.channelId = header.id;
		int32 followed = _Followed(channel);
		if (followed != header.followed) {
			header.followed = followed;
			fGrid->SetChannelHeader(header);
		}
	}
	if (fDetailsShown) {
		MediaItem shown = fDetail->Item();
		fDetail->SetFollowed(shown.channelId.String(), _Followed(shown));
	}
	fHomeLoaded = false;
	fHomeRequests.clear();
	fHomeQueue.clear();
	// fHomeRunning stays: the searches asked before still run, and free
	// their place when they answer (two at a time, not four)
	if (fCard == 2 && !fDetailsShown)
		_ShowHome();
	else if (fDetailsShown && fDetailsReturn == 2)
		fHomeStale = true;
}


void
CinemaWindow::_RemoveCategory(int32 index)
{
	if (index < 0 || index >= (int32)fCategories.size())
		return;
	fCategories.erase(fCategories.begin() + index);
	SaveCategories(fCategories);

	// what is shown stays: only the tab goes
	int32 selected = fCategoryBar->Selected();
	int32 tab = fCategoryBar->CategoryTab(index);
	fCategoryBar->SetCategories(fCategories);
	if (selected == tab)
		fCategoryBar->SetSelected(-1);
	else if (selected > tab)
		fCategoryBar->SetSelected(selected - 1);
	_HomeChanged();
}


std::vector<MediaItem>
CinemaWindow::_Videos(BMessage* message)
{
	std::map<BString, Positions::Position> positions = Positions::All();
	std::vector<MediaItem> videos;
	const char* id;
	for (int32 i = 0; message->FindString("id", i, &id) == B_OK; i++) {
		MediaItem video;
		video.id = id;
		video.provider = message->GetString("provider", i, fProvider);
		video.kind = message->GetString("kind", i, "video");
		video.title = message->GetString("title", i, "");
		video.description = message->GetString("description", i, "");
		video.duration = message->GetInt32("duration", i, 0);
		video.channel = message->GetString("channel", i, "");
		video.channelId = message->GetString("channel id", i, "");
		video.year = message->GetInt32("year", i, 0);
		video.date = message->GetString("date", i, "");
		video.views = message->GetInt64("views", i, 0);
		video.rating = message->GetDouble("rating", i, 0);
		video.poster = message->GetString("poster", i, "");
		video.thumbnail = message->GetString("thumbnail", i, "");
		video.shortVideo = message->GetBool("short", i, false);
		fItemProviders[video.id] = video.provider;
		auto position = positions.find(video.id);
		if (position != positions.end()) {
			video.watched = position->second.watched;
			if (position->second.duration > 0)
				video.resume = (int32)(position->second.position * 1000
					/ position->second.duration);
		}
		if (!video.channelId.IsEmpty())
			fChannelProviders[video.channelId] = video.provider;
		video.downloaded = fDownloaded.count(video.id) > 0;
		video.favorite = Favorites::Has(video.id);
		auto downloading = fDownloading.find(video.id);
		if (downloading != fDownloading.end())
			video.progress = downloading->second.GetInt32("percent", 0);
		video.picture = NULL;
		videos.push_back(video);
	}
	return videos;
}


void
CinemaWindow::_Thumbnails(const std::vector<MediaItem>& videos,
	int32 generation, float largest)
{
	BMessage thumbnails(kMsgThumbnails);
	thumbnails.AddInt32("generation", generation);
	thumbnails.AddFloat("largest", largest);
	for (const MediaItem& video : videos) {
		thumbnails.AddString("id", video.id);
		thumbnails.AddString("url", video.thumbnail);
	}
	fWorker->PostMessage(&thumbnails);
}


void
CinemaWindow::_ShowResults(BMessage* message)
{
	const char* aboutName;
	if (fGrid->HasChannelHeader()
		&& message->FindString("about name", &aboutName) == B_OK) {
		ChannelHeader header = fGrid->Header();
		if (aboutName[0] != '\0')
			header.name = aboutName;
		header.handle = message->GetString("about handle", "");
		header.followers = message->GetInt64("about followers", 0);
		header.description = message->GetString("about description", "");
		header.avatarUrl = message->GetString("about avatar", "");
		fGrid->SetChannelHeader(header);
		// a podcast's tab, named after the site until now: its own name
		int32 index = fCategoryBar->Selected() - fCategoryBar->CategoryTab(0);
		if (fChannelId.IsEmpty() && aboutName[0] != '\0' && index >= 0
			&& index < (int32)fCategories.size()
			&& fCategories[index].provider == "podcast"
			&& fCategories[index].name != aboutName) {
			fCategories[index].name = aboutName;
			SaveCategories(fCategories);
			fCategoryBar->SetCategories(fCategories);
			fCategoryBar->SetSelected(fCategoryBar->CategoryTab(index));
			fHomeLoaded = false;
		}
		if (!header.avatarUrl.IsEmpty()) {
			BMessage fetch(kMsgFetchPicture);
			fetch.AddString("id", BString("avatar:") << header.id);
			fetch.AddString("url", header.avatarUrl);
			fWorker->PostMessage(&fetch);
		}
	}
	std::vector<MediaItem> videos = _Videos(message);
	if (videos.empty()) {
		fGrid->SetMessage(B_TRANSLATE("No videos found"));
		return;
	}
	fGrid->SetVideos(videos);
	_Thumbnails(videos, fGeneration);

	// the first one is chosen already, or, in the episodes of a series,
	// the next one to watch
	fWanted = videos[0].id;
	if (fChannelId.StartsWith("series:")) {
		for (const MediaItem& video : videos) {
			if (!video.watched) {
				fWanted = video.id;
				fGrid->Select(video.id);
				break;
			}
		}
	}
	_PrefetchWanted();
}


void
CinemaWindow::_ShowHome()
{
	_CloseDetails();
	fCategoryBar->SetSelected(fCategoryBar->HomeIndex());
	fChannelId = "";
	if (!fHomeLoaded)
		_LoadHome();
	fCards->SetVisibleItem(2);
	fCard = 2;
	fHome->MakeFirstFocus();
}


void
CinemaWindow::_FocusCategoryBar()
{
	fCategoryBar->FocusSelected();
}


void
CinemaWindow::_FocusContent()
{
	if (fPlayerShown && !fPlayerHidden) {
		fPlayerView->MakeFocus(true);
		return;
	}
	if (fDetailsShown) {
		fDetail->MakeFocus(true);
		return;
	}
	if (fCard == 2) {
		fHome->MakeLastFocus();
		return;
	}
	fGrid->MakeFocus(true);
}


void
CinemaWindow::_ToggleCategoryFocus()
{
	if (fCategoryBar->IsFocus())
		_FocusContent();
	else
		_FocusCategoryBar();
}


/*!	While a video plays, the screen saver does not start: Haiku has no way
	to hold it, and like MediaPlayer the pointer is put back where it is,
	which the input server takes for a move. Not while a button is down
	(a drag), the window hidden or minimized, or the sound alone plays.
*/
void
CinemaWindow::_KeepScreenAwake()
{
	if (!fPlayerShown || fPlayerHidden || fPlayer->IsPaused()
		|| !fPlayer->HasVideo() || IsHidden() || IsMinimized())
		return;
	BPoint where;
	uint32 buttons;
	fPlayerView->GetMouse(&where, &buttons, false);
	if (buttons != 0)
		return;
	fPlayerView->ConvertToScreen(&where);
	set_mouse_position((int32)where.x, (int32)where.y);
}


static void
invalidate_all(BView* view)
{
	view->Invalidate();
	for (int32 i = 0; i < view->CountChildren(); i++)
		invalidate_all(view->ChildAt(i));
}


/*!	The words of the window in the language now preferred (the catalog is
	loaded again by the application): the tabs, whose examples are named
	in it, the button and the title; all that is drawn is drawn again. The
	home and the tab shown are asked for again by the caller.
*/
void
CinemaWindow::_Retranslate()
{
	SetTitle(B_TRANSLATE_SYSTEM_NAME("Cinema"));
	fSearchButton->SetLabel(B_TRANSLATE("Search"));
	int32 selected = fCategoryBar->Selected();
	std::vector<Category> categories = LoadCategories();
	if (categories.size() == fCategories.size()) {
		// only the names and searches of the examples change: what Cinema
		// learned of the others (a podcast's title) is kept
		for (size_t i = 0; i < categories.size(); i++) {
			if (categories[i].channel == fCategories[i].channel
				&& categories[i].provider == fCategories[i].provider) {
				fCategories[i].name = categories[i].name;
				if (!fCategories[i].IsChannel())
					fCategories[i].query = categories[i].query;
			}
		}
		fCategoryBar->SetCategories(fCategories);
		if (selected >= 0)
			fCategoryBar->SetSelected(selected);
	}
	for (int32 i = 0; i < CountChildren(); i++)
		invalidate_all(ChildAt(i));
}


void
CinemaWindow::_LoadHome()
{
	TimingMark("home asked");
	fHomeStale = false;
	fHomeRequests.clear();
	fCategoryShelves.clear();
	fHomeQueue.clear();
	// fHomeRunning stays, as in _HomeChanged()
	std::vector<ShelfSpec> shelves;

	std::vector<MediaItem> history = History::Load(fWorker->Cache(),
		(int32)fHome->ShelfPictures());
	if (!history.empty()) {
		ShelfSpec spec;
		spec.title = B_TRANSLATE("Continue watching");
		spec.videos = history;
		shelves.push_back(spec);
	}

	fDownloaded.clear();
	// the latest on the shelf, with their pictures: all of them would hold
	// the window on a slow machine with many files
	static const int32 kShelfDownloads = 24;
	std::vector<MediaItem> downloads = Downloads::Load(&fDownloaded,
		(int32)fHome->ShelfPictures());
	if (downloads.size() > (size_t)kShelfDownloads)
		downloads.resize(kShelfDownloads);
	if (!downloads.empty()) {
		ShelfSpec spec;
		spec.title = B_TRANSLATE("Downloaded");
		spec.seeAll = BMessage(kMsgShowDownloads);
		spec.videos = downloads;
		shelves.push_back(spec);
	}

	for (size_t i = 0; i < fCategories.size(); i++) {
		ShelfSpec spec;
		spec.title = fCategories[i].name;
		BMessage seeAll(kMsgCategory);
		seeAll.AddInt32("index", i);
		spec.seeAll = seeAll;
		spec.message = B_TRANSLATE("Looking for the videos"
			B_UTF8_ELLIPSIS);
		// a search: the order of its videos chosen after its title
		if (!fCategories[i].IsChannel()) {
			spec.category = i;
			spec.order = fCategories[i].order;
			// the news: the newest first unless the most viewed are
			// chosen
			if (fCategories[i].news) {
				spec.unchosen = "newest";
				if (spec.order != "popular")
					spec.order = "newest";
			}
		}
		int32 shelf = shelves.size();
		fCategoryShelves[i] = shelf;
		shelves.push_back(spec);
		int32 generation = --fHomeGeneration;
		fHomeRequests[generation] = shelf;
		fHomeQueue.push_back({generation, shelf, (int32)i});
	}

	if (shelves.empty())
		fHome->SetMessage(B_TRANSLATE("Type what to look for at the top "
			"right"));
	else
		fHome->SetShelves(shelves);
	fHomeLoaded = true;
	// after the messages already come: a video Cinema was opened with
	// is asked first
	if (!fHomeGoOnAsked) {
		fHomeGoOnAsked = true;
		BMessage goOn(kMsgHomeGoOn);
		goOn.AddBool("first", true);
		PostMessage(&goOn);
	}
}


/*!	The shelves are filled a few at a time: a search costs a yt-dlp, and
	they would all run together otherwise.
*/
void
CinemaWindow::_StartHomeRequests()
{
	static const int32 kAtOnce = 2;
	// a video being found or opened goes first: on a slow machine the
	// searches of the shelves, their answers and pictures took the
	// processor it needed, three times as long to play (Cinema opened
	// with an address); not for long, though
	static const bigtime_t kVideoFirst = 3000000;
	static const bigtime_t kMostHeld = 10000000;
	bigtime_t now = system_time();
	bool opening = !fWaiting.IsEmpty() || now - fVideoStarted < kVideoFirst;
	if (opening && !fHomeQueue.empty()) {
		if (fHomeHeldSince == 0)
			fHomeHeldSince = now;
		if (now - fHomeHeldSince < kMostHeld) {
			if (!fHomeGoOnAsked) {
				fHomeGoOnAsked = true;
				BMessage goOn(kMsgHomeGoOn);
				BMessageRunner::StartSending(BMessenger(this), &goOn, 500000,
					1);
			}
			return;
		}
	}
	if (!opening)
		fHomeHeldSince = 0;
	while ((int32)fHomeRunning.size() < kAtOnce && !fHomeQueue.empty()) {
		HomeRequest request = fHomeQueue.front();
		fHomeQueue.pop_front();
		if (fHomeRequests.find(request.generation) == fHomeRequests.end()
			|| request.category < 0
			|| request.category >= (int32)fCategories.size())
			continue;
		const Category& category = fCategories[request.category];
		BString news = category.news
		? _NewsChannel(category.order) : BString();
		if (!news.IsEmpty())
			fHelper->Channel(request.generation, kResultCount, news,
				"youtube");
		else if (category.IsChannel())
			fHelper->Channel(request.generation, kResultCount,
				category.channel, category.provider.String());
		else
			fHelper->Search(request.generation, kResultCount,
				category.query, category.provider.String(),
				category.SearchOrder().String());
		fHomeRunning.insert(request.generation);
	}
}


void
CinemaWindow::_HomeResults(BMessage* message, int32 shelf)
{
	BString which;
	which << shelf;
	TimingMark("home shelf", which.String());
	std::vector<MediaItem> videos = _Videos(message);
	if (videos.empty())
		fHome->SetShelfMessage(shelf, B_TRANSLATE("No videos found"));
	else {
		fHome->SetShelfVideos(shelf, videos);
		// only the pictures the shelf shows
		std::vector<MediaItem> shown(videos.begin(), videos.begin()
			+ std::min(videos.size(), fHome->ShelfPictures()));
		_Thumbnails(shown, message->GetInt32("generation", -1),
			Pictures::kShelf);
	}
	_StartHomeRequests();
}


void
CinemaWindow::_HomeFailed(BMessage* message, int32 shelf)
{
	// not always YouTube: a podcast, a server of the home network, TV
	fHome->SetShelfMessage(shelf, B_TRANSLATE("The videos did not come: is "
		"the network on?"));
	(void)message;
	_StartHomeRequests();
}


/*!	The page of one video: what the grid already knows, while the helper
	looks for the rest.
*/
void
CinemaWindow::_ShowDetails(BMessage* message)
{
	MediaItem item;
	item.provider = message->GetString("provider", fProvider);
	item.kind = message->GetString("kind", "video");
	item.id = message->GetString("id", "");
	fItemProviders[item.id] = item.provider;
	item.title = message->GetString("title", "");
	item.description = message->GetString("description", "");
	item.channel = message->GetString("channel", "");
	item.channelId = message->GetString("channel id", "");
	item.duration = message->GetInt32("duration", 0);
	item.year = message->GetInt32("year", 0);
	item.date = message->GetString("date", "");
	item.views = message->GetInt64("views", 0);
	item.rating = message->GetDouble("rating", 0);
	item.poster = message->GetString("poster", "");
	item.thumbnail = message->GetString("thumbnail", "");
	item.path = message->GetString("path", "");
	item.downloaded = message->GetBool("downloaded", false);
	item.progress = message->GetInt32("progress", -1);
	item.picture = NULL;
	item.favorite = Favorites::Has(item.id.String());
	// its file, for the Trash and to play it without the network
	auto file = fDownloaded.find(item.id);
	if (item.path.IsEmpty() && file != fDownloaded.end()
		&& BEntry(file->second.String()).Exists()) {
		item.path = file->second;
		item.downloaded = true;
	}
	if (item.id.IsEmpty())
		return;

	if (!fDetailsShown)
		fDetailsReturn = fCard;
	fDetailsId = item.id;
	fDetailsShown = true;
	fDetail->SetItem(item);
	fDetail->SetFollowed(item.channelId.String(), _Followed(item));
	fDetail->SetLoading(true);

	// the small picture at once, while the big one is on its way
	BString path(fWorker->Cache());
	path << "/" << PictureName(item.id) << ".jpg";
	if (BEntry(path.String()).Exists())
		fDetail->SetPicture(Pictures::Load(path.String(),
			Pictures::kDetail));

	fCards->SetVisibleItem(1);
	fCard = 1;
	fDetail->MakeFocus(true);
	fHelper->Details(item.provider.String(), item.id.String(),
		item.kind.String());

	// its page open, it is likely played next: its file looked for now
	if (!item.downloaded && item.path.IsEmpty() && item.kind != "channel"
		&& !_ShowingDownloads()) {
		fWanted = item.id;
		delete fPrefetchRunner;
		fPrefetchRunner = NULL;
		_PrefetchWanted();
	}
}


/*!	What the helper found about the video on the detail page: the rest of
	its description, when it was published, its big picture.
*/
void
CinemaWindow::_Details(BMessage* message)
{
	BString id = message->GetString("id", "");
	if (!fDetailsShown || id != fDetailsId)
		return;
	if (!message->GetBool("found", false)) {
		fDetail->SetLoading(false);
		return;
	}

	MediaItem item = fDetail->Item();
	item.title = message->GetString("title", item.title);
	item.description = message->GetString("description", item.description);
	item.channel = message->GetString("channel", item.channel);
	item.channelId = message->GetString("channel id", item.channelId);
	item.duration = message->GetInt32("duration", item.duration);
	item.year = message->GetInt32("year", item.year);
	item.date = message->GetString("date", item.date);
	item.views = message->GetInt64("views", item.views);
	item.rating = message->GetDouble("rating", item.rating);
	item.poster = message->GetString("poster", item.poster);
	item.thumbnail = message->GetString("thumbnail", item.thumbnail);
	fDetail->SetItem(item);
	fDetail->SetFollowed(item.channelId.String(), _Followed(item));
	fDetail->SetLoading(false);

	if (!item.poster.IsEmpty()) {
		BMessage fetch(kMsgFetchPicture);
		fetch.AddString("id", item.id);
		fetch.AddString("url", item.poster);
		fWorker->PostMessage(&fetch);
	}
}


void
CinemaWindow::_Picture(BMessage* message)
{
	BString id = message->GetString("id", "");
	if (id.StartsWith("avatar:")) {
		if (fGrid->HasChannelHeader()
			&& id == BString("avatar:") << fGrid->Header().id) {
			fGrid->SetChannelAvatar(Pictures::Load(
				message->GetString("path", ""), S(96)));
		}
		return;
	}
	if (!fDetailsShown || id != fDetailsId)
		return;
	BBitmap* picture = Pictures::Load(message->GetString("path", ""),
		Pictures::kDetail);
	if (picture != NULL)
		fDetail->SetPicture(picture);
}


void
CinemaWindow::_CloseDetails()
{
	if (!fDetailsShown)
		return;
	fDetailsShown = false;
	fCards->SetVisibleItem(fDetailsReturn);
	fCard = fDetailsReturn;
	fDetail->SetItem(MediaItem());
	if (fDetailsReturn == 2 && fHomeStale)
		_LoadHome();
	if (fDetailsReturn == 2) {
		if (!fHome->MoveFocus(fDetailsId.String(), 0))
			fHome->MakeFirstFocus();
	} else
		fGrid->MakeFocus(true);
	fDetailsId = "";
}


bool
CinemaWindow::_Ready(const BString& id) const
{
	auto found = fStreams.find(id);
	return found != fStreams.end()
		&& system_time() - found->second.found < kStreamLifetime;
}


void
CinemaWindow::_Find(const BString& id, bool ahead)
{
	if (fFinding.count(id) != 0)
		return;
	fFinding.insert(id);
	if (ahead)
		fFindingAhead.insert(id);
	TimingMark("find", id.String());
	fHelper->Find(id.String(), _ProviderOf(id).String(), ahead);
}


/*!	The server of an address (of the picture of a pair: the first one in
	it) looked up in a thread of its own, for the lookups of this process
	to find it known.
*/
void
CinemaWindow::_WarmHost(const BString& url)
{
	int32 scheme = url.FindFirst("://");
	if (scheme < 0)
		return;
	BString host;
	url.CopyInto(host, scheme + 3, url.Length() - scheme - 3);
	int32 end = host.FindFirst('/');
	if (end >= 0)
		host.Truncate(end);
	int32 colon = host.FindFirst(':');
	if (colon >= 0)
		host.Truncate(colon);
	if (host.IsEmpty() || host == "localhost" || host.ByteAt(0) == '[')
		return;
	std::string name(host.String());
	try {
		std::thread([name]() {
			struct addrinfo hints = {};
			hints.ai_socktype = SOCK_STREAM;
			struct addrinfo* found = NULL;
			if (getaddrinfo(name.c_str(), NULL, &hints, &found) == 0
				&& found != NULL)
				freeaddrinfo(found);
		}).detach();
	} catch (...) {
	}
}


/*!	Looks for the file of the chosen video ahead, one at a time, so that it
	plays as soon as it is clicked.
*/
void
CinemaWindow::_PrefetchWanted()
{
	// not a torrent: it is found only once it downloads, which a look at
	// it does not start
	if (fWanted.IsEmpty() || _Ready(fWanted) || !fFinding.empty()
		|| fDownloaded.count(fWanted) > 0 || _ProviderOf(fWanted) == "torrent")
		return;
	_Find(fWanted, true);
}


void
CinemaWindow::_Play(const char* url, const char* title, const char* id)
{
	// a video still being looked for is not wanted any more: its address
	// would close this one when it comes
	if (!fWaiting.IsEmpty()) {
		fWaiting = "";
		fGrid->SetBusy(NULL);
		fHome->ClearBusy();
	}
	if (!fSettings.playInCinema) {
		_PlayInMediaPlayer(url, title);
		return;
	}
	// in the window, from where it was left
	_OpenPlayer(url, title, id != NULL && id[0] != '\0' ? id : url);
}


void
CinemaWindow::_PlayInMediaPlayer(const char* address, const char* title,
	bool followed)
{
	// a live stream as it is: MediaPlayer opens it by itself
	BString url = LiveAddress::Url(address);
	// YouTube's addresses redirect, which MediaPlayer does not follow: the
	// worker follows them first
	if (!followed && url.FindFirst(".googlevideo.com/") >= 0) {
		BMessage follow(kMsgFollow);
		follow.AddString("title", title);
		follow.AddString("url", url);
		fWorker->PostMessage(&follow);
		return;
	}
	const char* argv[] = { url.String() };
	status_t status = be_roster->Launch(kMediaPlayer, 1, argv);
	if (status != B_OK && status != B_ALREADY_RUNNING) {
		BString text(B_TRANSLATE("MediaPlayer could not be started: %error%"));
		text.ReplaceFirst("%error%", strerror(status));
		(new BAlert(title, text.String(), B_TRANSLATE("OK")))->Go(NULL);
	}
}


BHandler*
CinemaWindow::ResolveSpecifier(BMessage* message, int32 index,
	BMessage* specifier, int32 what, const char* property)
{
	if (what == B_DIRECT_SPECIFIER && is_cinema_property(property))
		return this;
	return CINEMA_WINDOW_BASE::ResolveSpecifier(message, index, specifier, what,
		property);
}


/*!	The downloads as JSON, for scripting: what Pippo's assistant reads to
	put them in order.
*/
BString
CinemaWindow::_DownloadsJson()
{
	std::map<BString, BString> files;
	std::vector<MediaItem> saved = Downloads::Load(&files, 0);
	Json list = Json::MakeArray();
	for (const MediaItem& item : saved) {
		Json video = Json::MakeObject();
		video.Set("path", item.path.String());
		video.Set("id", item.id.String());
		video.Set("provider", item.provider.String());
		video.Set("kind", item.kind.String());
		video.Set("title", item.title.String());
		video.Set("channel", item.channel.String());
		video.Set("duration", (int)item.duration);
		off_t size = 0;
		BEntry(item.path.String()).GetSize(&size);
		video.Set("size", (double)size);
		auto upload = fUploads.find(item.path);
		video.Set("uploading", upload != fUploads.end()
			? (int)upload->second.GetInt32("percent", 0) : -1);
		list.Add(video);
	}
	return BString(list.ToString().c_str());
}


/*!	A download renamed or moved, its attributes with it (same volume):
	"to" a new path, or a folder ending with /, relative to ~/Cinema if it
	does not start with /. Its folders are made; nothing is overwritten.
*/
status_t
CinemaWindow::_MoveDownload(const char* from, const char* to, BString& moved,
	BString& error)
{
	BString source(from);
	std::map<BString, BString> files;
	Downloads::Load(&files, 0);
	BString id;
	for (const auto& file : files) {
		if (file.second == source)
			id = file.first;
	}
	if (id.IsEmpty()) {
		error = "not a download of Cinema";
		return B_BAD_VALUE;
	}
	if (fUploads.find(source) != fUploads.end()) {
		error = "being copied to the network folder";
		return B_BUSY;
	}
	BString target(to);
	target.Trim();
	if (target.IsEmpty()) {
		error = "no \"to\"";
		return B_BAD_VALUE;
	}
	if (target.ByteAt(0) != '/') {
		BString base(Downloads::Folder());
		base << "/" << target;
		target = base;
	}
	BEntry existing(target.String());
	if (target.EndsWith("/") || existing.IsDirectory()) {
		if (!target.EndsWith("/"))
			target << "/";
		target << BPath(source.String()).Leaf();
	}
	// its folder made first: a path is made normal only when its folders
	// are there
	int32 slash = target.FindLast('/');
	if (slash > 0) {
		BString folder(target.String(), slash);
		create_directory(folder.String(), 0755);
	}
	BPath path(target.String(), NULL, true);
	if (path.InitCheck() != B_OK) {
		error = "a bad path";
		return B_BAD_VALUE;
	}
	if (BEntry(path.Path()).Exists()) {
		error = "something is there already";
		return B_FILE_EXISTS;
	}
	BPath parent;
	path.GetParent(&parent);
	status_t status = create_directory(parent.Path(), 0755);
	if (status != B_OK) {
		error = strerror(status);
		return status;
	}
	BEntry entry(source.String());
	BDirectory folder(parent.Path());
	status = entry.MoveTo(&folder, path.Leaf());
	if (status != B_OK) {
		error = strerror(status);
		return status;
	}
	moved = path.Path();
	if (fPlayerShown && fPlayingAddress == source)
		fPlayingAddress = moved;
	fDownloaded[id] = moved;
	fHomeLoaded = false;
	if (_ShowingDownloads())
		_ShowDownloads();
	return B_OK;
}


/*!	A scripting message for the properties of Cinema (Scripting.h): true
	if it was one, answered.
*/
bool
CinemaWindow::_Scripting(BMessage* message)
{
	BMessage specifier;
	int32 index;
	int32 what;
	const char* property;
	if (message->GetCurrentSpecifier(&index, &specifier, &what, &property)
			!= B_OK || !is_cinema_property(property))
		return false;

	BMessage reply(B_REPLY);
	status_t status = B_OK;
	BString result;
	BString error;
	BString name(property);
	BString value;
	message->FindString("data", &value);
	Json arguments = Json::Parse(value.String());

	if (message->what == B_GET_PROPERTY && name == "Downloads")
		result = _DownloadsJson();
	else if (message->what == B_GET_PROPERTY && name == "NetworkFolder") {
		fSettings = Settings::Load();
		result = fSettings.networkFolder;
	} else if (message->what == B_SET_PROPERTY && name == "Move") {
		BString moved;
		status = _MoveDownload(arguments.GetString("path").c_str(),
			arguments.GetString("to").c_str(), moved, error);
		if (status == B_OK) {
			Json answer = Json::MakeObject();
			answer.Set("path", moved.String());
			result = answer.ToString().c_str();
		}
	} else if (message->what == B_SET_PROPERTY && name == "Upload") {
		// a path alone, or {"path", "move"}
		BString path = arguments.IsObject()
			? BString(arguments.GetString("path").c_str()) : value;
		std::map<BString, BString> files;
		Downloads::Load(&files, 0);
		BString id;
		for (const auto& file : files) {
			if (file.second == path)
				id = file.first;
		}
		fSettings = Settings::Load();
		if (id.IsEmpty()) {
			status = B_BAD_VALUE;
			error = "not a download of Cinema";
		} else if (fSettings.networkFolder.IsEmpty()) {
			status = B_NO_INIT;
			error = "no network folder in the settings";
		} else {
			BString title;
			BNode(path.String()).ReadAttrString("Media:Title", &title);
			BMessage upload(kMsgUpload);
			upload.AddString("id", id);
			upload.AddString("path", path);
			upload.AddString("title", title.IsEmpty()
				? BPath(path.String()).Leaf() : title.String());
			upload.AddBool("move", arguments.GetBool("move", false));
			_Upload(&upload);
			result = "{\"started\": true}";
		}
	} else if (message->what == B_EXECUTE_PROPERTY && name == "Organize") {
		PostMessage(kMsgOrganizeAll);
		result = "{\"started\": true}";
	} else if (message->what == B_EXECUTE_PROPERTY && name == "Rescan") {
		fHomeLoaded = false;
		if (_ShowingDownloads())
			_ShowDownloads();
		result = "{\"ok\": true}";
	} else {
		status = B_BAD_SCRIPT_SYNTAX;
		error = "not something Cinema does with it";
	}

	if (status == B_OK)
		reply.AddString("result", result);
	else {
		reply.what = B_MESSAGE_NOT_UNDERSTOOD;
		reply.AddInt32("error", status);
		reply.AddString("message", error);
	}
	message->SendReply(&reply);
	return true;
}


void
CinemaWindow::MessageReceived(BMessage* message)
{
	if ((message->what == B_GET_PROPERTY || message->what == B_SET_PROPERTY
			|| message->what == B_EXECUTE_PROPERTY)
		&& _Scripting(message))
		return;
	switch (message->what) {
		case kMsgFullScreen:
			_SetFullScreen(!fFullScreen);
			break;

		case kMsgFocusContent:
			_FocusContent();
			break;

		case kMsgHome:
			_ShowHome();
			break;
		case kMsgShelfMove:
			fHome->MoveFocus(message->GetString("id", ""),
				message->GetInt32("delta", 0));
			break;
		case kMsgShelfFocus:
			fHome->RememberFocus();
			fHome->Invalidate();
			break;
		case kMsgCategory:
			_ShowCategory(message->GetInt32("index", -1));
			break;
		case kMsgChannel:
			_ShowChannel(message->GetString("channel", ""),
				message->GetString("channel id", ""));
			break;
		case kMsgPlayerStruggling:
		{
			// of a video closed since: nothing to do with this one
			if (message->GetInt32("session", -1) != fPlayer->Session())
				break;
			_LowerQuality(message->GetInt32("height", 0));
			break;
		}
		case kMsgAddTorrent:
			_AddTorrent(message->GetString("source", ""));
			break;
		case kMsgHelperRest:
		{
			// nothing of the helper used for five minutes: no video it serves
			// open or hidden (the relay, a torrent; a pair of YouTube is
			// the player's own), none got ready, nothing sent or downloaded
			bool serving = (fPlayerShown || fPlayerHidden)
				&& (fPlayingAddress.StartsWith("http://127.0.0.1:")
					|| fPlayingAddress.StartsWith("http://localhost:"));
			bool busy = serving || !fFinding.empty() || !fUploads.empty();
			for (const auto& download : fDownloading) {
				BString state = download.second.GetString("state", "");
				if (state != kDownloadQueued && state != kDownloadPaused)
					busy = true;
			}
			if (!busy && fHelper->Quiet() > 5 * 60 * 1000000LL)
				fHelper->Rest();
			break;
		}
		case kMsgLanguagesChanged:
		{
			// the helper writes in them from now on; what is shown is asked
			// for again
			fHelper->SetLanguages();
			_Retranslate();
			fHomeLoaded = false;
			if (fCard == 2)
				_LoadHome();
			int32 index = fCategoryBar->Selected() - fCategoryBar->CategoryTab(0);
			if (fCard == 0 && fChannelId.IsEmpty() && index >= 0
				&& index < (int32)fCategories.size())
				_ShowCategory(index);
			break;
		}
		case kMsgCategoryShorts:
			_SetCategoryShorts(message->GetInt32("index", -1),
				message->GetBool("shorts", false));
			break;
		case kMsgCategoryOrder:
			_SetCategoryOrder(message->GetInt32("index", -1),
				message->GetString("order", ""));
			break;
		case kMsgAddPodcast:
			if (IsMinimized())
				Minimize(false);
			Activate();
			_AddPodcast(message->GetString("address", ""));
			break;
		case kMsgWatchTorrent:
			if (message->GetInt32("which", 1) == 0) {
				BMessage play(*message);
				play.what = kMsgPlay;
				play.RemoveName("which");
				PostMessage(&play);
			}
			break;
		case kMsgChangeQuality:
			_ChangeQuality(message->GetBool("up", true));
			break;
		case kMsgToggleOverlay:
		{
			// the O key: the overlay used shows nothing, or the one not used
			// is wanted; kept for this graphics card, in the automatic way
			bool works = !fPlayer->IsOverlayAllowed();
			_RememberOverlay(works);
			if (fSettings.overlayChoice != kOverlayAutomatic) {
				Settings saved = Settings::Load();
				saved.overlayChoice = kOverlayAutomatic;
				saved.Save();
				fSettings.overlayChoice = kOverlayAutomatic;
			}
			_ApplyOverlay();
			break;
		}
		case kMsgAskOverlay:
			// a few seconds of the overlay: is the video there?
			if (fAskOverlay && fPlayerShown && fPlayer->Overlay() != NULL)
				fPlayerView->SetOverlayQuestion(_OverlayCard().String());
			break;
		case kMsgOverlayAnswer:
			_RememberOverlay(message->GetBool("works", true));
			fPlayerView->SetOverlayQuestion(NULL);
			_ApplyOverlay();
			break;
		case kMsgFollowChannel:
		{
			BString id = message->GetString("channel id", "");
			if (message->GetBool("follow", true)) {
				const char* provider = message->GetString("provider", "");
				if (provider[0] != '\0')
					fChannelProviders[id] = provider;
				_AddChannel(message->GetString("channel", ""), id.String());
			} else {
				for (size_t i = 0; i < fCategories.size(); i++) {
					if (fCategories[i].channel == id) {
						_RemoveCategory(i);
						break;
					}
				}
			}
			break;
		}
		case kMsgAddChannel:
			// the one given, or the one shown
			_AddChannel(message->GetString("channel", fChannelName),
				message->GetString("channel id", fChannelId));
			break;
		case kMsgRemoveCategory:
			_RemoveCategory(message->GetInt32("index", -1));
			break;
		case kMsgSearchField:
		{
			BString query(fSearchField->Text());
			query.Trim();
			if (query.IsEmpty())
				break;
			// a torrent to download rather than something to look for
			if (query.StartsWith("magnet:")
				|| (query.IStartsWith("http") && query.IEndsWith(".torrent"))) {
				// the field keeps its text: changing it now could pull it from
				// under a selection the mouse is still making
				_AddTorrent(query.String());
				break;
			}
			// the feed of a podcast: a tab of its episodes
			if (IsFeedAddress(query)) {
				_AddPodcast(query.String());
				break;
			}
			// "@peertube words" searches another source than the menu's,
			// "@shorts words" the shorts of YouTube
			BString provider = fSearchProvider;
			bool shorts = fSearchShorts;
			if (query.ByteAt(0) == '@') {
				int32 space = query.FindFirst(' ');
				if (space > 1) {
					query.CopyInto(provider, 1, space - 1);
					query.Remove(0, space);
					query.Trim();
					shorts = provider.ICompare("shorts") == 0;
					if (shorts)
						provider = "youtube";
				}
			}
			fCategoryBar->SetSelected(-1);
			fChannelId = "";
			_Search(query.String(), provider.String(),
				shorts && provider == "youtube" ? "shorts" : "");
			fGrid->MakeFocus(true);
			break;
		}
		case kMsgSearchSource:
			fSearchProvider = message->GetString("provider", fProvider);
			fSearchShorts = message->GetBool("shorts", false);
			fSearchField->MakeFocus(true);
			// words in the field: searched again where chosen, as Enter
			// would not (the field sends only what changed)
			if (fSearchField->Text()[0] != '\0')
				PostMessage(kMsgSearchField);
			break;
		case B_SIMPLE_DATA:
		case B_REFS_RECEIVED:
			_Dropped(message);
			break;
		case kMsgProviders:
			_SetProviders(message);
			break;
		case kMsgHomeGoOn:
			// the first: once more, behind what came while the window was
			// made (the video of the command line comes then)
			if (message->GetBool("first", false)) {
				PostMessage(kMsgHomeGoOn);
				break;
			}
			fHomeGoOnAsked = false;
			_StartHomeRequests();
			break;
		case kMsgResults:
		{
			int32 generation = message->GetInt32("generation", -1);
			bool freed = fHomeRunning.erase(generation) > 0;
			auto home = fHomeRequests.find(generation);
			if (home != fHomeRequests.end())
				_HomeResults(message, home->second);
			else if (freed)
				_StartHomeRequests();
			else if (generation == fGeneration)
				_ShowResults(message);
			break;
		}
		case kMsgSearchFailed:
		{
			int32 generation = message->GetInt32("generation", -1);
			bool freed = fHomeRunning.erase(generation) > 0;
			auto home = fHomeRequests.find(generation);
			if (home != fHomeRequests.end())
				_HomeFailed(message, home->second);
			else if (freed)
				_StartHomeRequests();
			else if (generation == fGeneration) {
				fGrid->SetMessage(B_TRANSLATE("The videos did not come: is "
					"the network on?"));
			}
			break;
		}
		case kMsgThumbnail:
		{
			static int32 pictures = 0;
			if (++pictures == 1 || pictures % 10 == 0) {
				BString count;
				count << pictures;
				TimingMark("pictures", count.String());
			}
		}
		{
			int32 generation = message->GetInt32("generation", -1);
			// read and made small by the worker already, as a bitmap of
			// its own memory: made one of app_server here
			BBitmap* read = NULL;
			message->FindPointer("picture", (void**)&read);
			BBitmap* picture = Pictures::ForScreen(read);
			auto home = fHomeRequests.find(generation);
			if (home != fHomeRequests.end())
				fHome->SetPicture(message->GetString("id", ""), picture);
			else if (generation == fGeneration)
				fGrid->SetPicture(message->GetString("id", ""), picture);
			else
				delete picture;
			break;
		}

		case kMsgShowDetails:
			_ShowDetails(message);
			break;
		case kMsgDetails:
			_Details(message);
			break;
		case kMsgPicture:
			_Picture(message);
			break;
		case kMsgCloseDetails:
			_CloseDetails();
			break;

		case kMsgSelected:
			if (_ShowingDownloads())
				break;
			// worth looking for, if it stays chosen a moment
			fWanted = message->GetString("id", "");
			delete fPrefetchRunner;
			fPrefetchRunner = new BMessageRunner(BMessenger(this),
				new BMessage(kMsgPrefetch), message->GetBool("hover", false)
					? kHoverPrefetchDelay : kPrefetchDelay, 1);
			break;
		case kMsgPrefetch:
			_PrefetchWanted();
			break;

		case kMsgShowDownloads:
			_ShowDownloads();
			break;
		case kMsgDownload:
			_Download(message);
			break;
		case kMsgDownloadProgress:
		{
			BString id = message->GetString("id", "");
			// a torrent playing as it comes: what of it is there, on the bar
			BString map = message->GetString("map", "");
			if (!map.IsEmpty() && fPlayerShown && id == fPlayingId)
				fPlayerView->SetAvailable(map.String());
			auto downloading = fDownloading.find(id);
			if (downloading == fDownloading.end())
				break;
			int32 percent = message->GetInt32("percent", 0);
			BMessage& download = downloading->second;
			download.SetInt32("percent", percent);
			for (const char* field : { "done", "total", "speed", "eta" })
				download.SetString(field, message->GetString(field, ""));
			download.SetInt32("peers", message->GetInt32("peers", -1));
			fGrid->SetProgress(id, percent);
			fGrid->SetStatus(id, _DownloadStatus(download).String());
			fHome->SetProgress(id, percent);
			fDetail->SetProgress(id.String(), percent);
			break;
		}
		case kMsgShowSettings:
			// from an alert: only its second button
			if (message->GetInt32("which", 1) != 1)
				break;
			_ShowSettings();
			break;
		case kMsgShowAbout:
			_ShowAbout();
			break;
		case kMsgSettingsClosed:
		{
			// of the window open now, not of one closed before it
			BMessenger window;
			if (message->FindMessenger("window", &window) != B_OK
				|| window == fSettingsWindow)
				fSettingsWindow = BMessenger();
			break;
		}
		case kMsgSettingsChanged:
		{
			int32 height = fSettings.videoHeight;
			fSettings = Settings::Load();
			// at once, on the video playing too
			fPlayer->SetNormalized(fSettings.evenVolume);
			_ApplyOverlay();
			if (!fSettings.searchSource.IsEmpty())
				fSearchProvider = fSettings.searchSource;
			_UpdateSources();
			if (fSettings.videoHeight != height) {
				// the files found before are of the other size
				fHelper->SetHeight(fSettings.videoHeight);
				fStreams.clear();
			}
			// the news channels chosen, say: the home and the News tab
			// shown again
			fHomeLoaded = false;
			{
				int32 index = fCategoryBar->Selected()
					- fCategoryBar->CategoryTab(0);
				if (fCard == 0 && fChannelId.IsEmpty() && index >= 0
					&& index < (int32)fCategories.size()
					&& fCategories[index].news)
					_ShowCategory(index);
			}
			break;
		}
		case kMsgAddFolder:
			_AddFolder(message->GetString("path", ""));
			_SendFolders();
			break;
		case kMsgRemoveFolder:
		{
			BString path = message->GetString("path", "");
			for (size_t i = 0; i < fCategories.size(); i++) {
				if (fCategories[i].provider == "local"
					&& fCategories[i].channel == path) {
					_RemoveCategory(i);
					break;
				}
			}
			_SendFolders();
			break;
		}
		case kMsgPlayerFavorite:
		{
			if (fPlayingItem.id != fPlayingId || fPlayingId.IsEmpty())
				break;
			// the fields Favorites::Toggle() keeps, as the grid sends them
			const MediaItem& item = fPlayingItem;
			BMessage favorite(kMsgToggleFavorite);
			favorite.AddString("id", item.id);
			favorite.AddString("provider", item.provider);
			favorite.AddString("kind", item.kind);
			favorite.AddString("title", item.title);
			favorite.AddString("description", item.description);
			favorite.AddString("channel", item.channel);
			favorite.AddString("channel id", item.channelId);
			favorite.AddInt32("duration", item.duration);
			favorite.AddInt32("year", item.year);
			favorite.AddString("poster", item.poster);
			favorite.AddString("thumbnail", item.thumbnail);
			_ToggleFavorite(&favorite);
			break;
		}
		case kMsgToggleFavorite:
			_ToggleFavorite(message);
			break;
		case kMsgAddTvList:
			_AddTvList(message->GetString("address", ""),
				message->GetString("name", NULL));
			_SendFolders();
			break;
		case kMsgRemoveTvList:
		{
			BString address = message->GetString("address", "");
			for (size_t i = 0; i < fCategories.size(); i++) {
				if (fCategories[i].provider == "iptv"
					&& fCategories[i].channel == address) {
					_RemoveCategory(i);
					break;
				}
			}
			_SendFolders();
			break;
		}
		case kMsgCheckTmdb:
			fHelper->CheckTmdb();
			break;
		case kMsgTmdbChecked:
			fSettingsWindow.SendMessage(message);
			break;

		case kMsgPlayerOpened:
			// of a video closed since: nothing to do with this one
			if (message->GetInt32("session", -1) != fPlayer->Session())
				break;
			if (fPlayerHidden) {
				// ready behind: it waits, and says so
				fPlayer->SetPaused(true);
				BNotification notification(B_INFORMATION_NOTIFICATION);
				notification.SetGroup(B_TRANSLATE_SYSTEM_NAME("Cinema"));
				notification.SetTitle(B_TRANSLATE("Video ready"));
				notification.SetMessageID("ready");
				BString content(fPlayingTitle);
				content << "\n" << B_TRANSLATE("Click to watch it");
				notification.SetContent(content);
				notification.SetOnClickApp("application/x-vnd.atomozero-Cinema");
				notification.AddOnClickArg("--show-player");
				notification.Send();
				break;
			}
			_PlayerOpened();
			break;
		case kMsgShowPlayer:
			_ShowHiddenPlayer();
			break;
		case kMsgSubtitles:
		{
			BString id = message->GetString("id", "");
			if (!fPlayerShown || id != fPlayingId)
				break;
			BMessage track;
			for (int32 i = 0;
				message->FindMessage("track", i, &track) == B_OK; i++) {
				fPlayer->AddSubtitleTrack(
					track.GetString("language", ""),
					track.GetString("name", ""),
					track.GetBool("automatic", false));
			}
			_RequestSelectedSubtitle();
			fPlayerView->RefreshSubtitles();
			break;
		}
		case kMsgSubtitle:
		{
			BString id = message->GetString("id", "");
			if (!fPlayerShown || id != fPlayingId)
				break;
			if (message->GetBool("failed", false)) {
				// not got: asked again a little later, twice at most, and
				// again whenever it is chosen after that
				const char* language = message->GetString("language", "");
				bool automatic = message->GetBool("automatic", false);
				BString key(fPlayingId);
				key << "\n" << language << "\n" << (automatic ? "1" : "0");
				fSubtitlesAsked.erase(key);
				if (fSubtitleRetries[key]++ < 2) {
					BMessage retry(kMsgSubtitleRequest);
					retry.AddString("language", language);
					retry.AddBool("automatic", automatic);
					BMessageRunner::StartSending(BMessenger(this), &retry,
						3000000, 1);
				}
				break;
			}
			fPlayer->LoadSubtitleText(
				message->GetString("language", ""),
				message->GetBool("automatic", false),
				message->GetString("text", ""));
			fPlayerView->RefreshSubtitles();
			break;
		}
		case kMsgSubtitleChosen:
		{
			// the next videos start with the same language, or none
			BString choice = fPlayer->SubtitleChoice();
			fPlayer->SetSubtitlePreference(choice.String());
			fSettings = Settings::Load();
			if (fSettings.subtitleLanguage != choice) {
				fSettings.subtitleLanguage = choice;
				fSettings.Save();
			}
			break;
		}
		case kMsgSubtitleRequest:
			_RequestSubtitle(message->GetString("language", ""),
				message->GetBool("automatic", false));
			break;
		case kMsgPlayerFrame:
			// to the view at once, in this thread: PostMessage() to a handler
			// takes the lock of the list of loopers, which the application
			// holds while it closes the windows, waiting for this one
			fPlayerView->MessageReceived(message);
			if (fDirectActive && !fDirectPaused)
				_DirectDraw();
			break;
		case kMsgDirectDraw:
			_DirectDraw();
			break;
		case kMsgDirectFallback:
			if (fDirectActive) {
				fDirectActive = false;
				fDirectFailed = true;
				fPlayerView->SetDirect(false);
				delete fDirectRunner;
				fDirectRunner = NULL;
#ifdef CINEMA_DIRECT_WINDOW
				if (BDirectWindow::IsFullScreen())
					BDirectWindow::SetFullScreen(false);
#endif
				if (getenv("CINEMA_PLAYER_DEBUG") != NULL)
					fprintf(stderr, fDirectConnected
						? "direct: buffer unsupported, fallback\n"
						: "direct: no connection, fallback\n");
				_DirectSync();
			}
			break;
		case kMsgPlayerReopen:
		{
			// only the last of the steps asked one after the other, and
			// for the video playing
			if (message->GetInt32("session", -1) != fPlayer->Session())
				break;
			if (!fPlayerShown
				|| MessageQueue()->FindMessage(kMsgPlayerReopen, 0) != NULL)
				break;
			fPlayerView->ClearOverlay();
			// the same video, with its subtitles
			fPlayer->Reopen(message->GetInt64("time", 0));
			break;
		}
		case kMsgPlayerSave:
			_SavePosition();
			_KeepScreenAwake();
			break;
		case kMsgPlayerNext:
			if (fPlayerShown && fPlayingShort)
				_PlayShort(message->GetInt32("delta", 1));
			break;
		case kMsgPlayerEnded:
		{
			// of a video closed since: nothing to do with this one
			if (message->GetInt32("session", -1) != fPlayer->Session())
				break;
			// watched to the end
			if (fPlayer->Duration() > 0)
				Positions::Set(fPlayingId, fPlayer->Duration(),
					fPlayer->Duration());
			// a short: the next one, as on YouTube, without going back
			// to the list in between
			if (fPlayingShort && _PlayShort(1))
				break;
			// an episode: the next one of the series, if it is in the list
			MediaItem next;
			bool episode = fPlayingKind == "episode"
				&& fGrid->NextOf(fPlayingId, next) && next.kind == "episode";
			_ClosePlayer(false);
			if (episode) {
				fGrid->Select(next.id);
				BMessage play(kMsgPlay);
				play.AddString("id", next.id);
				play.AddString("title", next.title);
				play.AddString("provider", next.provider);
				play.AddString("kind", next.kind);
				play.AddString("channel", next.channel);
				play.AddString("channel id", next.channelId);
				play.AddInt32("duration", next.duration);
				// a file of the library: played from where it is
				if (next.provider == "library" || next.provider == "local")
					play.AddString("path", next.id);
				PostMessage(&play);
			}
			break;
		}
		case kMsgPlayerError:
		{
			// of a video closed since: nothing to do with this one
			if (message->GetInt32("session", -1) != fPlayer->Session())
				break;
			// sent behind with Esc: closed quietly, and said so, rather
			// than coming back over what is being browsed
			if (fPlayerHidden) {
				BString title = fPlayingTitle;
				_ClosePlayer(false);
				BNotification notification(B_ERROR_NOTIFICATION);
				notification.SetGroup(B_TRANSLATE_SYSTEM_NAME("Cinema"));
				notification.SetTitle(B_TRANSLATE("The video could not be "
					"got ready"));
				notification.SetMessageID("ready");
				notification.SetContent(title);
				notification.Send();
				break;
			}
			BString address = fPlayingAddress;
			BString title = fPlayingTitle;
			BString id = fPlayingId;
			auto stream = fStreams.find(id);
			if (stream != fStreams.end() && stream->second.url == address
				&& fRetried != id) {
				// an address found before, which YouTube may not send any
				// more, on another network say: found again, once
				fStreams.erase(stream);
				fRetried = id;
				// from where it stopped, if it played
				_ClosePlayer(fPlayer->Position() > 0);
				fWaiting = id;
				fWaitingTitle = title;
				fGrid->SetBusy(title.String());
				fHome->SetBusy(id.String(), title.String());
				_Find(id);
				break;
			}
			// what the Media Kit cannot open here, MediaPlayer may
			_ClosePlayer(false);
			_PlayInMediaPlayer(address.String(), title.String());
			break;
		}
		case kMsgPlayInMediaPlayer:
		{
			// only the video playing: not the one before it
			if (!fPlayerShown)
				break;
			BString address = fPlayingAddress;
			BString title = fPlayingTitle;
			_ClosePlayer();
			_PlayInMediaPlayer(address.String(), title.String());
			break;
		}
		case kMsgCancelDownload:
		{
			// stopped for good, what it got thrown away: by the helper if
			// it goes, here if it waits or is paused
			BString id = message->GetString("id", "");
			auto download = fDownloading.find(id);
			if (download == fDownloading.end())
				break;
			BString state = download->second.GetString("state", "");
			if (state == kDownloadActive || state == kDownloadPausing
				|| state == kDownloadPauseLater) {
				fHelper->Cancel(id.String());
				break;
			}
			fHelper->Discard(id.String(), Downloads::Folder().String(),
				download->second.GetString("provider",
					_ProviderOf(id).String()));
			BMessage cancelled(kMsgDownloadCancelled);
			cancelled.AddString("id", id);
			_DownloadCancelled(&cancelled);
			break;
		}
		case kMsgPauseDownload:
		{
			BString id = message->GetString("id", "");
			auto download = fDownloading.find(id);
			if (download == fDownloading.end())
				break;
			BString state = download->second.GetString("state", "");
			if (state == kDownloadActive && fPlayerShown && fPlayingId == id) {
				// watched as it comes: it goes on while it is watched, and
				// pauses once the player closes
				download->second.SetString("state", kDownloadPauseLater);
			} else if (state == kDownloadActive) {
				download->second.SetString("state", kDownloadPausing);
				fHelper->Pause(id.String());
			} else if (state == kDownloadQueued)
				download->second.SetString("state", kDownloadPaused);
			_SavePending();
			_DownloadChanged(id);
			if (_ShowingDownloads())
				_ShowDownloads();
			break;
		}
		case kMsgDownloadPaused:
		{
			BString id = message->GetString("id", "");
			auto download = fDownloading.find(id);
			if (download == fDownloading.end())
				break;
			download->second.SetString("state", kDownloadPaused);
			download->second.RemoveName("speed");
			download->second.RemoveName("eta");
			_SavePending();
			_DownloadChanged(id);
			_StartDownloads();
			if (_ShowingDownloads())
				_ShowDownloads();
			break;
		}
		case kMsgResumeDownload:
		{
			BString id = message->GetString("id", "");
			auto download = fDownloading.find(id);
			if (download == fDownloading.end())
				break;
			if (strcmp(download->second.GetString("state", ""),
					kDownloadPauseLater) == 0) {
				download->second.SetString("state", kDownloadActive);
				_SavePending();
				_DownloadChanged(id);
				break;
			}
			if (strcmp(download->second.GetString("state", ""), kDownloadPaused)
					!= 0)
				break;
			download->second.SetString("state", kDownloadQueued);
			_StartDownloads();
			_SavePending();
			_DownloadChanged(id);
			if (_ShowingDownloads())
				_ShowDownloads();
			break;
		}
		case kMsgDownloadCancelled:
			_DownloadCancelled(message);
			break;
		case kMsgDownloaded:
			_Downloaded(message);
			break;
		case kMsgDownloadFailed:
			_DownloadFailed(message);
			break;
		case kMsgTrash:
			_Trash(message);
			break;
		case kMsgUpload:
			_Upload(message);
			break;
		case kMsgOrganized:
			_Organized(message);
			break;
		case kMsgYouTubeSignIn:
		{
			// WebPositive keeps the cookies of the account, which the helper
			// reads for its pages
			const char* page = "https://accounts.google.com/ServiceLogin"
				"?service=youtube&continue=https%3A%2F%2Fwww.youtube.com%2F";
			const char* arguments[] = { page };
			be_roster->Launch("application/x-vnd.Haiku-WebPositive", 1,
				arguments);
			break;
		}
		case kMsgCheckYouTube:
			fHelper->CheckYouTube();
			break;
		case kMsgYouTubeChecked:
		{
			fSettingsWindow.SendMessage(message);
			if (!message->GetBool("ok", false))
				break;
			fSettings = Settings::Load();
			fSettings.youtubeAccount = true;
			fSettings.Save();
			fHelper->SetYouTubeAccount(true);
			// its pages as tabs, those not there yet
			static const struct { const char* id; const char* name; } kPages[]
				= {
				{ ":subscriptions", B_TRANSLATE_MARK("Subscriptions") },
				{ ":watchlater", B_TRANSLATE_MARK("Watch later") },
				{ ":liked", B_TRANSLATE_MARK("Liked videos") },
				{ ":history", B_TRANSLATE_MARK("History") },
			};
			bool added = false;
			for (const auto& page : kPages) {
				bool there = false;
				for (const Category& existing : fCategories) {
					if (existing.provider == "youtube"
						&& existing.channel == page.id)
						there = true;
				}
				if (there)
					continue;
				Category category;
				category.name = B_TRANSLATE_NOCOLLECT(page.name);
				category.provider = "youtube";
				category.channel = page.id;
				fCategories.push_back(category);
				added = true;
			}
			if (added) {
				SaveCategories(fCategories);
				fCategoryBar->SetCategories(fCategories);
				fHomeLoaded = false;
			}
			break;
		}
		case kMsgYouTubeSignOut:
		{
			fSettings = Settings::Load();
			fSettings.youtubeAccount = false;
			fSettings.Save();
			fHelper->SetYouTubeAccount(false);
			// its tabs go
			std::vector<Category> kept;
			for (const Category& category : fCategories) {
				if (!(category.provider == "youtube"
						&& category.channel.StartsWith(":")))
					kept.push_back(category);
			}
			if (kept.size() != fCategories.size()) {
				fCategories = kept;
				SaveCategories(fCategories);
				fCategoryBar->SetCategories(fCategories);
				fHomeLoaded = false;
				// the tab chosen may have been one of them, or after them:
				// the home, rather than the wrong tab
				if (fCategoryBar->Selected() >= fCategoryBar->CategoryTab(0)
					|| (fCard == 0 && fChannelId.IsEmpty()))
					_ShowHome();
			}
			break;
		}
		case kMsgOrganizeAll:
		{
			// the downloads there are, but not those still on their way or
			// being copied
			std::map<BString, BString> files;
			std::vector<MediaItem> saved = Downloads::Load(&files, 0);
			for (const MediaItem& item : saved) {
				if (fDownloading.find(item.id) != fDownloading.end()
					|| fUploads.find(item.path) != fUploads.end())
					continue;
				BMessage video;
				video.AddString("provider", item.provider);
				video.AddString("kind", item.kind);
				video.AddString("title", item.title);
				video.AddString("channel", item.channel);
				_Organize(item.id.String(), item.path.String(), video);
			}
			break;
		}
		case kMsgUploadProgress:
		{
			BString path = message->GetString("id", "");
			auto upload = fUploads.find(path);
			if (upload == fUploads.end())
				break;
			upload->second.SetInt32("percent",
				message->GetInt32("percent", 0));
			BNotification notification(B_PROGRESS_NOTIFICATION);
			notification.SetGroup(B_TRANSLATE_SYSTEM_NAME("Cinema"));
			notification.SetTitle(upload->second.GetBool("move", false)
				? B_TRANSLATE("Moving to the network folder")
				: B_TRANSLATE("Copying to the network folder"));
			notification.SetMessageID(BString("upload ") << path);
			notification.SetContent(upload->second.GetString("title", ""));
			notification.SetProgress(message->GetInt32("percent", 0) / 100.0f);
			notification.Send();
			break;
		}
		case kMsgUploaded:
			_Uploaded(message);
			break;
		case kMsgCheckUpload:
			fHelper->CheckUpload(message->GetString("target", ""),
				message->GetString("user", ""),
				message->GetString("password", ""));
			break;
		case kMsgUploadChecked:
			fSettingsWindow.SendMessage(message);
			break;

		case kMsgPlay:
		{
			BString id = message->GetString("id", "");
			BString title = message->GetString("title", "");
			fRetried = "";
			const char* provider = message->GetString("provider", NULL);
			if (provider != NULL && provider[0] != '\0')
				fItemProviders[id] = provider;
			fNextKind = message->GetString("kind", "video");
			fNextShort = message->GetBool("short", false);
			if (strcmp(message->GetString("kind", ""), "series") == 0) {
				// not something to play: its episodes
				fChannelProviders[id] = provider != NULL ? provider : "library";
				_ShowChannel(title.String(), id.String());
				break;
			}
			if (strcmp(message->GetString("kind", ""), "channel") == 0) {
				// a channel given a star: its latest videos
				if (provider != NULL && provider[0] != '\0')
					fChannelProviders[id] = provider;
				_ShowChannel(title.String(), id.String());
				break;
			}
			const char* path = message->GetString("path", NULL);
			auto downloaded = fDownloaded.find(id);
			if (path == NULL && downloaded != fDownloaded.end()
				&& BEntry(downloaded->second.String()).Exists())
				path = downloaded->second.String();

			MediaItem recent;
			recent.id = id;
			recent.title = title;
			recent.provider = message->GetString("provider", fProvider);
			recent.kind = message->GetString("kind", "video");
			recent.channel = message->GetString("channel", "");
			recent.channelId = message->GetString("channel id", "");
			recent.duration = message->GetInt32("duration", 0);
			recent.path = path != NULL ? path : "";
			recent.downloaded = path != NULL;
			recent.shortVideo = fNextShort;
			// a short is not one to go on with later: kept out of the
			// history, which would fill with them
			if (!fNextShort)
				History::Remember(recent, fWorker->Cache());
			fHomeLoaded = false;
			// for the star of the player
			fPlayingItem = recent;
			fPlayingItem.description = message->GetString("description", "");
			fPlayingItem.year = message->GetInt32("year", 0);
			fPlayingItem.poster = message->GetString("poster", "");
			fPlayingItem.thumbnail = message->GetString("thumbnail", "");

			if (path != NULL) {
				// downloaded: no need for the network
				_Play(path, title.String(), id.String());
				break;
			}
			if (_Ready(id)) {
				_Play(fStreams[id].url.String(), title.String(), id.String());
				break;
			}
			// a torrent plays from its download: going, to be found
			if (strcmp(message->GetString("provider", ""), "torrent") == 0
				|| _ProviderOf(id) == "torrent") {
				// one found by a search: among the downloads first, as a
				// magnet link given to Cinema is
				if (fDownloading.count(id) == 0) {
					BMessage download(*message);
					download.what = kMsgDownload;
					download.SetString("provider", "torrent");
					_Download(&download);
				}
				_StartDownloadNow(id);
			}
			fWaiting = id;
			fWaitingTitle = title;
			fGrid->SetBusy(title.String());
			fHome->SetBusy(id.String(), title.String());
			_Find(id);
			break;
		}
		case kMsgFound:
		{
			// the player of Cinema follows the redirects of YouTube by
			// itself: only MediaPlayer and the Media Kit need them followed
			// first, which takes a second or two
			BMessage follow(*message);
			const char* mediaKit = getenv("CINEMA_MEDIA_KIT");
			if (fSettings.playInCinema
				&& (mediaKit == NULL || strcmp(mediaKit, "0") == 0))
				follow.what = kMsgStreamReady;
			else
				follow.what = kMsgFollow;
			if (follow.what == kMsgStreamReady)
				PostMessage(&follow);
			else
				fWorker->PostMessage(&follow);
			break;
		}
		case kMsgFollowed:
			_PlayInMediaPlayer(message->GetString("url", ""),
				message->GetString("title", ""), true);
			break;
		case kMsgStreamReady:
			TimingMark("stream ready");
		{
			BString id = message->GetString("id", "");
			fFinding.erase(id);
			fFindingAhead.erase(id);
			// the next videos at the size of the settings again
			if (id == fLowered) {
				fHelper->SetHeight(fSettings.videoHeight);
				fPlayerView->SetNotice(NULL);
			}
			Stream stream = { message->GetString("url", ""), system_time() };
			fStreams[id] = stream;
			// found ahead: the name of its server looked up now, which
			// this process then keeps, rather than after the click; and
			// the picture and sound of YouTube's opened, if nothing plays
			if (id != fWaiting) {
				_WarmHost(stream.url);
				if (!fPlayerShown && fSettings.playInCinema)
					PreOpen::Start(stream.url);
			}
			if (id == fWaiting) {
				fWaiting = "";
				fGrid->SetBusy(NULL);
				fHome->ClearBusy();
				fVideoStarted = system_time();
				_Play(stream.url.String(), fWaitingTitle.String(),
					id.String());
				// the size asked for could not be had: said, for a while
				if (strcmp(message->GetString("note", ""), "javascript") == 0
					&& fPlayerShown && fPlayingId == id) {
					fPlayerView->SetNotice(B_TRANSLATE("Above 360p YouTube needs "
						"QuickJS or Node.js, which are not installed"), 6000000);
				}
			}
			_PrefetchWanted();
			break;
		}
		case kMsgLost:
		{
			BString id = message->GetString("id", "");
			fFinding.erase(id);
			// looked for ahead in the quick ways only, and clicked since:
			// in all of them now
			if (fFindingAhead.erase(id) > 0 && id == fWaiting) {
				_Find(id);
				break;
			}
			if (id == fLowered) {
				fHelper->SetHeight(fSettings.videoHeight);
				fPlayerView->SetNotice(NULL);
				fOpenAt = -1;
			}
			if (id == fWanted)
				fWanted = "";
			if (id == fWaiting && id == fLowered && fPlayerShown
				&& fPlayingId == id) {
				// another size of the video playing: it plays on as it was
				fWaiting = "";
				fPlayerView->SetNotice(
					B_TRANSLATE("That quality could not be had"), 3000000);
			} else if (id == fWaiting) {
				fWaiting = "";
				fGrid->SetBusy(NULL);
				fHome->ClearBusy();
				(new BAlert(fWaitingTitle.String(),
					B_TRANSLATE("This video can't be played here, try another "
						"one."), B_TRANSLATE("OK")))->Go(NULL);
			}
			_PrefetchWanted();
			break;
		}
		case kMsgWatchdogPing:
			// only to show the window takes its messages
			break;
		case kMsgHelperGone:
		{
			// what was asked of it gets no answer: said here. The copies to
			// the network folder failed, the checks of the settings window
			// end, the page of a video stops loading
			{
				std::vector<BString> uploads;
				for (const auto& upload : fUploads)
					uploads.push_back(upload.first);
				for (const BString& path : uploads) {
					BMessage failed(kMsgUploaded);
					failed.AddString("id", path);
					failed.AddBool("ok", false);
					failed.AddString("error", B_TRANSLATE("the helper stopped"));
					_Uploaded(&failed);
				}
			}
			fSettingsWindow.SendMessage(kMsgHelperGone);
			fDetail->SetLoading(false);
			fHomeQueue.clear();
			fHomeRunning.clear();
			fFinding.clear();
			// a helper that worked and then went, a crash say: another one,
			// unless that keeps happening
			bigtime_t now = system_time();
			if (now - fHelperRestarted > 60000000LL)
				fHelperRestarts = 0;
			if (fHelper->WasReady() && fHelperRestarts < 3
				&& fHelper->Restart() == B_OK) {
				fHelperRestarts++;
				fHelperRestarted = now;
				fHelper->SetHeight(fSettings.videoHeight);
				// the downloads go on from where they were, in their turn;
				// the paused ones stay paused
				_RequeueDownloads();
				if (!fWaiting.IsEmpty())
					_Find(fWaiting);
				fHomeLoaded = false;
				if (fCard == 2)
					_LoadHome();
				break;
			}
			fWaiting = "";
			fGrid->SetBusy(NULL);
			fHome->ClearBusy();
			fDetail->SetLoading(false);
			// nothing more comes for the downloads
			// the downloads wait, kept on the disk, for a helper that works
			// (installed, Cinema started again): not failed, which would
			// lose them, the paused torrents too
			for (auto& entry : fDownloading) {
				BString state = entry.second.GetString("state", "");
				if (state == kDownloadActive)
					entry.second.SetString("state", kDownloadQueued);
				else if (state == kDownloadPausing || state == kDownloadPauseLater)
					entry.second.SetString("state", kDownloadPaused);
				_DownloadChanged(entry.first);
			}
			_SavePending();
			fHome->FailPending(B_TRANSLATE("Cinema needs yt-dlp and "
				"python3, and cinema-helper.py next to it"));
			fGrid->SetMessage(B_TRANSLATE("Cinema needs yt-dlp and python3, "
				"and cinema-helper.py next to it"));
			// once a run: what is missing, and how to have it
			if (!fHelper->WasReady() && !fInstallOffered) {
				fInstallOffered = true;
				_OfferInstall();
			}
			break;
		}
		case kMsgInstallHelper:
			// "Install", not the default button
			if (message->GetInt32("which", 1) == 0)
				_Install(message->GetString("packages", ""));
			else
				fPendingTorrent = "";
			break;
		case kMsgHelperInstalled:
			// installed or not: the helper tries again, and says again if
			// it still cannot start (once more)
			fInstallOffered = false;
			fHelperRestarts = 0;
			// a video the helper serves (a torrent, the relay of YouTube)
			// goes with it: found again from where it is, by the next one
			if (fPlayerShown && (fPlayingAddress.StartsWith("http://localhost:")
					|| fPlayingAddress.StartsWith("http://127.0.0.1:"))) {
				BString id = fPlayingId;
				BString title = fPlayingTitle;
				fStreams.erase(id);
				_ClosePlayer(true);
				fWaiting = id;
				fWaitingTitle = title;
			}
			if (fHelper->Restart() == B_OK) {
				fHelper->SetHeight(fSettings.videoHeight);
				// the downloads go on from where they were, in their turn;
				// the paused ones stay paused
				_RequeueDownloads();
				fHomeLoaded = false;
				if (fCard == 2)
					_LoadHome();
				if (!fWaiting.IsEmpty())
					_Find(fWaiting);
			}
			break;

		default:
			CINEMA_WINDOW_BASE::MessageReceived(message);
	}
}


void
CinemaWindow::_SetFullScreen(bool fullScreen)
{
	if (fullScreen == fFullScreen)
		return;
	if (fullScreen)
		fWindowFrame = Frame();
	fFullScreen = fullScreen;
	fDirectFailed = false;
	_DirectSync();
	_UpdateTopBar();
	Activate();
}


/*!	The direct screen is used only full screen and only when no overlay is
	free: the overlay already sends the picture to the screen and leaves
	the controls to the view.
*/
void
CinemaWindow::_DirectSync()
{
	bool wanted = fFullScreen && fPlayerShown && !fPlayerHidden
		&& (!fPlayer->IsOpen() || fPlayer->HasVideo()) && direct_enabled()
		&& !fDirectFailed;
	bool live = fPlayingKind == "live" || LiveAddress::Is(fPlayingAddress);
	bool subtitles = fPlayer->SubtitleCount() > 0;
	if (wanted && fPlayer->Overlay() != NULL && !live && !subtitles) {
		fPlayerView->ClearOverlay();
		fPlayer->DisableOverlay();
	}
	bool direct = wanted && fPlayer->Overlay() == NULL;
	if (direct != fDirectActive) {
		fDirectActive = direct;
		fPlayerView->SetDirect(fDirectActive);
		if (fDirectActive) {
			fDirectStart = system_time();
			fDirectFallbackAsked = false;
			delete fDirectRunner;
			fDirectRunner = NULL;
			if (!fDirectPaused) {
				BMessage draw(kMsgDirectDraw);
				fDirectRunner = new BMessageRunner(BMessenger(this), &draw,
					100000);
			}
			SetLook(B_NO_BORDER_WINDOW_LOOK);
			BRect screen = BScreen(this).Frame();
			MoveTo(screen.LeftTop());
			ResizeTo(screen.Width(), screen.Height());
			SetFlags(Flags() | B_NOT_MOVABLE | B_NOT_RESIZABLE);
#ifdef CINEMA_DIRECT_WINDOW
			if (BDirectWindow::SetFullScreen(true) != B_OK) {
#else
			if (true) {
#endif
				fDirectActive = false;
				fDirectFailed = true;
				fPlayerView->SetDirect(false);
				delete fDirectRunner;
				fDirectRunner = NULL;
				if (getenv("CINEMA_PLAYER_DEBUG") != NULL)
					fprintf(stderr, "direct: unavailable\n");
			} else if (getenv("CINEMA_PLAYER_DEBUG") != NULL)
				fprintf(stderr, "direct: on\n");
		} else {
			fDirectPaused = false;
			delete fDirectRunner;
			fDirectRunner = NULL;
#ifdef CINEMA_DIRECT_WINDOW
			if (BDirectWindow::IsFullScreen())
				BDirectWindow::SetFullScreen(false);
#endif
			if (getenv("CINEMA_PLAYER_DEBUG") != NULL)
				fprintf(stderr, "direct: off\n");
		}
	}

	if (fFullScreen) {
		if (fDirectActive)
			return;
		BRect screen = BScreen(this).Frame();
		SetLook(B_NO_BORDER_WINDOW_LOOK);
		MoveTo(screen.LeftTop());
		ResizeTo(screen.Width(), screen.Height());
		SetFlags(Flags() | B_NOT_MOVABLE | B_NOT_RESIZABLE);
	} else {
		SetFlags(Flags() & ~(B_NOT_MOVABLE | B_NOT_RESIZABLE));
		SetLook(B_TITLED_WINDOW_LOOK);
		MoveTo(fWindowFrame.LeftTop());
		ResizeTo(fWindowFrame.Width(), fWindowFrame.Height());
	}
}


void
CinemaWindow::SetDirectPaused(bool paused)
{
	if (!fDirectActive || fDirectPaused == paused)
		return;
	fDirectPaused = paused;
	delete fDirectRunner;
	fDirectRunner = NULL;
	if (!fDirectPaused) {
		BMessage draw(kMsgDirectDraw);
		fDirectRunner = new BMessageRunner(BMessenger(this), &draw,
			100000);
		_DirectDraw();
	}
}


#ifdef CINEMA_DIRECT_WINDOW
void
CinemaWindow::DirectConnected(direct_buffer_info* info)
{
	BAutolock locker(fDirectLock);
	direct_buffer_state state =
		(direct_buffer_state)(info->buffer_state & B_DIRECT_MODE_MASK);
	if (state == B_DIRECT_START || state == B_DIRECT_MODIFY) {
		fDirectConnected = true;
		fDirectBits = info->bits;
		fDirectRowBytes = info->bytes_per_row;
		fDirectBpp = info->bits_per_pixel;
		fDirectFormat = info->pixel_format;
		fDirectBounds = info->window_bounds;
		fDirectClips.clear();
		if (info->clip_list != NULL && info->clip_list_count > 0)
			fDirectClips.assign(info->clip_list,
				info->clip_list + info->clip_list_count);
	} else if (state == B_DIRECT_STOP) {
		fDirectConnected = false;
		fDirectBits = NULL;
		fDirectClips.clear();
	}
	bool supported = fDirectBpp == 32 && fDirectRowBytes > 0
		&& (fDirectFormat == B_RGB32 || fDirectFormat == B_RGBA32);
	if (state == B_DIRECT_START && getenv("CINEMA_PLAYER_DEBUG") != NULL) {
		fprintf(stderr, "direct: buffer %dx%d %dbpp format %d clips %d\n",
			(int)(fDirectBounds.right - fDirectBounds.left + 1),
			(int)(fDirectBounds.bottom - fDirectBounds.top + 1),
			(int)fDirectBpp, (int)fDirectFormat,
			(int)fDirectClips.size());
	}
	if (state != B_DIRECT_STOP && !supported)
		PostMessage(kMsgDirectFallback);
	BDirectWindow::DirectConnected(info);
	PostMessage(kMsgDirectDraw);
}
#endif


void
CinemaWindow::_DirectCreateLayerLocked()
{
	int32 width = fDirectBounds.right - fDirectBounds.left + 1;
	int32 height = fDirectBounds.bottom - fDirectBounds.top + 1;
	if (width <= 0 || height <= 0)
		return;
	if (fDirectUi != NULL && fDirectUiView != NULL
		&& fDirectUi->Bounds().IntegerWidth() + 1 == width
		&& fDirectUi->Bounds().IntegerHeight() + 1 == height)
		return;
	if (fDirectUiView != NULL) {
		fDirectUi->RemoveChild(fDirectUiView);
		delete fDirectUiView;
		fDirectUiView = NULL;
	}
	delete fDirectUi;
	fDirectUi = NULL;

	BRect bounds(0, 0, width - 1, height - 1);
	fDirectUi = new BBitmap(bounds, B_RGBA32, true);
	if (fDirectUi->InitCheck() != B_OK) {
		delete fDirectUi;
		fDirectUi = NULL;
		return;
	}
	fDirectUiView = new BView(bounds, "direct ui", B_FOLLOW_NONE, 0);
	fDirectUi->AddChild(fDirectUiView);
	fDirectUiView->SetViewColor(B_TRANSPARENT_COLOR);
}


void
CinemaWindow::_DirectFillLocked(uint32 pixel)
{
	if (fDirectBits == NULL || fDirectBpp != 32)
		return;
	for (const clipping_rect& clip : fDirectClips) {
		int32 left = std::max((int32)clip.left, (int32)fDirectBounds.left);
		int32 top = std::max((int32)clip.top, (int32)fDirectBounds.top);
		int32 right = std::min((int32)clip.right,
			(int32)fDirectBounds.right);
		int32 bottom = std::min((int32)clip.bottom,
			(int32)fDirectBounds.bottom);
		for (int32 y = top; y <= bottom; y++) {
			uint32* row = (uint32*)((uint8*)fDirectBits
				+ (y - fDirectBounds.top) * fDirectRowBytes);
			for (int32 x = left; x <= right; x++)
				row[x - fDirectBounds.left] = pixel;
		}
	}
}


void
CinemaWindow::_DirectBlitLocked(BBitmap* picture)
{
	if (picture == NULL || fDirectBits == NULL || fDirectBpp != 32)
		return;
	color_space sourceFormat = picture->ColorSpace();
	if (sourceFormat != B_RGB32 && sourceFormat != B_RGBA32)
		return;

	int32 windowWidth = fDirectBounds.right - fDirectBounds.left + 1;
	int32 windowHeight = fDirectBounds.bottom - fDirectBounds.top + 1;
	BRect source = picture->Bounds();
	int32 sourceWidth = source.IntegerWidth() + 1;
	int32 sourceHeight = source.IntegerHeight() + 1;
	if (sourceWidth <= 0 || sourceHeight <= 0)
		return;
	float scale = std::min((float)windowWidth / sourceWidth,
		(float)windowHeight / sourceHeight);
	int32 width = std::max((int32)1, (int32)(sourceWidth * scale + 0.5f));
	int32 height = std::max((int32)1, (int32)(sourceHeight * scale + 0.5f));
	int32 left = (windowWidth - width) / 2;
	int32 top = (windowHeight - height) / 2;

	const uint32* bits = (const uint32*)picture->Bits();
	bits += (int32)source.top * (picture->BytesPerRow() / 4)
		+ (int32)source.left;
	int32 rowBytes = picture->BytesPerRow();
	for (const clipping_rect& clip : fDirectClips) {
		int32 x0 = std::max((int32)clip.left,
			fDirectBounds.left + left);
		int32 y0 = std::max((int32)clip.top,
			fDirectBounds.top + top);
		int32 x1 = std::min((int32)clip.right,
			fDirectBounds.left + left + width - 1);
		int32 y1 = std::min((int32)clip.bottom,
			fDirectBounds.top + top + height - 1);
		for (int32 y = y0; y <= y1; y++) {
			int32 sourceY = (int32)((int64)(y - fDirectBounds.top - top)
				* sourceHeight / height);
			const uint32* sourceRow = (const uint32*)((const uint8*)bits
				+ sourceY * rowBytes);
			uint32* row = (uint32*)((uint8*)fDirectBits
				+ (y - fDirectBounds.top) * fDirectRowBytes);
			if (sourceWidth == width && sourceHeight == height) {
				memcpy(row + (x0 - fDirectBounds.left),
					sourceRow + (x0 - fDirectBounds.left - left),
					(x1 - x0 + 1) * sizeof(uint32));
				continue;
			}
			for (int32 x = x0; x <= x1; x++) {
				int32 sourceX = (int32)((int64)(x - fDirectBounds.left
					- left) * sourceWidth / width);
				row[x - fDirectBounds.left] = sourceRow[sourceX];
			}
		}
	}
}


void
CinemaWindow::_DirectCompositeLocked()
{
	if (fDirectUi == NULL || fDirectUiView == NULL || fDirectBits == NULL
		|| fDirectBpp != 32)
		return;
	int32 width = fDirectUi->Bounds().IntegerWidth() + 1;
	int32 height = fDirectUi->Bounds().IntegerHeight() + 1;
	int32 windowWidth = fDirectBounds.right - fDirectBounds.left + 1;
	int32 windowHeight = fDirectBounds.bottom - fDirectBounds.top + 1;
	if (width != windowWidth || height != windowHeight)
		return;

	const uint32* bits = (const uint32*)fDirectUi->Bits();
	int32 rowBytes = fDirectUi->BytesPerRow();
	for (const clipping_rect& clip : fDirectClips) {
		int32 x0 = std::max((int32)clip.left, (int32)fDirectBounds.left);
		int32 y0 = std::max((int32)clip.top, (int32)fDirectBounds.top);
		int32 x1 = std::min((int32)clip.right,
			(int32)fDirectBounds.right);
		int32 y1 = std::min((int32)clip.bottom,
			(int32)fDirectBounds.bottom);
		for (int32 y = y0; y <= y1; y++) {
			const uint32* sourceRow = (const uint32*)((const uint8*)bits
				+ (y - fDirectBounds.top) * rowBytes);
			uint32* row = (uint32*)((uint8*)fDirectBits
				+ (y - fDirectBounds.top) * fDirectRowBytes);
			for (int32 x = x0; x <= x1; x++) {
				uint32 sourcePixel = sourceRow[x - fDirectBounds.left];
				uint32 alpha = sourcePixel >> 24;
				if (alpha == 0)
					continue;
				int32 at = x - fDirectBounds.left;
				if (alpha == 255) {
					row[at] = sourcePixel | 0xFF000000;
					continue;
				}
				uint32 destination = row[at];
				uint32 rb = ((sourcePixel & 0x00FF00FF) * alpha
					+ (destination & 0x00FF00FF) * (255 - alpha)
					+ 0x00800080) >> 8;
				uint32 g = ((sourcePixel & 0x0000FF00) * alpha
					+ (destination & 0x0000FF00) * (255 - alpha))
					>> 8;
				row[at] = (rb & 0x00FF00FF) | (g & 0x0000FF00)
					| 0xFF000000;
			}
		}
	}
}


void
CinemaWindow::_DirectDraw()
{
	BAutolock locker(fDirectLock);
	_DirectDrawLocked();
}


void
CinemaWindow::_DirectDrawLocked()
{
	bool supported = fDirectBpp == 32 && fDirectRowBytes > 0
		&& (fDirectFormat == B_RGB32 || fDirectFormat == B_RGBA32);
	if (fDirectActive && (!fDirectConnected || !supported)
		&& !fDirectFallbackAsked && fDirectStart > 0
		&& system_time() - fDirectStart > 3000000) {
		fDirectFallbackAsked = true;
		PostMessage(kMsgDirectFallback);
	}
	if (!fDirectActive || fDirectPaused || !fDirectConnected || !supported
		|| fDirectBits == NULL)
		return;
	_DirectFillLocked(0xFF000000);
	// locked with a picture or without: unlocked either way
	BBitmap* picture = fPlayer->LockFrame();
	if (picture != NULL)
		_DirectBlitLocked(picture);
	fPlayer->UnlockFrame();
	if (fPlayerView->HasOverlayContent()) {
		_DirectCreateLayerLocked();
	}
	if (fDirectUi != NULL && fDirectUiView != NULL
		&& fPlayerView->HasOverlayContent() && fDirectUi->Lock()) {
		uint32 state;
		if (fDirectUi->LockBits(&state) == B_OK) {
			memset(fDirectUi->Bits(), 0, fDirectUi->BitsLength());
			fDirectUi->UnlockBits();
		}
		fPlayerView->DrawOverlay(fDirectUiView);
		fDirectUiView->Sync();
		fDirectUi->Unlock();
		if (fDirectUi->LockBits(&state) == B_OK) {
			_DirectCompositeLocked();
			fDirectUi->UnlockBits();
		}
	}
}


/*!	A video on the whole screen has the whole screen: the tabs and the
	search go away, and come back with the window or without the player.
*/
void
CinemaWindow::_UpdateTopBar()
{
	bool hide = fFullScreen && fPlayerShown && !fPlayerHidden;
	if (hide && !fTopBar->IsHidden())
		fTopBar->Hide();
	else if (!hide && fTopBar->IsHidden())
		fTopBar->Show();
}


bool
CinemaWindow::_ShowingDownloads() const
{
	return fCategoryBar->Selected() == fCategoryBar->DownloadsIndex();
}


void
CinemaWindow::_ShowDownloads()
{
	_CloseDetails();
	fCards->SetVisibleItem((int32)0);
	fCard = 0;
	fCategoryBar->SetSelected(fCategoryBar->DownloadsIndex());
	fChannelId = "";
	fGrid->ClearChannelHeader();
	// what is still on its way for a search is not wanted any more
	fGeneration++;
	fDownloaded.clear();
	std::vector<MediaItem> videos;
	// the ones on their way first, with how far they are
	for (const auto& entry : fDownloading) {
		const BMessage& download = entry.second;
		MediaItem item;
		item.id = entry.first;
		item.provider = download.GetString("provider", fProvider);
		item.kind = download.GetString("kind", "video");
		item.title = download.GetString("title", "");
		item.channel = download.GetString("channel", "");
		item.duration = download.GetInt32("duration", 0);
		item.progress = download.GetInt32("percent", 0);
		item.status = _DownloadStatus(download);
		item.downloadState = download.GetString("state", "");
		BString picture(fWorker->Cache());
		picture << "/" << PictureName(entry.first) << ".jpg";
		item.picture = Pictures::Load(picture.String());
		videos.push_back(item);
	}
	std::vector<MediaItem> saved = Downloads::Load(&fDownloaded);
	for (MediaItem& item : saved) {
		// a torrent has no picture of its own: the one the library found
		// for the same file, if it showed it already
		if (item.picture != NULL || item.path.IsEmpty())
			continue;
		BString picture(fWorker->Cache());
		picture << "/" << PictureName(item.path) << ".jpg";
		item.picture = Pictures::Load(picture.String());
	}
	videos.insert(videos.end(), saved.begin(), saved.end());
	if (videos.empty()) {
		fGrid->SetMessage(B_TRANSLATE("No videos downloaded yet: right click "
			"a video, or press D"));
	} else
		fGrid->SetVideos(videos);
	fHomeLoaded = false;
	fGrid->MakeFocus(true);
}


void
CinemaWindow::_Download(BMessage* message)
{
	BString id = message->GetString("id", "");
	if (id.IsEmpty() || fDownloaded.count(id) > 0
		|| fDownloading.count(id) > 0)
		return;
	BString folder = Downloads::Folder();
	if (folder.IsEmpty())
		return;

	// the picture now, while it is in the cache
	Downloads::KeepPicture(fWorker->Cache(), id.String());
	BMessage download(*message);
	if (!download.HasInt32("percent"))
		download.SetInt32("percent", 0);
	// paused it stays so, when Cinema starts again; the others wait for
	// their turn
	BString state = download.GetString("state", "");
	download.SetString("state", state == kDownloadPaused ? kDownloadPaused
		: kDownloadQueued);
	download.RemoveName("which");
	fDownloading[id] = download;
	fDownloadOrder.push_back(id);
	int32 percent = download.GetInt32("percent", 0);
	fGrid->SetProgress(id, percent);
	fHome->SetProgress(id, percent);
	fDetail->SetProgress(id.String(), percent);
	_StartDownloads();
	_SavePending();
	_DownloadChanged(id);
	if (_ShowingDownloads())
		_ShowDownloads();
}


/*!	The downloads waiting, started while fewer than a few go: each takes
	the network, and a torrent the processor too.
*/
void
CinemaWindow::_StartDownloads()
{
#if defined(__arm__)
	static const int32 kMostDownloads = 2;
#else
	static const int32 kMostDownloads = 3;
#endif
	int32 going = 0;
	for (const auto& entry : fDownloading) {
		BString state = entry.second.GetString("state", "");
		if (state == kDownloadActive || state == kDownloadPausing
			|| state == kDownloadPauseLater)
			going++;
	}
	BString folder = Downloads::Folder();
	for (const BString& id : fDownloadOrder) {
		if (going >= kMostDownloads || folder.IsEmpty())
			break;
		auto download = fDownloading.find(id);
		if (download == fDownloading.end()
			|| strcmp(download->second.GetString("state", ""), kDownloadQueued) != 0)
			continue;
		download->second.SetString("state", kDownloadActive);
		fHelper->Download(id.String(), folder.String(),
			download->second.GetString("provider",
				_ProviderOf(id).String()));
		going++;
		_DownloadChanged(id);
	}
}


/*!	A new helper: what the one before was downloading waits for its turn
	again (a paused one stays paused, one to pause later pauses), then the
	first ones start.
*/
void
CinemaWindow::_RequeueDownloads()
{
	for (auto& entry : fDownloading) {
		BString state = entry.second.GetString("state", "");
		// the torrent being watched goes on, paused later or not
		bool watched = fPlayerShown && fPlayingId == entry.first;
		if (state == kDownloadActive || (state == kDownloadPauseLater && watched))
			entry.second.SetString("state", kDownloadQueued);
		else if (state == kDownloadPausing || state == kDownloadPauseLater)
			entry.second.SetString("state", kDownloadPaused);
		_DownloadChanged(entry.first);
	}
	_StartDownloads();
	_SavePending();
}


/*!	The channel the helper makes of the news channels chosen in the
	settings (or the default ones): ":news:<id>,<id>...", or
	":news:popular:<id>,<id>..." for the most viewed of the month first;
	empty for none, and the News tab searches then.
*/
BString
CinemaWindow::_NewsChannel(const char* order)
{
	Settings settings = Settings::Load();
	std::vector<BString> channels = settings.newsChannelsSet
		? settings.newsChannels : DefaultNewsChannels();
	if (channels.empty())
		return "";
	BString channel(":news:");
	if (strcmp(order, "popular") == 0)
		channel << "popular:";
	for (size_t i = 0; i < channels.size(); i++) {
		if (i > 0)
			channel << ",";
		channel << channels[i];
	}
	return channel;
}


/*!	The short delta places after (before, if negative) the one of id, in
	the list or the shelf of the home that has it.
*/
bool
CinemaWindow::_ShortNear(const BString& id, int32 delta, MediaItem& short_)
{
	if (!fGrid->NeighbourOf(id.String(), delta, short_)
		&& !fHome->NeighbourOf(id.String(), delta, short_))
		return false;
	return short_.shortVideo;
}


/*!	The short after (or before) the one playing, played in its place. */
bool
CinemaWindow::_PlayShort(int32 delta)
{
	MediaItem next;
	if (!_ShortNear(fPlayingId, delta, next))
		return false;
	_SavePosition();
	// the one played chosen in the list, for Esc to come back to it
	fGrid->Select(next.id);
	fHome->Select(next.id);
	BMessage play(kMsgPlay);
	play.AddString("id", next.id);
	play.AddString("title", next.title);
	play.AddString("provider", next.provider);
	play.AddString("kind", next.kind);
	play.AddString("channel", next.channel);
	play.AddString("channel id", next.channelId);
	play.AddInt32("duration", next.duration);
	play.AddBool("short", true);
	PostMessage(&play);
	return true;
}


/*!	The order of a tab that searches, from its menu: "newest" first,
	"relevant" first or "popular" (the most viewed of the month); kept in
	the file of the tabs, and shown at once.
*/
void
CinemaWindow::_SetCategoryOrder(int32 index, const char* order)
{
	if (index < 0 || index >= (int32)fCategories.size()
		|| fCategories[index].IsChannel())
		return;
	fCategories[index].order = order;
	SaveCategories(fCategories);
	fCategoryBar->SetCategories(fCategories);
	// its shelf of the home asked again, the others left as they are
	auto shelf = fCategoryShelves.find(index);
	if (fHomeLoaded && shelf != fCategoryShelves.end()) {
		for (auto request = fHomeRequests.begin();
				request != fHomeRequests.end();) {
			if (request->second == shelf->second)
				request = fHomeRequests.erase(request);
			else
				request++;
		}
		// the news: the newest first unless the most viewed are chosen
		fHome->SetShelfOrder(shelf->second, fCategories[index].news
			&& strcmp(order, "popular") != 0 ? "newest" : order);
		fHome->SetShelfMessage(shelf->second, B_TRANSLATE(
			"Looking for the videos" B_UTF8_ELLIPSIS));
		int32 generation = --fHomeGeneration;
		fHomeRequests[generation] = shelf->second;
		fHomeQueue.push_front({generation, shelf->second, index});
		_StartHomeRequests();
	} else
		fHomeLoaded = false;
	if (fCategoryBar->Selected() == fCategoryBar->CategoryTab(index))
		_ShowCategory(index);
}


/*!	A torrent wanted on the screen: it plays only as it downloads, so it
	starts now, waiting or paused, even past the others going.
*/
void
CinemaWindow::_StartDownloadNow(const BString& id)
{
	auto download = fDownloading.find(id);
	if (download == fDownloading.end())
		return;
	BString state = download->second.GetString("state", "");
	if (state != kDownloadQueued && state != kDownloadPaused)
		return;
	download->second.SetString("state", kDownloadActive);
	fHelper->Download(id.String(), Downloads::Folder().String(),
		download->second.GetString("provider", _ProviderOf(id).String()));
	_SavePending();
	_DownloadChanged(id);
}


/*!	A download no longer on its way: out of the queue, and the next one
	started.
*/
void
CinemaWindow::_ForgetDownload(const BString& id)
{
	fDownloadOrder.erase(std::remove(fDownloadOrder.begin(),
		fDownloadOrder.end(), id), fDownloadOrder.end());
	_StartDownloads();
}


/*!	What the tile of a download says, its state changed. */
void
CinemaWindow::_DownloadChanged(const BString& id)
{
	auto download = fDownloading.find(id);
	if (download == fDownloading.end())
		return;
	fGrid->SetStatus(id, _DownloadStatus(download->second).String());
	fGrid->SetDownloadState(id, download->second.GetString("state", ""));
}


/*!	The downloads on their way, for when Cinema starts again. */
void
CinemaWindow::_SavePending()
{
	// all of them, in their order: a paused one stays paused, the others
	// go on (aria2c and yt-dlp from what they had got)
	std::vector<BMessage> torrents;
	for (const BString& id : fDownloadOrder) {
		auto entry = fDownloading.find(id);
		if (entry == fDownloading.end())
			continue;
		BMessage download(entry->second);
		download.what = kMsgDownload;
		BString state = download.GetString("state", "");
		download.SetString("state", state == kDownloadPaused
			|| state == kDownloadPausing
			|| state == kDownloadPauseLater ? kDownloadPaused : kDownloadQueued);
		torrents.push_back(download);
	}
	Downloads::SavePending(torrents);
}


void
CinemaWindow::_Downloaded(BMessage* message)
{
	BString id = message->GetString("id", "");
	auto downloading = fDownloading.find(id);
	if (downloading == fDownloading.end())
		return;
	BMessage video = downloading->second;
	fDownloading.erase(downloading);
	_ForgetDownload(id);
	_SavePending();
	// the torrent playing as it came: all of it there now
	if (fPlayerShown && id == fPlayingId
		&& strcmp(video.GetString("provider", ""), "torrent") == 0)
		fPlayerView->SetAvailable(BString().SetTo('9', 160).String());

	Downloads::Describe(message->GetString("path", ""), video);
	// put in Films, Series or Videos, with a picture of its own
	fSettings = Settings::Load();
	if (fSettings.organizeDownloads)
		_Organize(id.String(), message->GetString("path", ""), video);
	if (strcmp(video.GetString("provider", ""), "torrent") == 0) {
		size_t before = fCategories.size();
		_AddLibraryTabs();
		if (fCategories.size() != before) {
			SaveCategories(fCategories);
			fCategoryBar->SetCategories(fCategories);
			fHomeLoaded = false;
		}
	}
	fDownloaded[id] = message->GetString("path", "");
	fGrid->SetDownloaded(id, true);
	fHome->SetDownloaded(id.String(), true);
	fDetail->SetDownloaded(id.String(), true);
	fHomeLoaded = false;
	if (_ShowingDownloads())
		_ShowDownloads();

	BNotification notification(B_INFORMATION_NOTIFICATION);
	notification.SetGroup(B_TRANSLATE_SYSTEM_NAME("Cinema"));
	notification.SetTitle(B_TRANSLATE("Video downloaded"));
	// in place of the progress of a torrent
	notification.SetMessageID(id);
	notification.SetContent(video.GetString("title", ""));
	notification.Send();
}


void
CinemaWindow::_DownloadFailed(BMessage* message)
{
	BString id = message->GetString("id", "");
	auto downloading = fDownloading.find(id);
	if (downloading == fDownloading.end())
		return;
	BString title = downloading->second.GetString("title", "");
	fDownloading.erase(downloading);
	_ForgetDownload(id);
	_SavePending();
	fGrid->SetProgress(id, -1);
	fGrid->SetStatus(id, "");
	fGrid->SetDownloadState(id, "");
	fHome->SetProgress(id, -1);
	fDetail->SetProgress(id.String(), -1);
	if (_ShowingDownloads())
		_ShowDownloads();

	BNotification notification(B_ERROR_NOTIFICATION);
	notification.SetGroup(B_TRANSLATE_SYSTEM_NAME("Cinema"));
	notification.SetTitle(B_TRANSLATE("The video could not be downloaded"));
	notification.SetMessageID(id);
	notification.SetContent(title);
	notification.Send();
}


void
CinemaWindow::_Trash(BMessage* message)
{
	BString id = message->GetString("id", "");
	BString path = message->GetString("path", "");
	auto file = fDownloaded.find(id);
	if (path.IsEmpty() && file != fDownloaded.end())
		path = file->second;

	// asked first: the answer comes back as this message, with "which"
	if (!message->GetBool("asked", false)) {
		BString title = message->GetString("title", "");
		if (title.IsEmpty())
			title = BPath(path.String()).Leaf();
		BString text(B_TRANSLATE("Move \"%title%\" to the Trash?"));
		text.ReplaceFirst("%title%", title);
		BAlert* alert = new BAlert(B_TRANSLATE_SYSTEM_NAME("Cinema"), text.String(),
			B_TRANSLATE("Cancel"), B_TRANSLATE("Move to Trash"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		BMessage* answer = new BMessage(*message);
		answer->AddBool("asked", true);
		if (!path.IsEmpty() && !answer->HasString("path"))
			answer->AddString("path", path);
		alert->Go(new BInvoker(answer, this));
		return;
	}
	if (message->GetInt32("which", 0) != 1)
		return;

	status_t status = Downloads::MoveToTrash(path.String());
	if (status != B_OK) {
		BString text(B_TRANSLATE("The video could not be moved to the Trash: "
			"%error%"));
		text.ReplaceFirst("%error%", strerror(status));
		(new BAlert(B_TRANSLATE_SYSTEM_NAME("Cinema"), text.String(), B_TRANSLATE("OK")))->Go(NULL);
		return;
	}
	_Trashed(id);
}


/*!	A download put in order by the helper (organize): in a folder of
	Films, Series or Videos of ~/Cinema, named as TMDB names it when there
	is a key, its picture a poster or a frame; the library reads those
	folders.
*/
void
CinemaWindow::_Organize(const char* id, const char* path,
	const BMessage& video)
{
	BMessage names;
	names.AddString("movies", B_TRANSLATE_COMMENT("Films",
		"the folder of the films downloaded"));
	names.AddString("series", B_TRANSLATE_COMMENT("Series",
		"the folder of the series downloaded"));
	names.AddString("videos", B_TRANSLATE_COMMENT("Videos",
		"the folder of the other videos downloaded, by channel"));
	names.AddString("season", B_TRANSLATE_COMMENT("Season %d",
		"the folder of a season of a series downloaded"));
	names.AddString("podcasts", B_TRANSLATE_COMMENT("Podcasts",
		"the folder of the podcasts downloaded, by podcast"));
	fHelper->Organize(id, path, Downloads::Folder().String(), video, names);
}


void
CinemaWindow::_Organized(BMessage* message)
{
	BString id = message->GetString("id", "");
	BString from = message->GetString("from", "");
	BString path = message->GetString("path", "");
	BString picture = message->GetString("picture", "");
	if (path.IsEmpty())
		return;
	if (!picture.IsEmpty())
		Downloads::SetPicture(id.String(), picture.String());
	if (path != from) {
		fDownloaded[id] = path;
		if (fPlayerShown && fPlayingAddress == from)
			fPlayingAddress = path;
	}
	// a film or an episode: the tabs of the library, once (the helper
	// says which, whatever its folders are named)
	BString section = message->GetString("section", "");
	if (section == "movies" || section == "series") {
		size_t before = fCategories.size();
		_AddLibraryTabs();
		if (fCategories.size() != before) {
			SaveCategories(fCategories);
			fCategoryBar->SetCategories(fCategories);
		}
	}
	fHomeLoaded = false;
	if (_ShowingDownloads())
		_ShowDownloads();
}


/*!	A download gone to the Trash: no longer shown as downloaded. */
void
CinemaWindow::_Trashed(const BString& id)
{
	fHomeLoaded = false;
	fDetail->SetDownloaded(id.String(), false);
	fGrid->SetDownloaded(id.String(), false);
	fHome->SetDownloaded(id.String(), false);
	fDownloaded.erase(id);
	if (_ShowingDownloads())
		_ShowDownloads();
	else if ((fDetailsShown ? fDetailsReturn : fCard) == 2) {
		// the home, under the page of the video too: its shelf of the
		// downloads without the one gone
		_LoadHome();
	}
}


/*!	A download copied, or moved, to the network folder of the settings
	(an FTP folder, such as the disk of a FRITZ!Box), its progress in a
	notification. Moved, it goes to the Trash only once the copy there is
	whole.
*/
void
CinemaWindow::_Upload(BMessage* message)
{
	BString path = message->GetString("path", "");
	if (path.IsEmpty())
		return;
	fSettings = Settings::Load();
	if (fSettings.networkFolder.IsEmpty()) {
		BAlert* alert = new BAlert(B_TRANSLATE_SYSTEM_NAME("Cinema"), B_TRANSLATE("Choose the network "
			"folder first, in the settings: an address such as "
			"ftp://192.168.178.1/USB/Video, with its user and password."),
			B_TRANSLATE("Cancel"), B_TRANSLATE("Settings" B_UTF8_ELLIPSIS));
		alert->SetShortcut(0, B_ESCAPE);
		alert->Go(new BInvoker(new BMessage(kMsgShowSettings), this));
		return;
	}
	if (fUploads.find(path) != fUploads.end())
		return;
	fUploads[path] = *message;
	fHelper->Upload(path.String(), path.String(),
		fSettings.networkFolder.String(), fSettings.networkUser.String(),
		Settings::NetworkPassword().String());

	BNotification notification(B_PROGRESS_NOTIFICATION);
	notification.SetGroup(B_TRANSLATE_SYSTEM_NAME("Cinema"));
	notification.SetTitle(message->GetBool("move", false)
		? B_TRANSLATE("Moving to the network folder")
		: B_TRANSLATE("Copying to the network folder"));
	notification.SetMessageID(BString("upload ") << path);
	notification.SetContent(message->GetString("title", ""));
	notification.SetProgress(0);
	notification.Send();
}


void
CinemaWindow::_Uploaded(BMessage* message)
{
	BString path = message->GetString("id", "");
	auto upload = fUploads.find(path);
	if (upload == fUploads.end())
		return;
	BMessage asked = upload->second;
	fUploads.erase(upload);
	bool move = asked.GetBool("move", false);
	bool ok = message->GetBool("ok", false);

	BNotification notification(ok ? B_INFORMATION_NOTIFICATION
		: B_ERROR_NOTIFICATION);
	notification.SetGroup(B_TRANSLATE_SYSTEM_NAME("Cinema"));
	notification.SetMessageID(BString("upload ") << path);
	BString content(asked.GetString("title", ""));
	if (ok) {
		notification.SetTitle(move
			? B_TRANSLATE("Moved to the network folder")
			: B_TRANSLATE("Copied to the network folder"));
	} else {
		notification.SetTitle(B_TRANSLATE("Not copied to the network folder"));
		content << "\n" << message->GetString("error", "");
	}
	notification.SetContent(content);
	notification.Send();

	// moved: the file here goes once the one there is whole
	if (ok && move && Downloads::MoveToTrash(path.String()) == B_OK)
		_Trashed(asked.GetString("id", ""));
}


/*!	A magnet link, or a .torrent file (a path or an address): downloaded
	with BitTorrent like a video of the other providers, with its progress
	in a notification since it is in no list yet.
*/
void
CinemaWindow::_AddTorrent(const char* source)
{
	// sent from the browser or Tracker, maybe with Cinema behind them
	if (IsMinimized())
		Minimize(false);
	Activate();

	// until the helper tells its providers, let it try
	bool supported = fProviders.empty();
	for (const Provider& provider : fProviders)
		if (provider.id == "torrent")
			supported = true;
	if (!supported) {
		BString text(B_TRANSLATE("BitTorrent downloads need aria2c, which is "
			"not installed."));
		const char* question = B_TRANSLATE("Install it now? pkgman asks "
			"before it changes anything, in a Terminal window.");
		const char* install = B_TRANSLATE("Install");
		const char* notNow = B_TRANSLATE("Not now");
#if defined(__arm__) || defined(__aarch64__)
		// no package of it for ARM
		(void)question;
		(void)install;
		(void)notNow;
		(new BAlert(B_TRANSLATE_SYSTEM_NAME("Cinema"), text.String(), B_TRANSLATE("OK")))->Go(NULL);
#else
		text << "\n\n" << question;
		BAlert* alert = new BAlert(B_TRANSLATE_SYSTEM_NAME("Cinema"), text.String(), install, notNow);
		// only if asked: Enter and Esc leave things as they are
		alert->SetShortcut(1, B_ESCAPE);
		BMessage* chosen = new BMessage(kMsgInstallHelper);
		chosen->AddString("packages", "cmd:aria2c");
		// opened once the helper, started again, has it
		fPendingTorrent = source;
		alert->Go(new BInvoker(chosen, this));
#endif
		return;
	}

	// the name the link gives, or the one of the file
	BString title;
	BString text(source);
	if (text.StartsWith("magnet:")) {
		int32 start = text.FindFirst("dn=");
		if (start >= 0) {
			int32 end = text.FindFirst('&', start);
			if (end < 0)
				end = text.Length();
			text.CopyInto(title, start + 3, end - start - 3);
			title.ReplaceAll('+', ' ');
			title = BUrl::UrlDecode(title);
		}
	} else {
		int32 slash = text.FindLast('/');
		text.CopyInto(title, slash + 1, text.Length() - slash - 1);
		title.RemoveLast(".torrent");
	}
	if (title.IsEmpty())
		title = "BitTorrent";

	BMessage download(kMsgDownload);
	download.AddString("id", source);
	download.AddString("provider", "torrent");
	download.AddString("kind", "video");
	download.AddString("title", title);
	download.AddString("channel", "BitTorrent");
	download.AddString("channel id", "");
	download.AddInt32("duration", 0);
	_Download(&download);
	// and watched meanwhile: the helper plays it as its pieces come, in
	// order, from the start; asked first over a video playing, which it
	// would close
	BMessage play(download);
	play.what = kMsgPlay;
	if (fPlayerShown) {
		BString text(B_TRANSLATE("\"%title%\" is downloading. Watch it now, "
			"closing the video playing, or later from the downloads?"));
		text.ReplaceFirst("%title%", title.String());
		BAlert* alert = new BAlert(B_TRANSLATE_SYSTEM_NAME("Cinema"), text.String(),
			B_TRANSLATE("Watch now"), B_TRANSLATE("Later"));
		alert->SetShortcut(1, B_ESCAPE);
		BMessage* chosen = new BMessage(play);
		chosen->what = kMsgWatchTorrent;
		alert->Go(new BInvoker(chosen, this));
		return;
	}
	// where it can be followed, and stopped
	_ShowDownloads();
	PostMessage(&play);
}


/*!	How far a download is, as its tile says it: "12.3MiB of 700.1MiB ·
	1.2MiB/s · 8 sources · 9m31s left", with what is known of it.
*/
BString
CinemaWindow::_DownloadStatus(const BMessage& download) const
{
	BString state = download.GetString("state", "");
	if (state == kDownloadQueued)
		return B_TRANSLATE("Waiting for its turn");
	if (state == kDownloadPauseLater)
		return B_TRANSLATE("Pauses when you stop watching it");
	BString status;
	BString done = download.GetString("done", "");
	BString total = download.GetString("total", "");
	if (!done.IsEmpty() && !total.IsEmpty() && total != "0B") {
		status = B_TRANSLATE("%done% of %total%");
		status.ReplaceFirst("%done%", done);
		status.ReplaceFirst("%total%", total);
	} else if (!done.IsEmpty())
		status = done;
	else
		status.SetToFormat("%" B_PRId32 "%%", download.GetInt32("percent", 0));

	if (state == kDownloadPaused || state == kDownloadPausing) {
		BString paused(state == kDownloadPaused ? B_TRANSLATE("Paused")
			: B_TRANSLATE("Pausing" B_UTF8_ELLIPSIS));
		paused << " · " << status;
		return paused;
	}
	BString speed = download.GetString("speed", "");
	if (!speed.IsEmpty())
		status << " · " << speed << "/s";
	int32 peers = download.GetInt32("peers", -1);
	if (peers >= 0) {
		BString text(B_TRANSLATE("%peers% sources"));
		BString number;
		number << peers;
		text.ReplaceFirst("%peers%", number);
		status << " · " << text;
	}
	BString eta = download.GetString("eta", "");
	if (!eta.IsEmpty()) {
		BString text(B_TRANSLATE("%eta% left"));
		text.ReplaceFirst("%eta%", eta);
		status << " · " << text;
	}
	return status;
}


void
CinemaWindow::_DownloadCancelled(BMessage* message)
{
	BString id = message->GetString("id", "");
	auto downloading = fDownloading.find(id);
	if (downloading == fDownloading.end())
		return;
	fDownloading.erase(downloading);
	_ForgetDownload(id);
	_SavePending();
	fGrid->SetProgress(id, -1);
	fGrid->SetStatus(id, "");
	fHome->SetProgress(id, -1);
	fDetail->SetProgress(id.String(), -1);
	if (_ShowingDownloads())
		_ShowDownloads();
}


/*!	A folder becomes a tab of the videos in it, a .torrent file is
	downloaded, a video is played.
*/
void
CinemaWindow::_AddFolder(const char* path)
{
	for (size_t i = 0; i < fCategories.size(); i++) {
		if (fCategories[i].provider == "local"
			&& fCategories[i].channel == path) {
			_ShowCategory(i);
			return;
		}
	}
	Category category;
	category.name = BPath(path).Leaf();
	category.provider = "local";
	category.channel = path;
	fCategories.push_back(category);

	_AddLibraryTabs();
	SaveCategories(fCategories);
	fCategoryBar->SetCategories(fCategories);
	fHomeLoaded = false;
	_ShowCategory(fCategories.size() - 1);
}


/*!	A star given or taken away; the favorites have a tab of their own,
	first, from the first one on.
*/
void
CinemaWindow::_ToggleFavorite(BMessage* message)
{
	BString id = message->GetString("id", "");
	bool favorite = Favorites::Toggle(*message);
	fGrid->SetFavorite(id.String(), favorite);
	fHome->SetFavorite(id.String(), favorite);
	fDetail->SetFavorite(id.String(), favorite);
	if (fPlayerShown && id == fPlayingId)
		fPlayerView->SetFavorite(favorite ? 1 : 0);
	fHomeLoaded = false;

	int32 index = -1;
	for (size_t i = 0; i < fCategories.size(); i++) {
		if (fCategories[i].provider == "favorites")
			index = i;
	}
	if (index < 0 && favorite) {
		Category category;
		category.name = B_TRANSLATE("Favorites");
		category.provider = "favorites";
		category.channel = "all";
		fCategories.insert(fCategories.begin(), category);
		int32 selected = fCategoryBar->Selected();
		SaveCategories(fCategories);
		fCategoryBar->SetCategories(fCategories);
		// the tab chosen moved one on
		if (selected >= fCategoryBar->CategoryTab(0))
			fCategoryBar->SetSelected(selected + 1);
		// so did the shelves of the home, which find them by their place
		_HomeChanged();
		return;
	}
	// the favorites shown: without the one taken away
	if (index >= 0 && fCard == 0
		&& fCategoryBar->Selected() == fCategoryBar->CategoryTab(index))
		_ShowCategory(index);
}


/*!	Once, a tab with the free channels of the country of the system: if
	it is taken away, it does not come back.
*/
void
CinemaWindow::_OfferTv()
{
	if (fSettings.tvOffered)
		return;
	fSettings.tvOffered = true;
	fSettings.Save();
	BString country = TvLists::SystemCountry();
	if (country.IsEmpty())
		return;
	BString address = TvLists::Address(country);
	for (const Category& existing : fCategories) {
		if (existing.provider == "iptv" && existing.channel == address)
			return;
	}
	Category category;
	category.name = B_TRANSLATE("TV");
	category.provider = "iptv";
	category.channel = address;
	fCategories.push_back(category);
	SaveCategories(fCategories);
	fCategoryBar->SetCategories(fCategories);
}


/*!	A tab of YouTube's shorts, added once; taken away, it stays away. */
void
CinemaWindow::_OfferShorts()
{
	if (fSettings.shortsOffered)
		return;
	fSettings.shortsOffered = true;
	Settings saved = Settings::Load();
	saved.shortsOffered = true;
	saved.Save();
	for (const Category& existing : fCategories) {
		if (existing.shorts)
			return;
	}
	Category category;
	category.name = B_TRANSLATE("Shorts");
	category.query = B_TRANSLATE_COMMENT("shorts",
		"searched on YouTube for the tab of the shorts");
	category.shorts = true;
	// after the searches of the examples, before the channels
	size_t at = 0;
	for (size_t i = 0; i < fCategories.size(); i++) {
		if (!fCategories[i].IsChannel())
			at = i + 1;
	}
	fCategories.insert(fCategories.begin() + at, category);
	SaveCategories(fCategories);
	fCategoryBar->SetCategories(fCategories);
}


/*!	A search tab shows the shorts of its search, or its videos again. */
void
CinemaWindow::_SetCategoryShorts(int32 index, bool shorts)
{
	if (index < 0 || index >= (int32)fCategories.size()
		|| fCategories[index].IsChannel())
		return;
	fCategories[index].shorts = shorts;
	// in the same order as before
	BString order = fCategories[index].order;
	_SetCategoryOrder(index, order.String());
}


/*!	The video servers of the home network (DLNA), found by the helper: a
	tab of them, added once; taken away, it stays away.
*/
void
CinemaWindow::_OfferHomeNetwork()
{
	if (fSettings.homeNetworkOffered)
		return;
	fSettings = Settings::Load();
	fSettings.homeNetworkOffered = true;
	fSettings.Save();
	for (const Category& existing : fCategories) {
		if (existing.provider == "dlna")
			return;
	}
	Category category;
	category.name = B_TRANSLATE("Home network");
	category.provider = "dlna";
	category.channel = "servers";
	fCategories.push_back(category);
	SaveCategories(fCategories);
	fCategoryBar->SetCategories(fCategories);
}


/*!	A tab with the channels of a list M3U, an address or a file. */
void
CinemaWindow::_AddTvList(const char* address, const char* name)
{
	BString list(address);
	list.Trim();
	if (list.IsEmpty())
		return;
	int32 lists = 0;
	for (size_t i = 0; i < fCategories.size(); i++) {
		if (fCategories[i].provider != "iptv")
			continue;
		if (fCategories[i].channel == list) {
			_ShowCategory(i);
			return;
		}
		lists++;
	}
	Category category;
	if (name != NULL && name[0] != '\0')
		category.name = name;
	else {
		category.name = B_TRANSLATE("TV");
		if (lists > 0)
			category.name << " " << lists + 1;
	}
	category.provider = "iptv";
	category.channel = list;
	fCategories.push_back(category);

	SaveCategories(fCategories);
	fCategoryBar->SetCategories(fCategories);
	fHomeLoaded = false;
	_ShowCategory(fCategories.size() - 1);
}


void
CinemaWindow::_Dropped(BMessage* message)
{
	// a link dragged from a browser or text: a magnet link, or the address
	// of a .torrent
	BString text;
	const void* data;
	ssize_t size;
	if (message->FindString("be:url", &text) != B_OK
		&& message->FindData("text/plain", B_MIME_TYPE, &data, &size) == B_OK)
		text.SetTo((const char*)data, size);
	text.Trim();
	if (text.IStartsWith("magnet:") || (text.IStartsWith("http")
			&& text.IEndsWith(".torrent") && text.FindFirst('\n') < 0)) {
		_AddTorrent(text.String());
		return;
	}
	if (IsFeedAddress(text)) {
		_AddPodcast(text.String());
		return;
	}

	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		BEntry entry(&ref, true);
		BPath path;
		if (entry.GetPath(&path) != B_OK)
			continue;
		BString name(path.Leaf());
		if (entry.IsDirectory())
			_AddFolder(path.Path());
		else if (name.IEndsWith(".torrent"))
			_AddTorrent(path.Path());
		else if (name.IEndsWith(".m3u") || name.IEndsWith(".m3u8")) {
			_AddTvList(path.Path());
			_SendFolders();
		} else
			_Play(path.Path(), path.Leaf());
	}
}


void
CinemaWindow::_OpenPlayer(const char* address, const char* title,
	const char* id)
{
	// the same video opened again (another size of it): still a short if
	// it was one
	bool again = fPlayerShown && fPlayingId == id;
	if (fPlayerShown)
		_ClosePlayer();
	fPlayingId = id;
	fPlayingAddress = address;
	fPlayingTitle = title;
	fPlayingKind = fNextKind;
	fNextKind = "";
	fPlayingShort = fNextShort || (again && fPlayingShort);
	fNextShort = false;
	fPlayerView->SetShorts(fPlayingShort);
	fPlayerReturn = fCard;
	fCards->SetVisibleItem(3);
	fCard = 3;
	fPlayerShown = true;
	_UpdateTopBar();
	fPlayerView->Start(title);
	// a star to give to what has a page of its own: not to live TV, nor
	// to an address played as it is
	if (fPlayingItem.id == fPlayingId && !fPlayingId.IsEmpty()
		&& fPlayingKind != "live" && !LiveAddress::Is(address))
		fPlayerView->SetFavorite(Favorites::Has(id) ? 1 : 0);
	else
		fPlayerView->SetFavorite(-1);
	fPlayerView->MakeFocus(true);
	// the overlay of the video before goes before its bitmap
	fPlayerView->ClearOverlay();
	// a video of YouTube made smaller goes on from where it was
	// a short always from its start, as on YouTube: the one before, gone
	// back to, would end at once otherwise
	bigtime_t at = fSettings.resume && !fPlayingShort
		? Positions::ResumeAt(id) : 0;
	if (fOpenAt >= 0 && fLowered == id)
		at = fOpenAt;
	fOpenAt = -1;
	fPlayer->Open(address, at);
	fPlayerView->RefreshSubtitles();

	fSubtitlesAsked.clear();
	fSubtitleRetries.clear();
	if (!fPlayingId.IsEmpty() && address[0] != '/'
		&& fPlayingKind != "live" && !LiveAddress::Is(address)) {
		fHelper->Subtitles(fPlayingId.String(),
			_ProviderOf(fPlayingId).String(), fPlayingKind.String());
	}

	delete fPlayerSaver;
	BMessage save(kMsgPlayerSave);
	fPlayerSaver = new BMessageRunner(BMessenger(this), &save, 5000000);
}


void
CinemaWindow::_SavePosition()
{
	// live, there is nowhere to go back to
	if (fPlayingKind == "live")
		return;
	if (fPlayerShown && fPlayer->IsOpen() && !fPlayingId.IsEmpty())
		Positions::Set(fPlayingId, fPlayer->Position(), fPlayer->Duration());
}


void
CinemaWindow::_ClosePlayer(bool save)
{
	fHelper->SetWatching(false);
	if (!fPlayerShown)
		return;
	// another size of it on its way (+ or -, the processor): not wanted
	// any more, nor where it was to start
	if (fWaiting == fPlayingId) {
		fWaiting = "";
		fGrid->SetBusy(NULL);
		fHome->ClearBusy();
	}
	fOpenAt = -1;
	// a download paused while it was watched: paused now
	auto watched = fDownloading.find(fPlayingId);
	if (watched != fDownloading.end() && strcmp(watched->second.GetString(
			"state", ""), kDownloadPauseLater) == 0) {
		watched->second.SetString("state", kDownloadPausing);
		fHelper->Pause(fPlayingId.String());
		_DownloadChanged(fPlayingId);
	}
	if (save)
		_SavePosition();
	delete fPlayerSaver;
	fPlayerSaver = NULL;
	fPlayerView->ClearOverlay();
	fPlayer->Close();
	// hidden while it got ready: its volume back, and the window left where
	// it was browsed
	bool hidden = fPlayerHidden;
	if (hidden) {
		fPlayerHidden = false;
		fPlayer->SetVolume(fHiddenVolume);
	}
	// the volume, for the next videos and the next time Cinema starts
	if (fabsf(fPlayer->Volume() - fSettings.volume) > 0.01f) {
		fSettings = Settings::Load();
		fSettings.volume = fPlayer->Volume();
		fSettings.Save();
	}
	fSubtitlesAsked.clear();
	fSubtitleRetries.clear();
	fPlayerShown = false;
	if (fFullScreen)
		_DirectSync();
	_UpdateTopBar();
	if (!hidden) {
		fCards->SetVisibleItem(fPlayerReturn);
		fCard = fPlayerReturn;
	}
	Positions::Position position = Positions::Get(fPlayingId);
	fGrid->SetWatched(fPlayingId, position.watched, position.duration > 0
		? (int32)(position.position * 1000 / position.duration) : 0);
	if (!hidden)
		_FocusContent();
}


void
CinemaWindow::_RequestSubtitle(const char* language, bool automatic)
{
	if (!fPlayerShown || fPlayingId.IsEmpty() || language == NULL
		|| language[0] == '\0')
		return;
	BString key(fPlayingId);
	key << "\n" << language << "\n" << (automatic ? "1" : "0");
	if (!fSubtitlesAsked.insert(key).second)
		return;
	fHelper->Subtitle(fPlayingId.String(), language, automatic,
		_ProviderOf(fPlayingId).String(), fPlayingKind.String());
}


void
CinemaWindow::_RequestSelectedSubtitle()
{
	if (!fPlayerShown)
		return;
	int32 index = fPlayer->SelectedSubtitle();
	SubtitleTrackInfo info;
	if (index < 0 || !fPlayer->SubtitleTrack(index, &info) || info.loaded)
		return;
	_RequestSubtitle(info.language.String(), info.automatic);
}


void
CinemaWindow::_ShowSettings()
{
	// open already: to the front, by a message (a pointer to it could be
	// to a window closing meanwhile); one that went is opened again
	if (fSettingsWindow.IsValid()
		&& fSettingsWindow.SendMessage(kMsgSettingsActivate) == B_OK)
		return;
	std::vector<BString> folders;
	for (const Category& category : fCategories) {
		if (category.provider == "local")
			folders.push_back(category.channel);
	}
	SettingsWindow* window = new SettingsWindow(BMessenger(this),
		fProviders, folders);
	fSettingsWindow = BMessenger(window);
	window->Show();
	// the lists of TV channels too
	_SendFolders();
}


void
CinemaWindow::_SendFolders()
{
	if (!fSettingsWindow.IsValid())
		return;
	BMessage folders(kMsgSettingsFolders);
	for (const Category& category : fCategories) {
		if (category.provider == "local")
			folders.AddString("path", category.channel);
		else if (category.provider == "iptv")
			folders.AddString("tv", category.channel);
	}
	fSettingsWindow.SendMessage(&folders);
}


void
CinemaWindow::_ShowAbout()
{
	BString text(B_TRANSLATE("Cinema: videos for Haiku and RenkuOS, from "
		"YouTube, the Internet Archive, PeerTube, BitTorrent and your own "
		"folders."));
	text << "\n\n© 2026 Andrea Bernardi\n"
		"https://github.com/atomozero/Cinema\n\n"
		"This product uses the TMDB API but is not endorsed or certified by "
		"TMDB.";
	BAlert* alert = new BAlert(B_TRANSLATE("About Cinema"), text.String(),
		B_TRANSLATE("OK"));
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


/*!	The Movies and TV series tabs, once: when a folder is added, or a
	torrent is downloaded.
*/
void
CinemaWindow::_AddLibraryTabs()
{
	for (const Category& existing : fCategories)
		if (existing.provider == "library")
			return;
	Category movies;
	movies.name = B_TRANSLATE("Movies");
	movies.provider = "library";
	movies.channel = "movies";
	fCategories.push_back(movies);
	Category series;
	series.name = B_TRANSLATE("TV series");
	series.provider = "library";
	series.channel = "series";
	fCategories.push_back(series);
}
