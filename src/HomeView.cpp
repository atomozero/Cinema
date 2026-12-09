/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 */


#include "HomeView.h"

#include <new>

#include <algorithm>

#include <Bitmap.h>
#include <Catalog.h>
#include <Cursor.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ScrollBar.h>
#include <ScrollView.h>
#include <Window.h>

#include "Messages.h"
#include "Style.h"
#include "VideoGrid.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Home"


using namespace Style;


static const float kBaseTileWidth = 210;
static const float kBaseHeaderHeight = 36;
static const float kBaseTop = 10;
static const float kBaseGap = 4;
static const float kBaseBottom = 8;
static const float kSeeAllSize = 14;


namespace {


class ShelfHeader : public BView {
public:
								ShelfHeader(const ShelfSpec& spec)
									:
									BView("shelf", B_WILL_DRAW
										| B_FULL_UPDATE_ON_RESIZE),
									fTitle(spec.title),
									fSeeAll(spec.seeAll),
									fCategory(spec.category),
									fOrder(spec.order),
									fUnchosen(spec.unchosen),
									fHover(false),
									fHoverIcon(-1)
									{
										SetViewColor(kBackground);
									}

			void				SetOrder(const char* order)
									{
										fOrder = order;
										Invalidate();
									}

	virtual	void				Draw(BRect updateRect)
									{
										BFont font = Font(20, true);
										BRect link = _LinkFrame();
										float space = link.IsValid()
											? link.Width() + S(16) : 0;
										space += _IconsWidth();
										BString title(fTitle);
										font.TruncateString(&title,
											B_TRUNCATE_END,
											Bounds().Width() - space);
										DrawText(this, title.String(),
											BPoint(0, S(24)), font, kText);

										for (int32 i = 0; i < _Icons(); i++)
											_DrawIcon(i);

										if (link.IsValid()) {
											BFont small = Font(kSeeAllSize);
											float baseline = S(23);
											DrawText(this,
												B_TRANSLATE("See all"),
												BPoint(link.left, baseline),
												small,
												fHover ? kText : kAccent);
											if (fHover) {
												SetHighColor(kText);
												StrokeLine(
													BPoint(link.left,
														baseline + S(2)),
													BPoint(link.right,
														baseline + S(2)));
											}
										}
									}

	virtual	void				MouseDown(BPoint where)
									{
										int32 buttons =
											B_PRIMARY_MOUSE_BUTTON;
										Window()->CurrentMessage()->FindInt32(
											"buttons", &buttons);
										if ((buttons
												& B_PRIMARY_MOUSE_BUTTON) == 0)
											return;
										int32 icon = _IconAt(where);
										if (icon >= 0) {
											// the order chosen again: back
											// to the usual one
											const char* order = kOrders[icon];
											if (fOrder == order
												&& fUnchosen == order)
												return;
											BMessage message(
												kMsgCategoryOrder);
											message.AddInt32("index",
												fCategory);
											message.AddString("order",
												fOrder == order
													? fUnchosen.String()
													: order);
											Window()->PostMessage(&message);
											return;
										}
										if (_LinkFrame().Contains(where))
											Window()->PostMessage(&fSeeAll);
									}

	virtual	void				MouseMoved(BPoint where,
										uint32 transit,
										const BMessage* dragMessage)
									{
										bool inside = transit != B_EXITED_VIEW;
										int32 icon = inside
											? _IconAt(where) : -1;
										if (icon != fHoverIcon) {
											fHoverIcon = icon;
											Invalidate();
											SetToolTip(icon < 0 ? NULL
												: icon == 0
												? B_TRANSLATE_CONTEXT(
													"Newest first",
													"Categories")
												: B_TRANSLATE_CONTEXT(
													"Most viewed this month",
													"Categories"));
										}
										bool hover = inside
											&& _LinkFrame().Contains(where);
										if (hover != fHover) {
											fHover = hover;
											Invalidate(_LinkFrame().
												InsetByCopy(-1, -S(2)));
										}
										BCursor cursor(fHover || icon >= 0
											? B_CURSOR_ID_FOLLOW_LINK
											: B_CURSOR_ID_SYSTEM_DEFAULT);
										SetViewCursor(&cursor);
									}

	virtual	BSize				MinSize()
									{
										return BSize(S(100),
											S(kBaseHeaderHeight));
									}

	virtual	BSize				PreferredSize()
									{
										return BSize(S(100),
											S(kBaseHeaderHeight));
									}

private:
	// the orders of the icons after the title: the newest first, the most
	// viewed of the month first
	static	const char*			kOrders[2];

			int32				_Icons() const
									{ return fCategory >= 0 ? 2 : 0; }

