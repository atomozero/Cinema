/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 */
#ifndef CHUNKED_HTTP_H
#define CHUNKED_HTTP_H


#include <String.h>

extern "C" {
#include <libavformat/avformat.h>
}


/*!	A file of YouTube read for FFmpeg in pieces of a few megabytes, each
	asked with its range: asked open-ended YouTube sends 100 KB/s, about
	twice what a 480p video needs; asked in ranges, megabytes a second.
	The AVIOContext of an AVFormatContext opened with AVFMT_FLAG_CUSTOM_IO.
*/
class ChunkedHttp {
public:
								ChunkedHttp(const char* url, const char* agent,
									const char* headers,
									const AVIOInterruptCB& interrupt);
								~ChunkedHttp();

			AVIOContext*		Context() const { return fContext; }
			void				SetInterrupt(const AVIOInterruptCB& interrupt)
									{ fInterrupt = interrupt; }
									// for the ranges asked from now on

private:
	static	int					_Read(void* opaque, uint8_t* buffer, int size);
	static	int64_t				_Seek(void* opaque, int64_t offset,
									int whence);
			int					_Open();
			void				_Close();

			BString				fUrl;
			BString				fAgent;
			BString				fHeaders;
			AVIOInterruptCB		fInterrupt;
			AVIOContext*		fContext;
			AVIOContext*		fPiece;		// the range being read
			int64_t				fPosition;
			int64_t				fPieceEnd;
			int64_t				fSize;		// -1 not known
};


#endif	// CHUNKED_HTTP_H
