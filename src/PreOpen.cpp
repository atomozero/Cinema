/*
 * Copyright 2026, Andrea Bernardi
 * SPDX-License-Identifier: MIT
 */


#include "PreOpen.h"

#include <OS.h>

#include "ChunkedHttp.h"
#include "Json.h"
#include "Timing.h"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <vector>


namespace PreOpen {


struct Gate {
	std::atomic<bool>	dropped{false};		// nobody will take it
	std::atomic<int (*)(void*)> callback{NULL};	// the taker's, then
	std::atomic<void*>	data{NULL};
};


static int
gate_interrupt(void* opaque)
{
	Gate* gate = (Gate*)opaque;
	if (gate->dropped)
		return 1;
	int (*callback)(void*) = gate->callback;
	return callback != NULL ? callback(gate->data) : 0;
}


enum {
	kOpening,
	kReady,
	kFailed
};


struct Slot {
	BString				url;
	int					state = kOpening;
	bool				dropped = false;	// another video's now
	AVFormatContext*	file = NULL;
	ChunkedHttp*		io = NULL;
	Gate*				gate = NULL;
	bigtime_t			ready = 0;
};


static const bigtime_t kKept = 90000000;
	// a file opened ahead and not taken goes after this: its server would
	// close the connection kept waiting


// never destroyed: a thread still opening when Cinema quits finds them
static std::mutex& sLock = *new std::mutex;
static std::condition_variable& sChanged = *new std::condition_variable;
static std::vector<Slot*>& sSlots = *new std::vector<Slot*>;


static void
close_slot(Slot* slot)
{
	if (slot->file != NULL)
		avformat_close_input(&slot->file);
	delete slot->io;
	slot->io = NULL;
	delete slot->gate;
	slot->gate = NULL;
	delete slot;
}


static void
open_slot(Slot* slot, BString agent, BString headers)
{
	AVIOInterruptCB interrupt = { &gate_interrupt, slot->gate };
	ChunkedHttp* io = NULL;
	AVFormatContext* file = OpenChunked(slot->url, agent, headers, interrupt,
		&io);
	TimingMark("opened ahead", file != NULL ? "" : "(failed)");
	std::lock_guard<std::mutex> locker(sLock);
	slot->file = file;
	slot->io = io;
	slot->state = file != NULL ? kReady : kFailed;
	slot->ready = system_time();
	if (slot->dropped) {
		// not wanted any more while it was being opened
		close_slot(slot);
	}
	sChanged.notify_all();
}


/*!	The slots of other urls dropped: closed, or left to their thread to
	close when it ends. With sLock.
*/
static void
drop_others(const std::vector<BString>& keep)
{
	bigtime_t now = system_time();
	for (size_t i = 0; i < sSlots.size();) {
		Slot* slot = sSlots[i];
		bool kept = false;
		for (const BString& url : keep)
			if (slot->url == url && slot->state != kFailed
				&& (slot->state == kOpening || now - slot->ready < kKept))
				kept = true;
		if (kept) {
			i++;
			continue;
		}
		sSlots.erase(sSlots.begin() + i);
		if (slot->state == kOpening) {
			slot->dropped = true;
			if (slot->gate != NULL)
				slot->gate->dropped = true;
		} else
			close_slot(slot);
	}
}


void
Start(const BString& address)
{
	if (!address.StartsWith("pair:"))
		return;
	BString text;
	address.CopyInto(text, 5, address.Length() - 5);
	Json pair = Json::Parse(std::string(text.String()));
	BString urls[2] = { pair.GetString("video").c_str(),
		pair.GetString("audio").c_str() };
	BString agent = pair.GetString("agent").c_str();
	BString headers = pair.GetString("headers").c_str();
	if (urls[0].IsEmpty() || urls[1].IsEmpty())
		return;

	std::lock_guard<std::mutex> locker(sLock);
	drop_others(std::vector<BString>(urls, urls + 2));
	for (const BString& url : urls) {
		bool there = false;
		for (Slot* slot : sSlots)
			if (slot->url == url)
				there = true;
		if (there)
			continue;
		Slot* slot = new(std::nothrow) Slot;
		Gate* gate = new(std::nothrow) Gate;
		if (slot == NULL || gate == NULL) {
			delete slot;
			delete gate;
			continue;
		}
		slot->url = url;
		slot->gate = gate;
		try {
			std::thread(&open_slot, slot, agent, headers).detach();
		} catch (...) {
			delete gate;
			delete slot;
			continue;
		}
		sSlots.push_back(slot);
	}
}


bool
Take(const BString& url, const AVIOInterruptCB& interrupt,
	AVFormatContext** file, ChunkedHttp** io, Gate** gate)
{
	*file = NULL;
	*io = NULL;
	*gate = NULL;
	std::unique_lock<std::mutex> locker(sLock);
	while (true) {
		Slot* found = NULL;
		size_t index = 0;
		for (; index < sSlots.size(); index++) {
			if (sSlots[index]->url == url) {
				found = sSlots[index];
				break;
			}
		}
		if (found == NULL || found->state == kFailed)
			return false;
		if (found->state == kReady) {
			sSlots.erase(sSlots.begin() + index);
			if (system_time() - found->ready >= kKept) {
				close_slot(found);
				return false;
			}
			// from now on stopped as the taker's own reads
			found->gate->data = interrupt.opaque;
			found->gate->callback = interrupt.callback;
			found->io->SetInterrupt(interrupt);
			found->file->interrupt_callback = interrupt;
			*file = found->file;
			*io = found->io;
			*gate = found->gate;
			delete found;
			TimingMark("taken ahead");
			return true;
		}
		// still opening: waited for, as long as the taker goes on
		if (interrupt.callback != NULL && interrupt.callback(interrupt.opaque))
			return false;
		sChanged.wait_for(locker, std::chrono::milliseconds(100));
	}
}


void
Release(Gate* gate)
{
	delete gate;
}


void
Drop()
{
	std::lock_guard<std::mutex> locker(sLock);
	drop_others(std::vector<BString>());
}


AVFormatContext*
OpenChunked(const BString& url, const BString& agent, const BString& headers,
	const AVIOInterruptCB& interrupt, ChunkedHttp** io)
{
	*io = NULL;
	for (int attempt = 0; attempt < 2; attempt++) {
		if (interrupt.callback != NULL && interrupt.callback(interrupt.opaque))
			return NULL;
		ChunkedHttp* reader = new(std::nothrow) ChunkedHttp(url.String(),
			agent.String(), headers.String(), interrupt);
		if (reader == NULL || reader->Context() == NULL) {
			delete reader;
			return NULL;
		}
		AVFormatContext* file = avformat_alloc_context();
		if (file == NULL) {
			delete reader;
			return NULL;
		}
		file->pb = reader->Context();
		file->flags |= AVFMT_FLAG_CUSTOM_IO;
		file->interrupt_callback = interrupt;
		// an MP4 of YouTube: what it holds is in its header, a second of
		// it to look at rather than FFmpeg's five (as for the relay)
		file->probesize = 1000000;
		file->max_analyze_duration = 1000000;
		// the context is freed by a failure, not what reads it
		if (avformat_open_input(&file, "", NULL, NULL) < 0) {
			delete reader;
			continue;
		}
		if (avformat_find_stream_info(file, NULL) < 0) {
			avformat_close_input(&file);
			delete reader;
			continue;
		}
		*io = reader;
		return file;
	}
	return NULL;
}


}	// namespace PreOpen
