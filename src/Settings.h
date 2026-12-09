/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 */
#ifndef SETTINGS_H
#define SETTINGS_H


#include <String.h>

#include <vector>


/*!	What the settings window changes, kept in the settings folder
	(Cinema/settings). The key of TMDB has a file of its own
	(Cinema/tmdb_key), which the helper reads; the folders of the library
	are the local tabs of the categories file.
*/
enum {
	kOverlayAutomatic = 0,
	kOverlayAlways = 1,
	kOverlayNever = 2
};


struct Settings {
	bool		playInCinema;	// or in MediaPlayer
	bool		resume;			// from where it was left
	BString		searchSource;	// the provider searched first, or empty
	int32		videoHeight;	// the highest picture wanted, 0 for what
								// suits the machine
	std::vector<BString> newsChannels;
								// the News tab made of their latest
								// videos (NewsChannels.h)
	bool		newsChannelsSet = false;
								// chosen; until then the default ones
	bool		youtubeAccount = false;
								// the pages of the account of YouTube,
								// with the cookies of WebPositive
	bool		organizeDownloads = true;
								// a download put in Films, Series,
								// Videos or Podcasts once done
	BString		networkFolder;	// ftp://host/folder: downloads copied there
	BString		networkUser;
	bool		homeNetworkOffered = false;
								// the tab of the servers of the home
								// network was added once
	bool		shortsOffered = false;
								// the tab of YouTube's shorts was added
								// once
	bool		tvOffered;		// the free channels of the country were
								// given a tab once
	float		volume;			// of the player, 0 to 1, kept between runs
	BString		subtitleLanguage;	// as last chosen: a code, "off", or
								// empty for the languages of the system
	bool		evenVolume;		// films and TV brought to the level of
								// music, without jumps (Loudness)
	int32		overlayChoice;	// the video overlay of the graphics card:
								// kOverlayAutomatic, kOverlayAlways or
								// kOverlayNever
	std::vector<BString> overlayWorks;	// graphics cards where it was
	std::vector<BString> overlayFails;	// seen to work, or not to

				Settings() : playInCinema(true), resume(true),
					videoHeight(0), tvOffered(false), volume(1.0f),
					evenVolume(true), overlayChoice(0) {}

	static	Settings	Load();
			void		Save() const;

	static	BString		TmdbKey();
	static	void		SetTmdbKey(const char* key);
	static	BString		NetworkPassword();
	static	status_t	SetNetworkPassword(const char* password);
							// in the keyring of Haiku, not in a file
};


#endif	// SETTINGS_H
