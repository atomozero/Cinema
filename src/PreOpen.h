/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 */
#ifndef PRE_OPEN_H
#define PRE_OPEN_H


#include <String.h>

extern "C" {
#include <libavformat/avformat.h>
}


class ChunkedHttp;


/*!	The picture and the sound of a pair of YouTube opened before the click:
	when a video is found ahead (the mouse resting on it, its page open),
	their connections, headers and first look are made in the background,
	and the player that plays it then takes them as they are, or waits for
	them if they are still coming. Each connection is a TLS handshake and
	a request, most of what a video waited for once found. One video at a
	time; one not played goes after a while.
*/
namespace PreOpen {

/*!	What stops a file opened ahead: the player's own callback, once it
	took the file; its own flag, while nobody did. It lives as long as the
	file does, deleted by whoever closes it (Release).
*/
struct Gate;

/*!	Opens the files of a pair ("pair:" and its JSON), dropping those of
	another video.
*/
void			Start(const BString& address);

/*!	The file of url opened ahead, if there is one, given to the caller:
	its reads stopped by interrupt from now on. Waits for one being opened
	while interrupt says to go on. *gate is to Release once the file and
	*io are closed and deleted.
*/
bool			Take(const BString& url, const AVIOInterruptCB& interrupt,
					AVFormatContext** file, ChunkedHttp** io, Gate** gate);

void			Release(Gate* gate);

/*!	What was opened ahead, not taken, closed: a video is playing. */
void			Drop();

/*!	A file of YouTube read in ranges, opened and looked into, or NULL:
	what the player does itself, and what is done here ahead.
*/
AVFormatContext* OpenChunked(const BString& url, const BString& agent,
					const BString& headers, const AVIOInterruptCB& interrupt,
					ChunkedHttp** io);

}	// namespace PreOpen


#endif	// PRE_OPEN_H