			float				_IconsWidth() const
									{
										return _Icons() > 0
											? S(14) + 2 * S(22) : 0;
									}

			BRect				_IconFrame(int32 i) const
									{
										BFont font = Font(20, true);
										float right = Bounds().Width()
											- _IconsWidth()
											- (_LinkFrame().IsValid()
												? _LinkFrame().Width()
													+ S(16) : 0);
										float left = std::min(
											font.StringWidth(fTitle.String()),
											right) + S(14) + i * S(22);
										float top = S(24) - S(15);
										return BRect(left, top,
											left + S(17), top + S(17));
									}

			int32				_IconAt(BPoint where) const
									{
										for (int32 i = 0; i < _Icons(); i++) {
											if (_IconFrame(i).InsetByCopy(
													-S(3), -S(3))
													.Contains(where))
												return i;
										}
										return -1;
									}

			void				_DrawIcon(int32 i)
									{
										BRect frame = _IconFrame(i);
										bool chosen = fOrder == kOrders[i];
										SetHighColor(chosen ? kAccent
											: fHoverIcon == i ? kText
											: kTextDim);
										SetPenSize(std::max(1.0f,
											(float)S(1.5)));
										if (i == 0) {
											// a calendar
											BRect page = frame.InsetByCopy(
												S(1), S(2));
											page.bottom = frame.bottom;
											StrokeRect(page);
											FillRect(BRect(page.left,
												page.top, page.right,
												page.top + S(4)));
											StrokeLine(BPoint(
												page.left + S(4),
												frame.top),
												BPoint(page.left + S(4),
													page.top + S(2)));
											StrokeLine(BPoint(
												page.right - S(4),
												frame.top),
												BPoint(page.right - S(4),
													page.top + S(2)));
											for (int32 row = 0; row < 2;
													row++) {
												for (int32 column = 0;
														column < 3;
														column++) {
													float x = page.left
														+ S(3) + column
														* (page.Width()
															- S(6)) / 2;
													float y = page.top
														+ S(8) + row * S(4);
													FillRect(BRect(x - 1,
														y - 1, x + 1,
														y + 1));
												}
											}
										} else {
											// an eye
											BRect eye = frame.InsetByCopy(0,
												S(3.5));
											StrokeArc(eye, 0, 180);
											StrokeArc(eye, 180, 180);
											BPoint center(
												(eye.left + eye.right) / 2,
												(eye.top + eye.bottom) / 2);
											FillEllipse(center, S(3),
												S(3));
										}
										SetPenSize(1);
									}

			BRect				_LinkFrame() const
									{
										if (fSeeAll.what == 0)
											return BRect();
										BFont font = Font(kSeeAllSize);
										float width = font.StringWidth(
											B_TRANSLATE("See all"));
										return BRect(Bounds().right - width,
											0, Bounds().right,
											Bounds().Height());
									}

			BString				fTitle;
			BMessage			fSeeAll;
			int32				fCategory;	// of the tabs, if its order can
											// be chosen; or -1
			BString				fOrder;
			BString				fUnchosen;
			bool				fHover;
			int32				fHoverIcon;
};


const char* ShelfHeader::kOrders[2] = { "newest", "popular" };


}	// namespace


HomeView::HomeView()
	:
	BView("home", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE
		| B_SCROLL_VIEW_AWARE),
	fFocusedShelf(0),
	fContentHeight(0),
	fLayingOut(false)
{
	SetViewColor(kBackground);
}


HomeView::~HomeView()
{
	_Clear();
}


void
HomeView::_Clear()
{
	for (Shelf& shelf : fShelves) {
		RemoveChild(shelf.group);
		delete shelf.group;
	}
	fShelves.clear();
}


void
HomeView::SetShelves(const std::vector<ShelfSpec>& shelves)
{
	_Clear();
	fMessage = "";
	for (const ShelfSpec& spec : shelves) {
		ShelfHeader* header = new ShelfHeader(spec);
		VideoGrid* row = new VideoGrid;
		row->SetShelfMode(S(kBaseTileWidth));
		// what was watched or downloaded has no views nor date: no line
		// kept empty for them
		bool compact = !spec.videos.empty();
		for (const MediaItem& video : spec.videos) {
			if (video.views > 0 || !video.date.IsEmpty())
				compact = false;
		}
		row->SetCompact(compact);
		float rowHeight = row->ShelfHeight();
		row->SetExplicitMinSize(BSize(B_SIZE_UNSET, rowHeight));
		row->SetExplicitMaxSize(BSize(B_SIZE_UNSET, rowHeight));
		if (!spec.videos.empty())
			row->SetVideos(spec.videos);
		else if (!spec.message.IsEmpty())
			row->SetMessage(spec.message);

		BGroupView* group = new BGroupView(B_VERTICAL, S(kBaseGap));
		group->SetViewColor(kBackground);
		BLayoutBuilder::Group<>(group)
			.SetInsets(S(24), S(kBaseTop), S(24), S(kBaseBottom))
			.Add(header)
			.Add(row);
		AddChild(group);
		fShelves.push_back({group, row, header});
	}
	ScrollTo(0, 0);
	_Relayout();
	Invalidate();
}


