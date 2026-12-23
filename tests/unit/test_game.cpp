// SPDX-License-Identifier: GPL-3.0-or-later
#include <cstring>

#include "core/config.h"
#include "game/random.h"
#include "game/supportnote.h"
#include "game/tlv.h"
#include "platform/mixer.h"
#include "test.h"

using namespace Gearhead;

TEST(msvc_rand_sequence) {
	// srand(1); rand() of the Microsoft C runtime
	MsvcRandom r(1);
	const int want[] = { 41, 18467, 6334, 26500, 19169, 15724 };
	for (int w : want)
		CHECK_EQ(r.next(), w);
	MsvcRandom f(1);
	CHECK_EQ(f.frand(32767.0f), 41.0f);
}

TEST(tlv_roundtrip) {
	TLVWriter w;
	w.open(0x123);
	w.writeInt(0x10, -5);
	w.writeFloat(0x11, 2.5f);
	w.writeString(0x12, "Tester");
	w.begin(0x13);
	w.writeInt(0x14, 7);
	w.end();
	MemoryWriteStream out;
	CHECK(w.close(out));
	MemoryReadStream in(out.getData(), out.size());
	TLVChunk *root = TLVReader::parseFile(in, 0x123);
	CHECK(root != nullptr);
	if (!root)
		return;
	CHECK_EQ(root->getInt(0x10), -5);
	CHECK_EQ(root->getFloat(0x11), 2.5f);
	CHECK_EQ(root->getString(0x12), std::string("Tester"));
	const TLVChunk *list = root->find(0x13);
	CHECK(list != nullptr && list->isList());
	if (list)
		CHECK_EQ(list->getInt(0x14), 7);
	// Written back unchanged
	TLVWriter again;
	again.writeChunk(*root);
	CHECK(again.buffer().size() > 0);
	delete root;
}

TEST(tlv_parse_header) {
	// A car's layout: the values first in CARDATA, the bulk after them
	TLVWriter w;
	w.open(kTag_CARFILE);
	w.begin(kTag_CARDATA);
	w.writeInt(kTag_CD_ID, 7);
	w.writeString(kTag_CD_NAME, "Coupe");
	w.writeInt(kTag_CD_ID, 99); // find() takes the first
	w.begin(0x300);
	w.writeInt(0x301, 1);
	w.end();
	w.writeInt(kTag_CD_MINSKILL, 2);
	const std::vector<byte> bulk(1000, 0xAB);
	w.writeBlob(0x302, bulk.data(), (uint32)bulk.size());
	w.end();
	MemoryWriteStream out;
	CHECK(w.close(out));
	std::vector<byte> data(out.getData(), out.getData() + out.size());
	const std::vector<uint> ids = { kTag_CD_ID, kTag_CD_NAME, kTag_CD_MINSKILL };

	MemoryReadStream full(data.data(), (uint32)data.size());
	TLVChunk *root = TLVReader::parseFile(full, kTag_CARFILE);
	MemoryReadStream in(data.data(), (uint32)data.size());
	TLVChunk *head = TLVReader::parseHeader(in, kTag_CARFILE, kTag_CARDATA, ids);
	CHECK(root != nullptr && head != nullptr);
	if (root && head) {
		const TLVChunk *cd = root->find(kTag_CARDATA);
		CHECK_EQ(head->getInt(kTag_CD_ID, -1), cd->getInt(kTag_CD_ID, -1));
		CHECK_EQ(head->getInt(kTag_CD_ID, -1), 7);
		CHECK_EQ(head->getString(kTag_CD_NAME), std::string("Coupe"));
		CHECK_EQ(head->getInt(kTag_CD_MINSKILL), cd->getInt(kTag_CD_MINSKILL));
		CHECK_EQ(head->children().size(), (size_t)3);
	}
	delete root;
	delete head;

	// Broken after the values: parseFile() rejects the file, parseHeader() never reads that far
	const size_t blobSize = data.size() - bulk.size() - 4;
	data[blobSize + 3] = 0x7F;
	MemoryReadStream broken(data.data(), (uint32)data.size());
	CHECK(TLVReader::parseFile(broken, kTag_CARFILE) == nullptr);
	MemoryReadStream broken2(data.data(), (uint32)data.size());
	head = TLVReader::parseHeader(broken2, kTag_CARFILE, kTag_CARDATA, ids);
	CHECK(head != nullptr && head->getInt(kTag_CD_MINSKILL) == 2);
	delete head;

	// No such list, another root: nothing, as loadHeader() fails on both
	MemoryReadStream other(data.data(), (uint32)data.size());
	CHECK(TLVReader::parseHeader(other, kTag_CARFILE, 0x555, ids) == nullptr);
	MemoryReadStream other2(data.data(), (uint32)data.size());
	CHECK(TLVReader::parseHeader(other2, kTag_CARDATA, kTag_CARDATA, ids) == nullptr);
}

