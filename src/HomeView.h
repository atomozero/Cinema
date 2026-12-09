/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 */
#ifndef HOME_VIEW_H
#define HOME_VIEW_H


#include <Message.h>
#include <String.h>
#include <View.h>

#include <vector>

#include "MediaItem.h"


class BBitmap;
class BGroupView;
class VideoGrid;


struct ShelfSpec {
	BString				title;
	BMessage			seeAll;
	std::vector<MediaItem> videos;
	BString				message;
	int32				category;	// the tab of a search, whose order
									// can be chosen after the title; or -1
	BString				order;
	BString				unchosen;	// the order when the chosen icon is
									// clicked again

						ShelfSpec()
							:
							seeAll((uint32)0),
							category(-1),
							unchosen("relevant")
						{
						}
};


class HomeView : public BView {
public:
								HomeView();
	virtual						~HomeView();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);

			void				SetShelves(
									const std::vector<ShelfSpec>& shelves);
			size_t				ShelfPictures() const;
									// the pictures a shelf keeps: no more
									// are worth getting
			void				SetShelfVideos(int32 index,
									const std::vector<MediaItem>& videos);
			void				SetShelfMessage(int32 index,
									const char* message);
			void				SetShelfOrder(int32 index, const char* order);
			bool				NeighbourOf(const char* id, int32 delta,
									MediaItem& neighbour) const;
									// in the shelf that has it
			void				Select(const char* id);
									// in its shelf, the one focused when
									// the home is back; the focus left
			void				SetPicture(const char* id, BBitmap* picture);
			void				SetProgress(const char* id, int32 progress);
			void				SetFavorite(const char* id, bool favorite);
			void				SetDownloaded(const char* id,
									bool downloaded);
			void				SetBusy(const char* id, const char* title);
			void				ClearBusy();
			void				FailPending(const char* message);
			bool				MoveFocus(const char* id, int32 delta);
			void				MakeFirstFocus();
			void				MakeLastFocus();
			void				RememberFocus();
			void				SetMessage(const char* message);

private:
	struct Shelf {
		BGroupView*	group;
		VideoGrid*	row;
		BView*		header;
	};

			void				_Clear();
			void				_Relayout();
			void				_UpdateScrollBar();

			std::vector<Shelf>	fShelves;
			int32				fFocusedShelf;
			BString				fMessage;
			float				fContentHeight;
			bool				fLayingOut;
};


#endif	// HOME_VIEW_H
