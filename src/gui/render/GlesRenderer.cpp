#include "gui/render/GlesRenderer.h"

#include "base/os/Time.h"
#include "gui/render/ArcShape.h"
#include "gui/render/CurvePiece.h"
#include "gui/render/GlyphAtlas.h"
#include "gui/render/WaveShape.h"
#include "hal/Display.h"
#include "hal/Gles2.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <numbers>
#include <vector>

namespace gui
{
namespace
{
// The GLES2 constants (hal::gl), plus the two this backend alone needs.
namespace gl
{
using namespace hal::gl;
constexpr unsigned kAlpha = 0x1906, kDither = 0x0BD0;
} // namespace gl

// Vertex: position (surface px), atlas uv (u < 0: shape), local coords relative to the rect centre, rect half size,
// corner radius, stroke width (0 = fill), colour. 48 bytes. A Wave: the texel of its column, how far below its line,
// its reach and its least height.
struct Vertex
{
    float x, y, u, v, lx, ly, hw, hh, radius, strokeW;
    std::uint8_t rgba[4];
    float pad;
};

constexpr const char* kVertexShader = R"(
attribute vec2 a_pos; attribute vec2 a_uv; attribute vec4 a_shape; attribute vec2 a_rs; attribute vec4 a_col;
uniform vec2 u_scale;
varying vec2 v_uv; varying vec4 v_shape; varying vec2 v_rs; varying vec4 v_col;
void main() {
  gl_Position = vec4(a_pos * u_scale + vec2(-1.0, 1.0), 0.0, 1.0);
  v_uv = a_uv; v_shape = a_shape; v_rs = a_rs; v_col = a_col;
})";
// A Wave is quads of kWaveStrip columns, each as tall as its loudest, as every pixel of them runs the shader. The
// columns are in a texture, a texel wide each, on kWaveRows rows: how tall its colours are and its alpha, then the
// colours. As gui/render/WaveShape.h.
constexpr int kWaveTexels = 1024, kWaveRows = 4, kWaveStrip = 16;
// One of a single colour a column needs a fraction of the work of one with bands
constexpr const char* kPlainWaveShader = R"(
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
uniform sampler2D u_waves;
uniform vec2 u_texel;
varying vec2 v_uv; varying vec4 v_shape; varying vec2 v_rs; varying vec4 v_col;
vec4 texel(float dx, float dy) { return texture2D(u_waves, (v_uv + vec2(dx, dy)) * u_texel); }
void main() {
  vec4 bar = texel(0.0, 0.0);
  float before = 0.5 * (bar.r + texel(-1.0, 0.0).r), after = 0.5 * (bar.r + texel(1.0, 0.0).r);
  float low = max(min(bar.r, min(before, after)) * v_rs.x, v_rs.y);
  float high = max(max(bar.r, max(before, after)) * v_rs.x, v_rs.y);
  float c = clamp(min((high + 0.5 - abs(v_shape.y)) / (high - low + 1.0), 2.0 * high), 0.0, 1.0);
  gl_FragColor = vec4(texel(0.0, 1.0).rgb, c * bar.a);
})";
constexpr const char* kWaveShader = R"(
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
uniform sampler2D u_waves;
uniform vec2 u_texel;
varying vec2 v_uv; varying vec4 v_shape; varying vec2 v_rs; varying vec4 v_col;
vec4 texel(float dx, float dy) { return texture2D(u_waves, (v_uv + vec2(dx, dy)) * u_texel); }
void main() {
  vec4 bar = texel(0.0, 0.0);
  vec3 before = 0.5 * (bar.rgb + texel(-1.0, 0.0).rgb), after = 0.5 * (bar.rgb + texel(1.0, 0.0).rgb);
  vec3 least = vec3(v_rs.y, 0.0, 0.0);
  vec3 low = max(min(bar.rgb, min(before, after)) * v_rs.x, least);
  vec3 high = max(max(bar.rgb, max(before, after)) * v_rs.x, least);
  vec3 c = clamp(min((high + 0.5 - abs(v_shape.y)) / (high - low + 1.0), 2.0 * high), 0.0, 1.0);
  c.y = min(c.y, c.x);
  c.z = min(c.z, c.y);
  vec3 rgb = texel(0.0, 1.0).rgb * (c.x - c.y) + texel(0.0, 2.0).rgb * (c.y - c.z) + texel(0.0, 3.0).rgb * c.z;
  gl_FragColor = vec4(rgb / max(c.x, 0.001), c.x * bar.a);
})";
constexpr const char* kFragmentShader = R"(
precision mediump float;
uniform sampler2D u_atlas;
varying vec2 v_uv; varying vec4 v_shape; varying vec2 v_rs; varying vec4 v_col;
void main() {
  float a;
  if (v_uv.x >= 0.0) {
    a = texture2D(u_atlas, v_uv).a;
  } else {
    vec2 q = abs(v_shape.xy) - (v_shape.zw - vec2(v_rs.x));
    float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - v_rs.x;
    a = v_rs.y > 0.0 ? clamp(0.5 - (abs(d) - 0.5 * v_rs.y), 0.0, 1.0) : clamp(0.5 - d, 0.0, 1.0);
  }
  gl_FragColor = vec4(v_col.rgb, v_col.a * a);
})";