void
HomeView::SetShelfVideos(int32 index, const std::vector<MediaItem>& videos)
{
	if (index < 0 || index >= (int32)fShelves.size())
		return;
	fShelves[index].row->SetVideos(videos);
}


bool
HomeView::NeighbourOf(const char* id, int32 delta, MediaItem& neighbour) const
{
	for (const Shelf& shelf : fShelves) {
		if (shelf.row->NeighbourOf(id, delta, neighbour))
			return true;
	}
	return false;
}


void
HomeView::Select(const char* id)
{
	for (size_t i = 0; i < fShelves.size(); i++) {
		if (fShelves[i].row->HasVideo(id)) {
			fShelves[i].row->Select(id);
			fFocusedShelf = (int32)i;
			return;
		}
	}
}


void
HomeView::SetShelfOrder(int32 index, const char* order)
{
	if (index < 0 || index >= (int32)fShelves.size())
		return;
	static_cast<ShelfHeader*>(fShelves[index].header)->SetOrder(order);
}


void
HomeView::SetShelfMessage(int32 index, const char* message)
{
	if (index < 0 || index >= (int32)fShelves.size())
		return;
	fShelves[index].row->SetMessage(message);
}


size_t
HomeView::ShelfPictures() const
{
	for (const Shelf& shelf : fShelves) {
		if (shelf.row != NULL)
			return shelf.row->ShelfPictures();
	}
	return 6;
}


void
HomeView::SetPicture(const char* id, BBitmap* picture)
{
	// to the shelves that show it: the first takes it and keeps it, the
	// others get a copy of it (none when there is no memory for one)
	bool taken = false;
	for (Shelf& shelf : fShelves) {
		if (!shelf.row->WantsPicture(id))
			continue;
		BBitmap* copy = NULL;
		if (!taken)
			copy = picture;
		else if (picture != NULL) {
			copy = new(std::nothrow) BBitmap(picture);
			if (copy != NULL && copy->InitCheck() != B_OK) {
				delete copy;
				copy = NULL;
			}
		}
		shelf.row->SetPicture(id, copy);
		taken = true;
	}
	if (!taken)
		delete picture;
}


void
HomeView::SetProgress(const char* id, int32 progress)
{
	for (Shelf& shelf : fShelves)
		shelf.row->SetProgress(id, progress);
}


void
HomeView::SetFavorite(const char* id, bool favorite)
{
	for (Shelf& shelf : fShelves)
		shelf.row->SetFavorite(id, favorite);
}


void
HomeView::SetDownloaded(const char* id, bool downloaded)
{
	for (Shelf& shelf : fShelves)
		shelf.row->SetDownloaded(id, downloaded);
}


void
HomeView::SetBusy(const char* id, const char* title)
{
	int32 target = -1;
	for (size_t i = 0; i < fShelves.size(); i++)
		if (fShelves[i].row->IsFocus()
			&& fShelves[i].row->HasVideo(id)) {
			target = i;
			break;
		}
	if (target < 0)
		for (size_t i = 0; i < fShelves.size(); i++)
			if (fShelves[i].row->HasVideo(id)) {
				target = i;
				break;
			}
	for (size_t i = 0; i < fShelves.size(); i++)
		fShelves[i].row->SetBusy((int32)i == target ? title : NULL);
}


void
HomeView::ClearBusy()
{
	for (Shelf& shelf : fShelves)
		shelf.row->SetBusy(NULL);
}


void
HomeView::FailPending(const char* message)
{
	for (Shelf& shelf : fShelves)
		if (shelf.row->IsEmpty())
			shelf.row->SetMessage(message);
}