static std::vector<std::uint8_t> wav(int bits, int channels, int rate, const std::vector<int> &samples) {
	std::vector<std::uint8_t> d;
	auto put = [&](const void *p, size_t n) { d.insert(d.end(), (const std::uint8_t *)p, (const std::uint8_t *)p + n); };
	auto u32 = [&](std::uint32_t v) { put(&v, 4); };
	auto u16 = [&](std::uint16_t v) { put(&v, 2); };
	const std::uint32_t dataSize = (std::uint32_t)(samples.size() * bits / 8);
	put("RIFF", 4);
	u32(36 + dataSize);
	put("WAVEfmt ", 8);
	u32(16);
	u16(1);
	u16((std::uint16_t)channels);
	u32((std::uint32_t)rate);
	u32((std::uint32_t)(rate * channels * bits / 8));
	u16((std::uint16_t)(channels * bits / 8));
	u16((std::uint16_t)bits);
	put("data", 4);
	u32(dataSize);
	for (int s : samples) {
		if (bits == 8)
			d.push_back((std::uint8_t)s);
		else
			u16((std::uint16_t)(std::int16_t)s);
	}
	return d;
}

TEST(wav_decode) {
	const std::vector<std::uint8_t> w8 = wav(8, 1, 11025, { 128, 255, 0 });
	auto c8 = Platform::decodeWav(w8.data(), w8.size());
	CHECK(c8 != nullptr);
	if (c8) {
		CHECK_EQ(c8->rate, 11025);
		CHECK_EQ(c8->samples.size(), (size_t)3);
		CHECK_EQ(c8->samples[0], 0);
		CHECK_EQ(c8->samples[1], 127 << 8);
		CHECK_EQ(c8->samples[2], -128 * 256);
	}
	const std::vector<std::uint8_t> w16 = wav(16, 2, 22050, { 1000, -1000, 5, 6 });
	auto c16 = Platform::decodeWav(w16.data(), w16.size());
	CHECK(c16 != nullptr);
	if (c16) {
		CHECK_EQ(c16->channels, 2);
		CHECK_EQ(c16->frames(), (size_t)2);
		CHECK_EQ(c16->samples[1], -1000);
	}
	const std::uint8_t junk[8] = { 'R', 'I', 'F', 'X' };
	CHECK(Platform::decodeWav(junk, sizeof(junk)) == nullptr);
}

TEST(mixer_voice_lifetime) {
	// A clip of 1000 frames at the output rate ends after 1000 mixed frames; a looped one does not
	Platform::Mixer::setOutputRate(22050);
	auto clip = std::make_shared<Platform::PcmClip>();
	clip->rate = 22050;
	clip->samples.assign(1000, 1000);
	const Platform::Mixer::Handle once = Platform::Mixer::play(clip, false, Platform::Mixer::kSfx);
	const Platform::Mixer::Handle loop = Platform::Mixer::play(clip, true, Platform::Mixer::kMusic);
	std::int16_t out[2 * 600];
	Platform::Mixer::mix(out, 600);
	CHECK(Platform::Mixer::isActive(once));
	CHECK_EQ(out[0], 2000); // both voices, full volume
	Platform::Mixer::mix(nullptr, 500);
	CHECK(!Platform::Mixer::isActive(once));
	CHECK(Platform::Mixer::isActive(loop));
	Platform::Mixer::stop(loop);
	CHECK(!Platform::Mixer::isActive(loop));
}

static void playMinutes(SupportNote &note, int minutes) {
	for (int i = 0; i < minutes * 600; i++)
		note.played(100);
}

TEST(support_note_times) {
	Core::Config cfg;
	{
		SupportNote note(cfg);
		playMinutes(note, 29);
		CHECK(!note.due());
		playMinutes(note, 1);
		CHECK(note.due());
		note.later();
		CHECK(!note.due());
		playMinutes(note, 179);
		CHECK(!note.due());
	}
	// The next start goes on counting, but does not ask at once
	SupportNote note(cfg);
	CHECK_EQ(note.minutes(), 209);
	playMinutes(note, 4);
	CHECK(!note.due());
	playMinutes(note, 1);
	CHECK(note.due());
	note.never();
	note.later(); // the note closes: that does not bring it back
	CHECK(!note.due());
	SupportNote again(cfg);
	playMinutes(again, 1000);
	CHECK(!again.due());
}

TEST(support_note_gaps_are_not_play) {
	Core::Config cfg;
	SupportNote note(cfg);
	note.played(8 * 3600 * 1000); // a night with the lid closed
	CHECK_EQ(note.minutes(), 0);
	CHECK(!note.due());
}

TEST(support_note_automated_runs) {
	Core::Config cfg;
	cfg.setOverride("gearhead_script", "x.txt");
	SupportNote quiet(cfg);
	playMinutes(quiet, 60);
	CHECK(!quiet.due());
	cfg.setOverride("support_note", "true");
	SupportNote asked(cfg);
	playMinutes(asked, 60);
	CHECK(asked.due());
}
