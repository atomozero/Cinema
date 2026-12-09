/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 */
#ifndef CATEGORIES_H
#define CATEGORIES_H


#include <String.h>

#include <vector>


struct Category {
	BString	name;		// shown
	BString	provider;	// "archive"..., empty for the default one
	BString	query;		// searched on YouTube
	BString	channel;	// or the id of a channel, whose latest videos are
						// shown
	bool	news = false;	// the News tab of the examples: made of news
						// channels when some are chosen (NewsChannels.h)
	BString	order;		// of a search: "newest" first, "relevant" first,
						// "popular" (the most viewed of the last month),
						// or "" as the source gives it (the news newest)

	bool	shorts = false;	// a search of YouTube's shorts:
							// "shorts:<search>" in the file

	bool	IsChannel() const { return !channel.IsEmpty(); }
	BString	SearchOrder() const
				{
					// what the helper is asked: "shorts:popular" for the
					// most viewed shorts of the month
					if (!shorts)
						return order;
					BString searched("shorts");
					if (!order.IsEmpty())
						searched << ":" << order;
					return searched;
				}
};


/*!	The tabs of the top bar, in a text file in the settings folder
	(Cinema/categories), one per line: "Name = search", or
	"Name = channel:<id>" for a channel, "Name = shorts:<search>" for the
	shorts of a search. "@provider " before them takes
	another source than the default one, as in
	"Films = @archive channel:feature_films". A search may end with
	"[newest]", "[relevant]" or "[popular]", its order. The file is written with a few
	examples the first time.
*/
std::vector<Category>	LoadCategories();
void					SaveCategories(
							const std::vector<Category>& categories);
								// keeps the comments of the file


#endif	// CATEGORIES_H
