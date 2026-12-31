/* dc_facehd.h - 25.12.2026: THE LIVING FACE IN THE SIZE OF A MOD'S PICTURE (GitHub issue 43 "Low res faces").
 *
 * The game's faces are 100-127 texels wide; their eyes and mouth are drawn by the face app (tools\face_eyes, eyes_app.html) from
 * the picture of the face and a few curves around the iris, the slit of the eye, the lashes, the brows, the hair, the lips - a
 * frame for every look, blink, emotion and mouth pose. This is the same calculation for a picture of any size: a mod only
 * replaces the picture of the face, and the frames are made of that very picture. In the size of the game's own texture it
 * gives the frames of the face app texel for texel (checked on all of them); in a larger one the same motions are made of smooth
 * layers: the lids with their lashes, the white, the iris, the lips, teeth. At rest a frame is the picture itself. A picture more
 * than 8.5 times larger than the texture is calculated smaller, its own detail stays where nothing moves (time: a frame is
 * 0.3-0.8 ms at 4 times, 1-3 ms at 8 and at 16 times; build() - 10-50 ms).
 *
 * ONE CODE FOR THE GAME AND THE STUDIO: C++17, the standard library only, no files, no graphics, no globals; an object may be
 * built in any thread and used by one thread at a time. The studio takes this file and dc_facehd.cpp as they are. */
#ifndef DC_FACEHD_H
#define DC_FACEHD_H
#include <cstdint>
#include <memory>
#include <vector>

struct FhPt { double x, y; int corner; };          /* a point of a curve, texels of the face window (a texel x is [x, x + 1)); corner 1 - no smoothing at it */
typedef std::vector<FhPt> FhCurve;

struct FhShape {                                   /* one costume of face_<id>.json / face_rig_<id>.json */
    int w = 0, h = 0;                              /* the face window, texels (w, h of the file): must be given */
    std::vector<FhCurve> iris, open, lash, brow, hair, mouth, lipline;      /* lash, lipline - lines, the others - closed */
    double ax = 0, ay = 0, aa = 0;                 /* the mirror axis: a point of it, its lean in radians (0 - upright): which eye is which */
};

struct FhPicture {                                 /* the picture (read while build() runs, not kept) */
    const uint8_t* rgba = nullptr;                 /* 8 bits a channel, rows from the top, no gap between rows */
    int w = 0, h = 0;
    double ox = 0, oy = 0, sx = 1, sy = 1;         /* the point (x, y) of the face window is at the pixel ((x + ox) * sx, (y + oy) * sy); any scale */
};

struct FhEyes  { double dx = 0, dy = 0, lid = 0, widen = 0, squint = 0, droop = 0, pupil = 1, bIn = 0, bMid = 0, bOut = 0; };
struct FhMouth { double jaw = 0, lift = 0, wide = 0, pucker = 0, press = 0, flat = 0, tu = 0, tl = 0, tq = 0, smile = 0; };
struct FhRect  { int x = 0, y = 0, w = 0, h = 0; };                         /* pixels of the picture */

class FaceHd {
public:
    FaceHd();
    ~FaceHd();
    FaceHd(FaceHd&&) noexcept;
    FaceHd& operator=(FaceHd&&) noexcept;
    /* the heavy part (tens of milliseconds): the layers of the face. false - nothing to move here (no curves, or they are
     * outside the picture). A face may have only eyes or only a mouth: the rectangle of the other one is empty */
    bool build(const FhShape& shape, const FhPicture& pic);
    FhRect eyes_rect() const;                      /* everything the eyes, the brows and the hair over them can change */
    FhRect mouth_rect() const;
    /* a frame: rgba - the whole rectangle, w * h * 4 bytes; what the frame does not move keeps the bytes of the picture */
    void eyes(const FhEyes& p, uint8_t* rgba) const;
    void mouth(const FhMouth& m, uint8_t* rgba) const;
private:
    struct Impl;
    std::unique_ptr<Impl> d_;
};

#endif