bool
HomeView::MoveFocus(const char* id, int32 delta)
{
	int32 current = -1;
	for (size_t i = 0; i < fShelves.size(); i++) {
		if (fShelves[i].row->IsFocus()
			&& fShelves[i].row->HasVideo(id)) {
			current = i;
			break;
		}
	}
	if (current < 0)
		for (size_t i = 0; i < fShelves.size(); i++)
			if (fShelves[i].row->HasVideo(id)) {
				current = i;
				break;
			}
	if (current < 0)
		return false;

	int32 target = std::max<int32>(0,
		std::min<int32>(current + delta, fShelves.size() - 1));
	for (Shelf& item : fShelves)
		item.row->Invalidate();
	Shelf& shelf = fShelves[target];
	shelf.row->MakeFocus(true);
	fFocusedShelf = target;

	_UpdateScrollBar();
	BView* parent = Parent();
	float visible = parent != NULL
		? static_cast<BScrollView*>(parent)->Bounds().Height()
		: Bounds().Height();
	float top = shelf.group->Frame().top;
	float bottom = shelf.group->Frame().bottom;
	float value = Bounds().top;
	if (top < value)
		ScrollTo(0, std::max(0.0f, top));
	else if (bottom > value + visible)
		ScrollTo(0, bottom - visible);
	return true;
}


void
HomeView::MakeFirstFocus()
{
	fFocusedShelf = 0;
	if (fShelves.empty()) {
		MakeFocus(true);
	} else {
		ScrollTo(0, 0);
		for (Shelf& shelf : fShelves)
			shelf.row->Invalidate();
		fShelves[0].row->MakeFocus(true);
	}
}


void
HomeView::MakeLastFocus()
{
	if (fShelves.empty()) {
		MakeFocus(true);
		return;
	}
	int32 target = std::max<int32>(0,
		std::min<int32>(fFocusedShelf, fShelves.size() - 1));
	for (Shelf& item : fShelves)
		item.row->Invalidate();
	Shelf& shelf = fShelves[target];
	shelf.row->MakeFocus(true);

	BView* parent = Parent();
	float visible = parent != NULL
		? static_cast<BScrollView*>(parent)->Bounds().Height()
		: Bounds().Height();
	float top = shelf.group->Frame().top;
	float bottom = shelf.group->Frame().bottom;
	float value = Bounds().top;
	if (top < value)
		ScrollTo(0, std::max(0.0f, top));
	else if (bottom > value + visible)
		ScrollTo(0, bottom - visible);
}


void
HomeView::RememberFocus()
{
	for (size_t i = 0; i < fShelves.size(); i++)
		if (fShelves[i].row->IsFocus()) {
			fFocusedShelf = (int32)i;
			return;
		}
}


void
HomeView::SetMessage(const char* message)
{
	_Clear();
	fMessage = message != NULL ? message : "";
	fContentHeight = 0;
	ScrollTo(0, 0);
	_Relayout();
	Invalidate();
}


void
HomeView::_Relayout()
{
	if (fLayingOut)
		return;
	fLayingOut = true;
	float width = std::max(1.0f, Bounds().Width());
	float shelfHeight = S(kBaseTop) + S(kBaseHeaderHeight) + S(kBaseGap)
		+ VideoGrid::ShelfHeightFor(S(kBaseTileWidth)) + S(kBaseBottom);
	float y = 0;
	for (Shelf& shelf : fShelves) {
		shelf.group->MoveTo(0, y);
		shelf.group->ResizeTo(width, shelfHeight);
		y += shelfHeight;
	}
	fContentHeight = y;
	_UpdateScrollBar();
	fLayingOut = false;
}


void
HomeView::_UpdateScrollBar()
{
	BScrollBar* bar = ScrollBar(B_VERTICAL);
	if (bar == NULL)
		return;
	BView* parent = Parent();
	BScrollView* scroll = parent != NULL
		? static_cast<BScrollView*>(parent) : NULL;
	float visible = (scroll != NULL ? scroll->Bounds().Height()
		: Bounds().Height()) + 1;
	float range = std::max(0.0f, fContentHeight - visible);
	bar->SetRange(0, range);
	bar->SetProportion(fContentHeight > 0
		? std::min(1.0f, visible / fContentHeight) : 1);
	bar->SetSteps(S(40), visible * 0.9f);
}


void
HomeView::AttachedToWindow()
{
	BView::AttachedToWindow();
	_Relayout();
}


void
HomeView::Draw(BRect updateRect)
{
	SetDrawingMode(B_OP_COPY);
	SetHighColor(kBackground);
	FillRect(updateRect);

	if (fShelves.empty() && !fMessage.IsEmpty()) {
		BRect bounds = Bounds();
		DrawCentered(this, fMessage.String(), BRect(bounds.left,
			bounds.top + bounds.Height() / 2 - S(40), bounds.right,
			bounds.top + bounds.Height() / 2), Font(18), kTextDim);
	}

}


void
HomeView::FrameResized(float width, float height)
{
	_Relayout();
	Invalidate();
}
