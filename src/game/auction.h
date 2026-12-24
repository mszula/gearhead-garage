// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef GEARHEAD_AUCTION_H
#define GEARHEAD_AUCTION_H

#include "game/scene3ds.h"
#include "game/ui.h"

namespace Gearhead {

class CarInstance;
class MsvcRandom;
class Sound;

/** Auction_roundDown5: down to a multiple of 5 */
int auctionRoundDown5(float x);

/** One AI bidder (Bidder, 0xac bytes; six are created once per program run) */
struct Bidder {
	float aggressiveness = 0.5f; ///< +0xa0, 0.5 + frand(0.5), fixed
	float interest = 0.0f;       ///< +0xa4
	float eagerness = 0.0f;      ///< +0xa8, frand(1) per car
	int minPrice = 0;            ///< +0x98
	int maxPrice = 0;            ///< +0x9c
	bool leader = false;         ///< +0x91: made the last AI bid

	/** Bidder_startCar */
	void startCar(int lo, int hi, MsvcRandom &rnd);
	/** Bidder_updateInterest */
	void updateInterest(int asking);
	/** Bidder_wantsToBid */
	bool wantsToBid(MsvcRandom &rnd) const;
};

/** Price, clock and AI of one car on the block (Auctioneer, Auction+0x430, 0xc4 bytes) */
class Auctioneer {
public:
	Auctioneer();
	/** Auctioneer_ctor: the six bidders */
	void createBidders(MsvcRandom &rnd);
	/** Auctioneer_loadAssets */
	void init();

	/** Auctioneer_startCar: valuation, bidders, opening price */
	void startCar(const CarInstance *car);
	/** Auctioneer_update */
	void update();
	/** Auctioneer_playerBid */
	void playerBid();
	/** Auctioneer_refreshDisplay */
	void refreshDisplay();

	bool playerLeads() const { return _yourBid == _currentBid; }

	int _currentBid;  ///< +0x14
	int _askingPrice; ///< +0x18
	int _yourBid;     ///< +0x1c
	float _timeLeft;  ///< +0xa8
	int _partsValue;  ///< +0xb4
	int _lo;          ///< +0xb8 estimate
	int _hi;          ///< +0xbc maximum
	bool _sold;       ///< +0xc0 the hammer fell
	std::vector<Bidder> _bidders;

private:
	/** Auctioneer_computeAsking */
	void computeAsking();
	/** Auctioneer_aiBid */
	void aiBid();
	/** Auctioneer_updateTimer */
	void updateTimer();
	/** Auctioneer_shuffleBidSounds */
	void shuffleCalls();
	/** Auctioneer_playNextBidSound */
	void playNextCall();

	TextBox _yourBox, _currentBox, _askingBox;
	Point _timerPos;
	Surface *_timer;
	int _callIndex;
	std::vector<Sound *> _calls, _shuffled;
	uint32 _startTime;
	int _duration;
	// Globals in the original: never reset between cars or visits
	int _timerLastFrame;
	int _lastPriceDrop;
	int _lastBidderTick;
};

/** The 3D view of the auction block (BidPane, Auction+0x14c, rect (12,95)-(512,285)) */
class BidPane : public Widget {
public:
	BidPane();
	/** BidPane_loadAssets */
	void init();
	/** BidPane_setCar: the car stands on the floor, off screen */
	void setCar(CarInstance *car);
	/** BidPane_detachCar */
	void detachCar() { _car = nullptr; }
	/** BidPane_animateFromPlusX: drive in from +X, then away towards -X */
	void animateFromPlusX();
	/** BidPane_animateFromMinusX: the mirror image (unused) */
	void animateFromMinusX();
	/** BidPane_render */
	void render();

	bool moving() const { return _moving; }
	CarInstance *car() const { return _car; }
	float carX() const { return _carPos.x; }

private:
	void updateObjects();

	Scene3DS _scene;
	Mat4 _camera;
	float _zoom;
	Vec3 _floor;            ///< +0x4c
	Vec3 _boxMin, _boxMax;  ///< +0x60 / +0x6c, the BoundBox mesh
	Texture3D _skyTexture;
	Material3D _skyMaterial;
	CarInstance *_car;      ///< +0x48
	Vec3 _carPos;           ///< the model root position
	float _startX, _endX;   ///< +0x7c / +0x80
	bool _moving;           ///< +0x84
	bool _resetPosition;    ///< +0x85
	std::vector<SceneObject> _objects;
	std::vector<std::vector<const Material3D *> > _materials;
};

/** "Sold!" (SoldDialog) and "Winning Bid!" (WinBidDialog) */
class AuctionResultDialog : public Dialog {
public:
	AuctionResultDialog(const char *title);
	/** SoldDialog_loadAssets / WinBidDialog_loadAssets */
	void init();
	/** vslot 15: set the message and open */
	void show(const std::string &message);

private:
	/** SoldDialog_onOk / WinBidDialog_onOk: back to the workshop */
	void onOk(Button *b);

	ImageButton _ok;
};

/** The auction (Auction, 0x4f4 bytes, auction.cpp): buy random cars, sell your own */
class AuctionScreen : public Pane {
public:
	enum Mode {
		kModeBuy = 0,
		kModeSell = 1  ///< the player's current car is on the block
	};
	enum State {
		kStateMoving = 0,
		kStateMovingMirrored = 1, ///< never set
		kStateBidding = 2
	};

	AuctionScreen();
	~AuctionScreen() override;
	/**
	 * Auction_loadAssets, its first step: the bidders, at start as in the original
	 * (they take random numbers)
	 */
	void init();
	/** The rest of Auction_loadAssets, done by the first activate() (the original's start-up does it) */
	void loadAssets();
	/** Auction_setActive with the mode field (+0x41c) */
	void activate(int mode);
	/** Auction_skipCar */
	void skipCar();
	/** Back to the workshop: the block lets go of the car, the chatter stops */
	void leave();

	/** Auction_update (vslot 14) */
	void onRefresh() override;

	/** Test helper: the state of the block */
	void debugDump() const;

	Auctioneer _auctioneer;
	BidPane _bidPane;
	int _mode;  ///< +0x41c
	int _state; ///< +0x420

private:
	/** Auction_generateCar */
	void generateCar();
	/** Auction_updateCarMotion */
	void updateCarMotion();
	/** The original never frees an auction car that was not bought (or the one it sold) */
	void releaseCars();
	void onBack(Button *b);
	void onBid(Button *b);
	void onSkip(Button *b);

	Surface *_background;
	ImageButton _back, _bid, _skip;
	AuctionResultDialog _soldDialog, _winDialog;
	AuctionResultDialog _cancelDialog; ///< Crash Fix 1: "Sale Cancelled" (the player outbid everyone on their own car)
	CarInstance *_car;     ///< +0x424 the generated car (owned until bought)
	CarInstance *_soldCar; ///< the player's car after the hammer (owned)
	bool _nextCarPending;  ///< +0x428
	Sound *_chatter;       ///< +0x42c
	bool _loaded;          ///< loadAssets() done
};

} // End of namespace Gearhead

#endif // GEARHEAD_AUCTION_H
