// MuseNX2 — SPDX-License-Identifier: MIT
#pragma once
#include <SDL2/SDL.h>

#include <map>
#include <string>
#include <vector>

#include "media/frame.h"
#include "stb_truetype.h"

namespace mnx::ui {
struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    float cx() const { return x + w / 2; }
    float cy() const { return y + h / 2; }
    bool has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};
Rect mix(const Rect& a, const Rect& b, float v);

struct Color {
    float r = 1, g = 1, b = 1, a = 1;
    Color alpha(float v) const { return {r, g, b, a * v}; }
};
Color mix(const Color& a, const Color& b, float v);
float clamp01(float v);
float ease(float v);  // smooth from 0 to 1

enum class Font { Regular, Bold, Light };
enum class Align { Left, Center, Right };

// Draws in 1280 x 720 whatever the size of the screen. Everything is triangles through SDL_RenderGeometry, with edges
// that fade over a pixel, so that a video can have round corners and grow without a mask or a copy.
class Canvas {
public:
    explicit Canvas(SDL_Renderer* renderer);
    ~Canvas();
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;

    bool loadFont(Font font, const std::string& path);
    void begin();  // measures the screen
    void end();
    // From here and until endScene() all goes to a picture with `quality` of the screen's pixels on each side, which
    // then fills the screen. At 1, or where the machine has no such pictures, nothing changes.
    void beginScene(float quality, bool frost = false);
    // Frosted glass over the last scene that was begun with `frost`: what is behind, blurred and darker, with the light on its
    // edge. Without such a scene, or where the machine has none, a dark plate.
    void glass(const Rect& r, float radius, float alpha = 1, Color tint = {.05f, .07f, .11f, .46f});
    void frosted(float light, float alpha);  // the whole screen, blurred
    void clear() { frostReady_ = false; }    // what was behind is not there any more
    void endScene();
    // The same with a picture of the caller's: what is drawn goes to it, at `scale` of its pixels for each one of 1280.
    bool into(SDL_Texture* target, float scale);
    void back();
    void shift(float x);  // what comes next goes that much to the right; 0: as usual
    struct Counts {
        int draws = 0, triangles = 0;
        size_t uploaded = 0;  // bytes of pictures that went to the GPU
    };
    const Counts& counts() const { return shown_; }  // of the last picture
    static void count(size_t uploaded);

    void fill(const Rect& r, Color top, Color bottom);
    void round(const Rect& r, float radius, Color top, Color bottom);
    void outline(const Rect& r, float radius, float width, Color color);
    void ellipse(float cx, float cy, float rx, float ry, Color inside, Color edge);  // from its centre to its edge
    void glow(float cx, float cy, float rx, float ry, Color color);                  // adds light
    void stroke(const std::vector<SDL_FPoint>& points, float width, Color from, Color to, float progress = 1);
    // What is between a line of tops and the height `low`: hills, water.
    void hills(const std::vector<SDL_FPoint>& tops, float low, Color top, Color bottom);
    // `source`, 0 to 1, is the part of the texture that shows.
    // How near each part of a picture is, 0 to 1, in a small net. With it the camera moves in the picture: what is near goes
    // further than what is far, and what is at `still` stays.
    struct Relief {
        static constexpr int kAcross = 48, kDown = 27;
        std::vector<float> near;  // (kAcross + 1) x (kDown + 1)
        float still = .5f;
    };
    void relief(SDL_Texture* texture, const Rect& r, const Rect& source, const Relief& depth, float x, float y, float alpha = 1, float light = 1);
    void image(SDL_Texture* texture, const Rect& r, float radius, const Rect& source, float alpha = 1, float light = 1);

    // A whole texture (or `source` of it), moved by a matrix: its point (u, v), in its own pixels, goes to
    // (a u + c v + e, b u + d v + f). For the layers of a character.
    struct Affine { float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0; };
    // `tint` multiplies its colours, and its a is how much it shows. `bend`: degrees that it curves from the row `from` to
    // its far end, as a tail or a sleeve does.
    void sprite(SDL_Texture* texture, const Affine& m, const SDL_Rect& source, Color tint, float bend = 0, float from = 0);
    void sprite(SDL_Texture* texture, const Affine& m, const SDL_Rect& source, float alpha = 1, float light = 1) { sprite(texture, m, source, Color{light, light, light, alpha}); }

    float textWidth(const std::string& text, Font font, float size);
    // Cuts with an ellipsis at `width` (0: no limit). y is the middle of the letters.
    // An open mouth over a picture: (x, y) is the middle of its line, in the picture; `open` and `wide` are what the voice does.
    void mouth(const Affine& m, float x, float y, float w, float open, float wide, Color tint);
    void text(float x, float y, const std::string& text, Font font, float size, Color color, Align align = Align::Left,
              float width = 0);

    SDL_Renderer* renderer() const { return renderer_; }
    float scale() const { return scale_; }

private:
    struct Glyph {
        float u0, v0, u1, v1, x, y, w, h, advance;
    };
    struct Face {
        std::vector<unsigned char> data;
        stbtt_fontinfo info{};
        bool ok = false;
        std::map<uint32_t, Glyph> glyphs;  // by size in pixels and code
    };
    const Glyph* glyph(Font font, int pixels, uint32_t code);
    void draw(SDL_Texture* texture, const std::vector<SDL_Vertex>& vertices, const std::vector<int>& indices,
              SDL_BlendMode mode);
    void addEllipse(float cx, float cy, float rx, float ry, Color inside, Color edge);
    std::vector<SDL_FPoint> corners(const Rect& r, float radius) const;

    SDL_Renderer* renderer_;
    float scale_ = 1.5f;
    Face faces_[3];
    SDL_Texture *atlas_ = nullptr, *glow_ = nullptr, *scene_ = nullptr, *half_[4] = {}, *frost_ = nullptr;
    int sceneW_ = 0, sceneH_ = 0;
    float quality_ = 1;
    bool noScenes_ = false, inScene_ = false, frostWanted_ = false, frostReady_ = false;
    void blur();
    struct Place {
        SDL_Texture* target;
        float scale;
    };
    std::vector<Place> places_;  // where it was drawing before each into()
    Counts counts_, shown_;
    static size_t uploaded_;
    int penX_ = 1, penY_ = 1, row_ = 0;
    std::vector<SDL_Vertex> vertices_;
    std::vector<int> indices_;
    // They keep their memory from one shape to the next: a picture has hundreds.
    std::vector<SDL_Vertex> v_;
    std::vector<int> i_;
};

// The picture of a player on the GPU. The texture is made once for each size and format, and only a new picture is
// uploaded; the same one draws the card and the full screen.
class VideoTexture {
public:
    ~VideoTexture() { release(); }
    VideoTexture() = default;
    VideoTexture(const VideoTexture&) = delete;
    VideoTexture& operator=(const VideoTexture&) = delete;
    bool upload(SDL_Renderer* renderer, const media::VideoFrame& frame);
    void release();
    SDL_Texture* get() const { return texture_; }
    int width() const { return width_; }
    int height() const { return height_; }
    int created() const { return created_; }

private:
    SDL_Texture* texture_ = nullptr;
    int width_ = 0, height_ = 0, created_ = 0;
    media::PixelFormat format_ = media::PixelFormat::Yuv420;
};
}  // namespace mnx::ui