double nowMs() noexcept
{
    return static_cast<double>(base::os::monotonicNs()) / 1e6;
}

class GlesRenderer final : public Renderer
{
public:
    GlesRenderer(hal::RenderSurface& s, const GlyphAtlas& atlas) : surface_(s), atlas_(atlas) {}
    ~GlesRenderer() override
    {
        if (api_ != nullptr && surface_.makeCurrent())
        {
            if (atlasTex_ != 0)
                api_->deleteTextures(1, &atlasTex_);
            if (waveTex_ != 0)
                api_->deleteTextures(1, &waveTex_);
            for (const unsigned program : programs_)
                if (program != 0)
                    api_->deleteProgram(program);
        }
    }

    bool init(std::string& error)
    {
        api_ = surface_.gles();
        if (surface_.backend() != hal::RenderBackend::Gles2 || api_ == nullptr || ! surface_.makeCurrent())
            return fail(error, "the surface has no GLES2 context");
        const auto& g = *api_;
        w_ = surface_.size().width;
        h_ = surface_.size().height;
        struct Source
        {
            const char *fragment, *sampler;
            int unit;
        };
        constexpr std::array<Source, kPrograms> kSources{
            {{kFragmentShader, "u_atlas", 0}, {kPlainWaveShader, "u_waves", 1}, {kWaveShader, "u_waves", 1}}};
        for (std::size_t i = 0; i < kPrograms; ++i)
            if (programs_[i] = buildProgram(kSources[i].fragment, kSources[i].sampler, kSources[i].unit, error);
                programs_[i] == 0)
                return false;
        for (unsigned i = 0; i < 5; ++i)
            g.enableVertexAttribArray(i);
        g.activeTexture(gl::kTexture0);
        atlasTex_ = texture(gl::kLinear);
        g.pixelStorei(gl::kUnpackAlignment, 1);
        g.texImage2D(gl::kTexture2D, 0, static_cast<int>(gl::kAlpha), atlas_.width(), atlas_.height(), 0, gl::kAlpha,
                     gl::kUnsignedByte, atlas_.pixels());
        // The waves' texture stays the active one, as each frame writes it
        g.activeTexture(gl::kTexture0 + 1);
        waveTex_ = texture(gl::kNearest);
        g.viewport(0, 0, w_, h_);
        g.disable(gl::kDither);
        g.disable(gl::kScissorTest);
        g.enable(gl::kBlend);
        g.blendFunc(gl::kSrcAlpha, gl::kOneMinusSrcAlpha);
        verts_.reserve(16384);
        const auto* renderer = reinterpret_cast<const char*>(g.getString(gl::kRenderer));
        const auto* version = reinterpret_cast<const char*>(g.getString(gl::kVersion));
        char info[320];
        std::snprintf(info, sizeof info, "gles2 surface %dx%d atlas %.3f GL_RENDERER=%s GL_VERSION=%s", w_, h_,
                      static_cast<double>(atlas_.scale()), renderer != nullptr ? renderer : "?",
                      version != nullptr ? version : "?");
        info_ = info;
        return true;
    }

