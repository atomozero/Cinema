/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 */


#include "ChunkedHttp.h"
#include "Timing.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
#include <libavutil/mem.h>
}


static const int64_t kSkipAhead = 512 * 1024;
	// read past rather than asked again, at most


// a piece: the time of several seconds of a 1080p video, and few new
// connections (each a TLS handshake, slow on the AC100)
static const int64_t kPiece = 4 * 1024 * 1024;
static const int kBuffer = 64 * 1024;


ChunkedHttp::ChunkedHttp(const char* url, const char* agent,
	const char* headers, const AVIOInterruptCB& interrupt)
	:
	fUrl(url),
	fAgent(agent),
	fHeaders(headers),
	fInterrupt(interrupt),
	fContext(NULL),
	fPiece(NULL),
	fPosition(0),
	fPieceEnd(0),
	fSize(-1)
{
	// YouTube says the length of the file in its address ("clen=")
	const char* length = strstr(url, "clen=");
	if (length != NULL)
		fSize = strtoll(length + 5, NULL, 10);
	if (fSize <= 0)
		fSize = -1;
	uint8_t* buffer = (uint8_t*)av_malloc(kBuffer);
	if (buffer != NULL) {
		fContext = avio_alloc_context(buffer, kBuffer, 0, this, &_Read, NULL,
			&_Seek);
		if (fContext == NULL)
			av_free(buffer);
	}
}


ChunkedHttp::~ChunkedHttp()
{
	_Close();
	if (fContext != NULL) {
		av_freep(&fContext->buffer);
		avio_context_free(&fContext);
	}
}


/*!	The range from fPosition, kPiece long: false-like (< 0) if it cannot be
	opened.
*/
int
ChunkedHttp::_Open()
{
	_Close();
	int64_t end = fPosition + kPiece;
	if (fSize > 0 && end > fSize)
		end = fSize;
	AVDictionary* options = NULL;
	if (!fAgent.IsEmpty())
		av_dict_set(&options, "user_agent", fAgent.String(), 0);
	if (!fHeaders.IsEmpty())
		av_dict_set(&options, "headers", fHeaders.String(), 0);
	av_dict_set_int(&options, "offset", fPosition, 0);
	av_dict_set_int(&options, "end_offset", end, 0);
	av_dict_set(&options, "rw_timeout", "15000000", 0);
	av_dict_set(&options, "reconnect", "1", 0);
	av_dict_set(&options, "reconnect_on_network_error", "1", 0);
	av_dict_set(&options, "reconnect_delay_max", "5", 0);
	int status = avio_open2(&fPiece, fUrl.String(), AVIO_FLAG_READ,
		&fInterrupt, &options);
	av_dict_free(&options);
	if (status < 0) {
		fPiece = NULL;
		return status;
	}
	{
		char where[64];
		snprintf(where, sizeof(where), "%p at %lld", this, (long long)fPosition);
		TimingMark("range opened", where);
	}
	if (fSize < 0) {
		// the whole length, from the range the server answered
		int64_t size = avio_size(fPiece);
		if (size > 0)
			fSize = size;
	}
	fPieceEnd = end;
	return 0;
}


void
ChunkedHttp::_Close()
{
	if (fPiece != NULL)
		avio_closep(&fPiece);
}


int
ChunkedHttp::_Read(void* opaque, uint8_t* buffer, int size)
{
	ChunkedHttp* self = (ChunkedHttp*)opaque;
	for (int attempt = 0; attempt < 3; attempt++) {
		if (self->fSize > 0 && self->fPosition >= self->fSize)
			return AVERROR_EOF;
		if (self->fPiece == NULL || self->fPosition >= self->fPieceEnd) {
			int status = self->_Open();
			if (status < 0)
				return status;
		}
		int64_t left = self->fPieceEnd - self->fPosition;
		int wanted = left < size ? (int)left : size;
		int got = avio_read_partial(self->fPiece, buffer, wanted);
		if (got > 0) {
			self->fPosition += got;
			return got;
		}
		if (got == AVERROR_EXIT)
			return got;
		// the range ended early, or the connection went: the rest of it
		// asked again
		self->_Close();
	}
	return AVERROR(EIO);
}


int64_t
ChunkedHttp::_Seek(void* opaque, int64_t offset, int whence)
{
	ChunkedHttp* self = (ChunkedHttp*)opaque;
	whence &= ~AVSEEK_FORCE;
	if (whence == AVSEEK_SIZE)
		return self->fSize;
	int64_t position;
	if (whence == SEEK_SET)
		position = offset;
	else if (whence == SEEK_CUR)
		position = self->fPosition + offset;
	else if (whence == SEEK_END && self->fSize > 0)
		position = self->fSize + offset;
	else
		return AVERROR(EINVAL);
	if (position < 0)
		return AVERROR(EINVAL);
	if (position != self->fPosition) {
		{
			char where[96];
			snprintf(where, sizeof(where), "%p %lld -> %lld", self,
				(long long)self->fPosition, (long long)position);
			TimingMark("seek", where);
		}
		// a short way on in the range being read: read past rather than
		// asked again
		int64_t ahead = position - self->fPosition;
		// up to half a megabyte: a new connection's TLS takes longer than
		// that much of a range already coming, on a slow processor most
		if (self->fPiece != NULL && ahead > 0 && ahead < kSkipAhead
				&& position < self->fPieceEnd) {
			uint8_t skip[4096];
			while (self->fPosition < position) {
				int64_t left = position - self->fPosition;
				int got = avio_read(self->fPiece, skip,
					left < (int64_t)sizeof(skip) ? (int)left : sizeof(skip));
				if (got <= 0)
					break;
				self->fPosition += got;
			}
			if (self->fPosition == position)
				return position;
		}
		self->_Close();
		self->fPosition = position;
	}
	return position;
}
