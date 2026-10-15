// SPDX-License-Identifier: GPL-3.0-or-later
// Service Pack 1's random jobs: the Comments.txt dictionary and ALIBI's picture resize
#include "formats/image.h"
#include "game/comments.h"
#include "test.h"

using namespace Gearhead;

static const char kSample[] =
	"; variables ------\r\n"
	"%ThankYou = Random: \"thank you!\", \"thanks, man!\", \"danke!\"\r\n"
	"%Damaged = CondRange: \"a bit\", \"very\"\r\n"
	"\r\n"
	"Symptom: Engine: \"%My engine is %Damaged broken.\"\r\n"
	"Sympton: Engine: \"never used\"\r\n"
	"%My = Random: \"my\", \"the\"\r\n"
	"PreReq: \"hey there!\"\r\n"
	"PreReq: \"I hate to trouble you, but \"\r\n"
	"PreReq: \"please help!\"\r\n"
	"Face: Happy: \"fonz-h.jpg\"\r\n"
	"Face: Happy: \"joe-h.jpg\"\r\n"
	"Face: Happy: \"ann-h.jpg\"\r\n";

TEST(comments_parse) {
	Comments c;
	c.parse(kSample);
	CHECK_EQ(c.vars().size(), (size_t)3);
	CHECK_EQ(c.vars()[0].name, std::string("%ThankYou"));
	CHECK_EQ(c.vars()[0].type, std::string("Random"));
	// The comma inside the quotes belongs to the option
	CHECK_EQ(c.vars()[0].options.size(), (size_t)3);
	CHECK_EQ(c.vars()[0].options[1], std::string("thanks, man!"));
	// Child keys in any case, root keys exactly; the "Sympton" line is a root of its own
	CHECK_EQ(c.lookup("Symptom", "ENGINE"), std::string("%My engine is %Damaged broken."));
	CHECK_EQ(c.lookup("symptom", "Engine"), std::string());
	CHECK_EQ(c.lookup("Sympton", "Engine"), std::string("never used"));
}

TEST(comments_round_robin) {
	Comments c;
	c.parse(kSample);
	// The cursor starts at 0 and moves before reading: the second text comes first
	CHECK_EQ(c.lookup("PreReq"), std::string("I hate to trouble you, but "));
	CHECK_EQ(c.lookup("PreReq"), std::string("please help!"));
	CHECK_EQ(c.lookup("PreReq"), std::string("hey there!"));
	// advanceAll moves every list, so lists of the same length stay in step
	Comments d;
	d.parse(kSample);
	d.advanceAll(2);
	CHECK_EQ(d.lookup("PreReq"), std::string("hey there!"));
	CHECK_EQ(d.lookup("Face", "Happy"), std::string("fonz-h.jpg"));
}

TEST(comments_expand_normalize) {
	Comments c;
	c.parse(kSample);
	std::string text = "hey there!" + c.lookup("Symptom", "Engine") + " %My car, %My rules.";
	int calls = 0;
	c.expand(text, [&calls](const std::string &type, int count) {
		calls++;
		return type == "CondRange" ? 99 : count - 1; // clamped to the last option
	});
	// One choice per variable for all its occurrences, then sentence case (". " after "." even when a
	// space follows already)
	CHECK_EQ(text, std::string("Hey there! The engine is very broken.  The car, the rules."));
	CHECK_EQ(calls, 2);
	// Punctuation gets a space, so a text that already has one gets two
	std::string s = "the front seats needs fixin!  and there's no trunk.";
	Comments::normalize(s);
	CHECK_EQ(s, std::string("The front seats needs fixin!   And there's no trunk."));
	s = "Well I'll be!you sure work like lighting!";
	Comments::normalize(s);
	CHECK_EQ(s, std::string("Well i'll be! You sure work like lighting!"));
}

TEST(comments_find_quirk) {
	// String_find does not restart a failed partial match at the failing character
	CHECK_EQ(Comments::find("my %My", "%My", 0), 3);
	CHECK_EQ(Comments::find("%M%My", "%My", 0), -1);
	std::string s = "a.b.c";
	Comments::replaceAll(s, ".", ". ");
	CHECK_EQ(s, std::string("a. b. c"));
}

TEST(resize_alibi) {
	// Two pixels 0 and 255 to four: weights trunc(w * 255.5), products (w * c) >> 8
	Formats::Image img;
	img.w = 2;
	img.h = 1;
	img.rgba = { 0, 0, 0, 0, 255, 255, 255, 255 };
	Formats::resizeAlibi(img, 4, 1);
	CHECK_EQ(img.w, 4);
	const int want[4] = { 0, 126, 254, 252 };
	for (int x = 0; x < 4; x++)
		CHECK_EQ((int)img.rgba[x * 4], want[x]);
	// A plain colour gets a little darker: 200 becomes 199 on a whole source pixel, down to 196 between
	// rows (the truncated weights add up to less than 255)
	Formats::Image plain;
	plain.w = plain.h = 4;
	plain.rgba.assign(4 * 4 * 4, 200);
	Formats::resizeAlibi(plain, 2, 3);
	CHECK_EQ(plain.rgba.size(), (size_t)(2 * 3 * 4));
	CHECK_EQ((int)plain.rgba[0], 199);
	for (size_t i = 0; i < plain.rgba.size(); i++)
		CHECK(plain.rgba[i] >= 196 && plain.rgba[i] <= 199);
}