    std::string_view name() const noexcept override { return "gles2"; }
    int width() const noexcept override { return w_; }
    int height() const noexcept override { return h_; }
    std::string describe() const override { return info_; }
    void setDamageTracking(bool on) override { skipSame_ = on; }
    void invalidate() override { drawn_ = false; }

    bool render(const DrawList& list, FrameTiming& t) override
    {
        const double a = nowMs();
        // It draws a frame whole or not at all, so it needs no damage, only whether the frame is the last one again
        if (drawn_ && skipSame_ && ! list.invalidatedAll() && list.invalidated().empty() && list.sameDrawing(last_))
        {
            t.damagedPixels = 0;
            t.rasterMs = nowMs() - a;
            t.presentMs = 0;
            return true;
        }
        if (! surface_.makeCurrent())
        {
            drawn_ = false;
            return false;
        }
        last_ = list;
        drawn_ = true;
        build(list);
        sendWaves();
        bg_ = background(list);
        draw();
        const double b = nowMs();
        surface_.present({}); // waits for vsync where the platform does
        t.damagedPixels = static_cast<long>(w_) * h_;
        t.rasterMs = b - a;
        t.presentMs = nowMs() - b;
        return true;
    }

    bool readPixels(std::vector<std::uint32_t>& out) override
    {
        if (! surface_.makeCurrent())
            return false;
        // After the swap the back buffer is undefined: draw the last frame again (its vertices are kept) and read that.
        draw();
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_) * 4);
        api_->pixelStorei(gl::kPackAlignment, 1);
        api_->readPixels(0, 0, w_, h_, gl::kRgba, gl::kUnsignedByte, rgba.data());
        out.resize(static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_));
        for (int y = 0; y < h_; ++y)
            for (int x = 0; x < w_; ++x)
            {
                const auto* p = &rgba[(static_cast<std::size_t>(h_ - 1 - y) * static_cast<std::size_t>(w_) +
                                       static_cast<std::size_t>(x)) *
                                      4];
                out[static_cast<std::size_t>(y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(x)] =
                    static_cast<std::uint32_t>(p[0]) << 16 | static_cast<std::uint32_t>(p[1]) << 8 | p[2];
            }
        return true;
    }

