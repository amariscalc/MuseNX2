// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <deque>
#include <string>
#include <vector>

#include "world/nav.h"

namespace mnx::world {
// What whoever lives in a room does with its time. It walks, sits, looks out of the window, plays and sleeps, as the hour
// says and without doing twice the same thing; it leaves it to listen to its owner, and afterwards goes back to it.
// All of this is of this console: Muse does not know of it unless it asks. What Muse asks for, by its commands, comes
// through ask(), is told apart (`by`), and goes before its own ideas and after its owner.
class Life {
public:
    enum class By { Itself, Owner, Muse };
    static const char* name(By by);
    void set(const World& world, const std::vector<Spot>& extra, const std::vector<Block>& more, float body);  // the room, or it has changed
    struct Now {
        double at = 0;
        double hour = 12;
        bool attends = false;   // somebody talks to it, writes to it or touches it: it comes and looks
        bool still = false;     // it does not move from where it is: it is being put, or its owner said so
        bool asleep = false;    // nobody has been there for a while
    };
    void update(float dt, const Now& now);
    // Goes to a spot, by its id or by what is done there, or to a point of the floor. False: there is no such thing.
    bool ask(const std::string& spot, By by, double seconds = 0);
    bool go(float x, float z, By by);
    void home();                // to where it begins, at once
    void place(float x, float z);
    void free();                // what was asked for is over

    // How it is now.
    Vec3 at() const { return at_; }
    float yaw() const { return yaw_; }
    float speed() const { return speed_; }          // metres a second
    float steps() const { return steps_; }          // the way that it has walked: the legs go with it
    const std::string& doing() const { return doing_; }   // walk, or what of the spot where it is: sit, sleep, look, play, work; stand
    const std::string& where() const { return where_; }   // the spot's id, or empty
    By by() const { return by_; }
    bool attending() const { return attends_; }
    float seat() const { return seat_; }            // 0 on its feet to 1 in its place, while it sits or gets up
    const std::vector<Spot>& spots() const { return spots_; }
    const Floor& floor() const { return floor_; }

private:
    struct Plan {
        std::string spot;       // empty: the point
        Point to;
        By by = By::Itself;
        double seconds = 0;     // how long it stays; 0: what it likes
    };
    const Spot* spot(const std::string& id) const;
    void begin(const Plan& plan, double now);
    Plan idea(double hour);     // what it would like to do now
    void walk(float dt, double now);
    void arrive(double now);

    Floor floor_;
    std::vector<Spot> spots_;
    Point home_{0, .7f};
    Vec3 at_{0, 0, .7f};
    float yaw_ = 0, wantYaw_ = 0, speed_ = 0, steps_ = 0, seat_ = 0, body_ = .3f;
    std::vector<Point> way_;
    Plan plan_, before_;        // before_: what it was doing when it was called
    bool has_ = false, hasBefore_ = false, attends_ = false, sat_ = false;
    std::string doing_ = "stand", where_;
    By by_ = By::Itself;
    double until_ = 6, attendedAt_ = -100, now_ = 0;
    Vec3 seatAt_, footAt_;
    std::deque<std::string> lately_;
    unsigned seed_ = 5;
};
}  // namespace mnx::world