private:
    enum class Program : std::uint8_t
    {
        Shapes, // and text
        PlainWave,
        Wave,
    };
    static constexpr std::size_t kPrograms = 3;

    void draw()
    {
        const auto& g = *api_;
        g.clearColor(static_cast<float>((bg_ >> 16) & 0xFF) / 255.0f, static_cast<float>((bg_ >> 8) & 0xFF) / 255.0f,
                     static_cast<float>(bg_ & 0xFF) / 255.0f, 1.0f);
        g.clear(gl::kColorBufferBit);
        if (verts_.empty())
            return;
        const auto* base = reinterpret_cast<const char*>(verts_.data());
        constexpr int stride = static_cast<int>(sizeof(Vertex));
        g.vertexAttribPointer(0, 2, gl::kFloat, 0, stride, base + offsetof(Vertex, x));
        g.vertexAttribPointer(1, 2, gl::kFloat, 0, stride, base + offsetof(Vertex, u));
        g.vertexAttribPointer(2, 4, gl::kFloat, 0, stride, base + offsetof(Vertex, lx));
        g.vertexAttribPointer(3, 2, gl::kFloat, 0, stride, base + offsetof(Vertex, radius));
        g.vertexAttribPointer(4, 4, gl::kUnsignedByte, 1, stride, base + offsetof(Vertex, rgba));
        int first = 0;
        for (const auto& run : runs_)
        {
            g.useProgram(programs_[static_cast<std::size_t>(run.program)]);
            g.drawArrays(gl::kTriangles, first, run.end - first);
            first = run.end;
        }
    }

    // A new texture, bound to the active unit
    unsigned texture(unsigned filter)
    {
        const auto& g = *api_;
        unsigned id = 0;
        g.genTextures(1, &id);
        g.bindTexture(gl::kTexture2D, id);
        g.texParameteri(gl::kTexture2D, gl::kTextureMinFilter, static_cast<int>(filter));
        g.texParameteri(gl::kTexture2D, gl::kTextureMagFilter, static_cast<int>(filter));
        g.texParameteri(gl::kTexture2D, gl::kTextureWrapS, static_cast<int>(gl::kClampToEdge));
        g.texParameteri(gl::kTexture2D, gl::kTextureWrapT, static_cast<int>(gl::kClampToEdge));
        return id;
    }

    // The frame's waves, all in one upload
    void sendWaves()
    {
        const auto rows = static_cast<int>(texels_.size()) / kWaveTexels;
        if (rows == 0)
            return;
        const auto& g = *api_;
        if (rows > waveTexRows_)
        {
            waveTexRows_ = std::max(rows, 2 * waveTexRows_);
            g.texImage2D(gl::kTexture2D, 0, static_cast<int>(gl::kRgba), kWaveTexels, waveTexRows_, 0, gl::kRgba,
                         gl::kUnsignedByte, nullptr);
            for (const auto p : {Program::PlainWave, Program::Wave})
            {
                const unsigned program = programs_[static_cast<std::size_t>(p)];
                g.useProgram(program);
                g.uniform2f(g.getUniformLocation(program, "u_texel"), 1.0f / static_cast<float>(kWaveTexels),
                            1.0f / static_cast<float>(waveTexRows_));
            }
        }
        g.texSubImage2D(gl::kTexture2D, 0, 0, 0, kWaveTexels, rows, gl::kRgba, gl::kUnsignedByte, texels_.data());
    }

    bool fail(std::string& error, const std::string& what)
    {
        error = "gles2: " + what;
        return false;
    }

    unsigned shader(unsigned type, const char* src, std::string& error)
    {
        const auto& g = *api_;
        const unsigned s = g.createShader(type);
        g.shaderSource(s, 1, &src, nullptr);
        g.compileShader(s);
        int ok = 0;
        g.getShaderiv(s, gl::kCompileStatus, &ok);
        if (ok == 0)
        {
            char log[512] = "";
            g.getShaderInfoLog(s, sizeof log, nullptr, log);
            g.deleteShader(s);
            fail(error, std::string("shader compile: ") + log);
            return 0;
        }
        return s;
    }

    // A program of the one vertex shader and `fragment`, which reads its texture `sampler` from `unit`. 0 on failure.
    unsigned buildProgram(const char* fragment, const char* sampler, int unit, std::string& error)
    {
        const auto& g = *api_;
        const unsigned vs = shader(gl::kVertexShader, kVertexShader, error);
        const unsigned fs = vs != 0 ? shader(gl::kFragmentShader, fragment, error) : 0;
        if (fs == 0)
        {
            if (vs != 0)
                g.deleteShader(vs);
            return 0;
        }
        const unsigned program = g.createProgram();
        g.attachShader(program, vs);
        g.attachShader(program, fs);
        static const char* attribs[] = {"a_pos", "a_uv", "a_shape", "a_rs", "a_col"};
        for (unsigned i = 0; i < 5; ++i)
            g.bindAttribLocation(program, i, attribs[i]);
        g.linkProgram(program);
        g.deleteShader(vs); // flagged: freed with the program
        g.deleteShader(fs);
        int linked = 0;
        g.getProgramiv(program, gl::kLinkStatus, &linked);
        if (linked == 0)
        {
            char log[512] = "";
            g.getProgramInfoLog(program, sizeof log, nullptr, log);
            g.deleteProgram(program);
            fail(error, std::string("shader link: ") + log);
            return 0;
        }
        g.useProgram(program);
        g.uniform2f(g.getUniformLocation(program, "u_scale"), 2.0f / static_cast<float>(w_),
                    -2.0f / static_cast<float>(h_));
        g.uniform1i(g.getUniformLocation(program, sampler), unit);
        return program;
    }

    // The canvas background: the first command when it is a fill of the whole canvas, else black.
    static std::uint32_t background(const DrawList& list) noexcept
    {
        const auto cmds = list.commands();
        if (! cmds.empty() && cmds.front().op == DrawCmd::Op::Fill && cmds.front().rect.x <= 0 &&
            cmds.front().rect.y <= 0)
            return cmds.front().argb;
        return 0;
    }

    void quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, float cx, float cy,
              float hw, float hh, float r, float sw, std::uint32_t argb)
    {
        const std::uint8_t c[4] = {static_cast<std::uint8_t>(argb >> 16), static_cast<std::uint8_t>(argb >> 8),
                                   static_cast<std::uint8_t>(argb), static_cast<std::uint8_t>(argb >> 24)};
        constexpr int kQuad = 6; // lint-ok: two triangles
        const float xs[kQuad] = {x0, x1, x0, x0, x1, x1}, ys[kQuad] = {y0, y0, y1, y1, y0, y1};
        const float us[kQuad] = {u0, u1, u0, u0, u1, u1}, vs[kQuad] = {v0, v0, v1, v1, v0, v1};
        for (int k = 0; k < kQuad; ++k)
            verts_.push_back(
                {xs[k], ys[k], us[k], vs[k], xs[k] - cx, ys[k] - cy, hw, hh, r, sw, {c[0], c[1], c[2], c[3]}, 0});
    }

    // A curve's strips. The shader's box is the line's width one way and its tallest reach the other.
    void curve(const DrawCmd& c, std::span<const float> ys, const CanvasTransform& t)
    {
        const std::uint8_t rgba[4] = {static_cast<std::uint8_t>(c.argb >> 16), static_cast<std::uint8_t>(c.argb >> 8),
                                      static_cast<std::uint8_t>(c.argb), static_cast<std::uint8_t>(c.argb >> 24)};
        for (std::size_t i = 0; i + 1 < ys.size(); ++i)
        {
            const CurvePiece p(c, ys, i, t);
            const float reach = p.reach();
            const auto corner = [&](float x, float side)
            {
                const float y = p.at(x) + side * reach;
                verts_.push_back({x,
                                  y,
                                  -1,
                                  -1,
                                  y - p.middle,
                                  side * reach * p.across,
                                  p.halfTall,
                                  p.halfWidth,
                                  0,
                                  0,
                                  {rgba[0], rgba[1], rgba[2], rgba[3]},
                                  0});
            };
            corner(p.x0, -1);
            corner(p.x1, -1);
            corner(p.x0, 1);
            corner(p.x0, 1);
            corner(p.x1, -1);
            corner(p.x1, 1);
        }
    }

    // An arc's pieces, short enough to pass for straight. The shader's box is the way along the arc and the way across.
    void arc(const DrawCmd& c, std::span<const float> fromSweep, const CanvasTransform& t)
    {
        constexpr float kPiece = 0.1f; // radians
        const ArcShape a(c, fromSweep, t);
        const std::uint8_t rgba[4] = {static_cast<std::uint8_t>(c.argb >> 16), static_cast<std::uint8_t>(c.argb >> 8),
                                      static_cast<std::uint8_t>(c.argb), static_cast<std::uint8_t>(c.argb >> 24)};
        // A pixel more at each end for the soft edge, never past the other end
        const float most = std::min(a.half + 1.0f / std::max(a.inside(), 1.0f), std::numbers::pi_v<float>);
        const int pieces = static_cast<int>(std::ceil(2 * most / kPiece));
        const auto corner = [&](int i, float away)
        {
            const float turn = most * (2 * static_cast<float>(i) / static_cast<float>(pieces) - 1);
            verts_.push_back({a.x + away * std::cos(a.middle + turn),
                              a.y - away * std::sin(a.middle + turn),
                              -1,
                              -1,
                              turn * away,
                              away - a.radius,
                              a.reach(away),
                              a.halfWidth,
                              0,
                              0,
                              {rgba[0], rgba[1], rgba[2], rgba[3]},
                              0});
        };
        for (int i = 0; i < pieces; ++i)
        {
            corner(i, a.inside());
            corner(i + 1, a.inside());
            corner(i, a.outside());
            corner(i, a.outside());
            corner(i + 1, a.inside());
            corner(i + 1, a.outside());
        }
    }

    // A wave's columns into the texture, the first and the last twice as each looks at its neighbours, and its quads
    void wave(const DrawCmd& c, std::span<const WaveBar> bars, const CanvasTransform& t)
    {
        if (bars.empty())
            return;
        endRun(Program::Shapes);
        const auto count = std::min(static_cast<int>(bars.size()), kWaveTexels - 2);
        if (texels_.empty() || waveColumn_ + count + 2 > kWaveTexels)
        {
            waveColumn_ = 0;
            texels_.resize(texels_.size() + static_cast<std::size_t>(kWaveTexels) * kWaveRows);
        }
        const std::size_t top = texels_.size() - static_cast<std::size_t>(kWaveTexels) * kWaveRows;
        for (int i = 0; i < count + 2; ++i)
        {
            const auto& bar = bars[static_cast<std::size_t>(std::clamp(i - 1, 0, count - 1))];
            auto* to = &texels_[top + static_cast<std::size_t>(waveColumn_ + i)];
            *to = {bar.tall[0], bar.tall[1], bar.tall[2], bar.alpha};
            for (const std::uint32_t ink : bar.inks)
                *(to += kWaveTexels) = {static_cast<std::uint8_t>(ink >> 16), static_cast<std::uint8_t>(ink >> 8),
                                        static_cast<std::uint8_t>(ink), 0};
        }
        const WaveShape w(c, t);
        const auto u = static_cast<float>(waveColumn_ + 1),
                   v = static_cast<float>(top) / static_cast<float>(kWaveTexels) + 0.5f;
        const auto drawn = bars.first(static_cast<std::size_t>(count));
        const auto edge = [&](int i)
        { return w.x0 + (w.x1 - w.x0) * static_cast<float>(i) / static_cast<float>(count); };
        for (int i = 0; i < count; i += kWaveStrip)
        {
            const int end = std::min(i + kWaveStrip, count);
            const float far = w.reachOf(drawn, static_cast<std::size_t>(i), static_cast<std::size_t>(end));
            quad(edge(i), std::max(w.top, std::floor(w.middle - far)), edge(end),
                 std::min(w.bottom, std::ceil(w.middle + far)), u + static_cast<float>(i), v,
                 u + static_cast<float>(end), v, 0, w.middle, 0, 0, w.reach, w.least, 0);
        }
        waveColumn_ += count + 2;
        const bool bands =
            std::ranges::any_of(drawn, [](const WaveBar& b) { return b.tall[1] != 0 || b.tall[2] != 0; });
        endRun(bands ? Program::Wave : Program::PlainWave);
    }
    // What was added since the last run is one, for `program`
    void endRun(Program program)
    {
        const auto end = static_cast<int>(verts_.size());
        if (end == (runs_.empty() ? 0 : runs_.back().end))
            return;
        if (! runs_.empty() && runs_.back().program == program)
            runs_.back().end = end;
        else
            runs_.push_back({end, program});
    }

    void build(const DrawList& list)
    {
        verts_.clear();
        runs_.clear();
        texels_.clear();
        // The canvas at the atlas's scale (glyph metrics are surface pixels at that scale), centred like the soft path.
        const float s = atlas_.scale();
        const float ox = std::round((static_cast<float>(w_) - 800.0f * s) * 0.5f); // lint-ok: the canvas size
        const float oy = std::round((static_cast<float>(h_) - 480.0f * s) * 0.5f); // lint-ok: the canvas size
        const CanvasTransform t{s, ox, oy};
        const float aw = 1.0f / static_cast<float>(atlas_.width()), ah = 1.0f / static_cast<float>(atlas_.height());
        for (const auto& c : list.commands())
        {
            if (c.op == DrawCmd::Op::Text)
            {
                const auto text = list.textOf(c);
                float pen = ox + c.rect.x * s;
                if (c.align != Align::Left)
                {
                    const float w = atlas_.measure(c.style, text);
                    pen -= c.align == Align::Centre ? w * 0.5f : w;
                }
                const float baseline = oy + c.rect.y * s + atlas_.baselineBelowCentre(c.style);
                for (std::size_t i = 0; i < text.size();)
                {
                    const auto* g = atlas_.find(c.style, base::nextCodepoint(text, i));
                    if (g == nullptr)
                        continue;
                    if (g->w != 0)
                    {
                        const float gx = std::round(pen + g->left), gy = std::round(baseline + g->top);
                        const float gw = static_cast<float>(g->w), gh = static_cast<float>(g->h);
                        const float u0 = static_cast<float>(g->x) * aw, v0 = static_cast<float>(g->y) * ah;
                        quad(gx, gy, gx + gw, gy + gh, u0, v0, u0 + gw * aw, v0 + gh * ah, 0, 0, 0, 0, 0, 0, c.argb);
                    }
                    pen += g->advance;
                }
                continue;
            }
            if (c.op == DrawCmd::Op::Curve)
            {
                curve(c, list.curveOf(c), t);
                continue;
            }
            if (c.op == DrawCmd::Op::Arc)
            {
                arc(c, list.curveOf(c), t);
                continue;
            }
            if (c.op == DrawCmd::Op::Wave)
            {
                wave(c, list.barsOf(c), t);
                continue;
            }
            // Edges on whole pixels. A stroke's centre line is half its whole-pixel width inside its outer edge.
            const float sw = c.op == DrawCmd::Op::Stroke ? t.strokePx(c.strokeWidth) : 0.0f;
            auto b = sw > 0 ? t.strokeOuter(c.rect, sw) : t.snap(c.rect);
            b = {b.x0 + sw * 0.5f, b.y0 + sw * 0.5f, b.x1 - sw * 0.5f, b.y1 - sw * 0.5f};
            const float x0 = b.x0, y0 = b.y0;
            const float hw = (b.x1 - b.x0) * 0.5f, hh = (b.y1 - b.y0) * 0.5f;
            const float cx = x0 + hw, cy = y0 + hh;
            const float r = std::min(c.radius * s, std::min(hw, hh));
            const float grow = sw * 0.5f + 1.0f; // room for the outline and the anti-aliased edge
            quad(x0 - grow, y0 - grow, x0 + 2 * hw + grow, y0 + 2 * hh + grow, -1, -1, -1, -1, cx, cy, hw, hh, r, sw,
                 c.argb);
        }
        endRun(Program::Shapes);
    }

    hal::RenderSurface& surface_;
    const GlyphAtlas& atlas_;
    const hal::Gles2Api* api_ = nullptr;
    int w_ = 0, h_ = 0;
    std::array<unsigned, kPrograms> programs_{};
    unsigned atlasTex_ = 0, waveTex_ = 0;
    int waveTexRows_ = 0;
    std::vector<Vertex> verts_;
    struct Run // vertices for one program, up to `end`
    {
        int end = 0;
        Program program = Program::Shapes;
    };
    std::vector<Run> runs_;
    std::vector<std::array<std::uint8_t, 4>> texels_; // the waves' texture, in whole rows of it
    int waveColumn_ = 0;                              // the next free texel of the last rows
    std::uint32_t bg_ = 0;
    std::string info_;
    DrawList last_; // the frame on the screen, when one was drawn
    bool drawn_ = false, skipSame_ = true;
};
} // namespace

std::unique_ptr<Renderer> makeGlesRenderer(hal::RenderSurface& surface, const GlyphAtlas& atlas, std::string& error)
{
    if (! atlas.loaded())
    {
        error = "gles2: the glyph atlas is not loaded";
        return nullptr;
    }
    auto r = std::make_unique<GlesRenderer>(surface, atlas);
    if (! r->init(error))
        return nullptr;
    return r;
}
} // namespace gui
