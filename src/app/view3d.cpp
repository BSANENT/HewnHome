#include "view3d.h"
#include "theme.h"

#include "document.h"
#include "walk.h"
#include "finishes.h"
#include "catalog.h"
#include "roof.h"

#include <QKeyEvent>
#include <QOpenGLFramebufferObject>

#include <QMouseEvent>
#include <QSurfaceFormat>
#include <QToolTip>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using namespace hewn;

namespace {

// Interleaved vertex: position (metres), normal, colour.
struct Vertex {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
    float tk, tc, tb, ts;  // texture: kind, course and board spacing (metres), staggered
    float inside;          // 1 on a surface inside the house (lit as a room when walking)
};

// Textures drawn in the shader from world position, so they need no images.
enum TexKind { TexNone = 0, TexGrooves, TexBrick, TexStucco, TexPlanks, TexTile, TexCarpet, TexShingles, TexSeams, TexOsb, TexConcrete, TexGrass, TexCeiling };

struct TexParams {
    float kind = 0, courses = 0, boards = 0, staggered = 0;
};

TexParams texFor(const Triangle &t, const ExteriorFinish &ext)
{
    auto pattern = [](TexKind k, const FinishPattern &f) {
        return TexParams{float(k), float(f.courses) * 0.001f, float(f.boards) * 0.001f, f.staggered ? 1.f : 0.f};
    };
    switch (t.surface) {
    case Surface::Siding:
        switch (ext.siding) {
        case SidingKind::Stucco: return {TexStucco, 0, 0, 0};
        case SidingKind::Brick: return pattern(TexBrick, sidingPattern(ext));
        case SidingKind::CedarShingle: return pattern(TexShingles, sidingPattern(ext));
        default: return pattern(TexGrooves, sidingPattern(ext));
        }
    case Surface::Roof:
        if (t.finish == hewn::kRidgeCapFinish)
            return {TexStucco, 0, 0, 0};  // cap shingles: plain granules, no field courses
        if (ext.roofing == RoofingKind::StandingSeamMetal)
            return pattern(TexSeams, roofingPattern(ext));
        return pattern(TexShingles, roofingPattern(ext));
    case Surface::Floor:
        switch (FloorFinish(t.finish)) {
        case FloorFinish::VinylPlank:
        case FloorFinish::Laminate: return {TexPlanks, 0.18f, 1.22f, 1};
        case FloorFinish::Hardwood: return {TexPlanks, 0.083f, 0.9f, 1};
        case FloorFinish::Carpet: return {TexCarpet, 0, 0, 0};
        case FloorFinish::Tile: return {TexTile, 0.305f, 0.305f, 0};
        case FloorFinish::Concrete: return {TexConcrete, 0, 0, 0};
        }
        return {};
    case Surface::Deck: return {TexPlanks, 0.14f, 3.66f, 1};
    case Surface::Concrete: return {TexConcrete, 0, 0, 0};
    case Surface::Sheathing: return {TexOsb, 1.22f, 2.44f, 0};
    case Surface::Ceiling: return {TexCeiling, 0, 0, 0};
    case Surface::Wall:
        switch (t.finish - 100) {
        case int(WallFinish::Shiplap): return {TexGrooves, 0.152f, 0, 0};
        case int(WallFinish::Beadboard): return {TexGrooves, 0, 0.051f, 0};
        case int(WallFinish::BoardAndBatten): return {TexGrooves, 0, 0.406f, 0};
        case int(WallFinish::Tile): return {TexTile, 0.305f, 0.305f, 0};
        default: return {};
        }
    case Surface::Lumber: return {TexPlanks, 0, 0, 0};
    default: return {};
    }
}

QVector3D rgbVec(unsigned rgb)
{
    return {((rgb >> 16) & 0xff) / 255.0f, ((rgb >> 8) & 0xff) / 255.0f, (rgb & 0xff) / 255.0f};
}

QVector3D colourFor(Surface s, const ExteriorFinish &ext)
{
    return rgbVec(surfaceColor(s, ext));
}

const char *kVertexShader = R"(#version 410 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec3 colour;
layout(location = 3) in vec4 tex;
layout(location = 4) in float inside;
uniform mat4 mvp;
uniform mat4 lightMvp;
out vec3 vNormal;
out vec3 vColour;
out vec3 vWorld;
out vec4 vLight;
out vec4 vTex;
out float vInside;
void main() {
    vTex = tex;
    vInside = inside;
    vNormal = normal;
    vColour = colour;
    vWorld = position;
    vLight = lightMvp * vec4(position, 1.0);
    gl_Position = mvp * vec4(position, 1.0);
}
)";

// The sky: a full-screen triangle behind everything, coloured by the height of
// the view ray through each pixel, from the hazy horizon up to a deeper blue.
const char *kSkyVertexShader = R"(#version 410 core
out vec2 ndc;
void main() {
    vec2 p = vec2(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0);
    ndc = p;
    gl_Position = vec4(p, 1.0, 1.0);
}
)";

const char *kSkyFragmentShader = R"(#version 410 core
in vec2 ndc;
uniform mat4 inverseViewProjection;
uniform vec3 horizon;
uniform vec3 zenith;
uniform vec3 below;
out vec4 fragColour;
void main() {
    vec4 near = inverseViewProjection * vec4(ndc, -1.0, 1.0);
    vec4 far = inverseViewProjection * vec4(ndc, 1.0, 1.0);
    vec3 dir = normalize(far.xyz / far.w - near.xyz / near.w);
    float up = dir.z;
    vec3 c = up >= 0.0 ? mix(horizon, zenith, pow(clamp(up, 0.0, 1.0), 0.55))
                       : mix(horizon, below, smoothstep(0.0, 0.25, -up));
    fragColour = vec4(c, 1.0);
}
)";

const char *kFragmentShader = R"(#version 410 core
in vec3 vNormal;
in vec3 vColour;
in vec3 vWorld;
in vec4 vLight;
in vec4 vTex;
in float vInside;
uniform vec3 lightDir;
uniform vec3 eye;
uniform vec3 skyColour;
uniform float shadowOn;
uniform float glassPass;
uniform float interior;  // walking: rooms get their own light
uniform float soft;
uniform sampler2DShadow shadowMap;
out vec4 fragColour;
float sunlit() {
    vec3 p = vLight.xyz / vLight.w * 0.5 + 0.5;
    if (p.x < 0.0 || p.x > 1.0 || p.y < 0.0 || p.y > 1.0 || p.z > 1.0)
        return 1.0;
    vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));
    float s = 0.0;
    for (int x = -1; x <= 1; ++x)
        for (int y = -1; y <= 1; ++y)
            s += texture(shadowMap, vec3(p.xy + vec2(x, y) * texel, p.z - 0.0008));
    return s / 9.0;
}
float hash(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float noise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}
// 1 on a line of width w (metres) every `spacing`, softened by the pixel size.
float lines(float x, float spacing, float w) {
    float d = abs(fract(x / spacing + 0.5) - 0.5) * spacing;
    float px = max(fwidth(x), 1e-5);
    float fade = clamp(1.0 - px / (spacing * 0.35), 0.0, 1.0);  // far away: no moire
    return (1.0 - smoothstep(w * 0.5, w * 0.5 + px, d)) * fade;
}
// Surface coordinates: u along the wall or eave, v up the wall or slope; floors use plan x, y.
vec2 surfaceUV(vec3 n, vec3 p) {
    if (abs(n.z) > 0.97)
        return p.xy;
    vec3 along = normalize(vec3(-n.y, n.x, 0.0));
    vec3 up = normalize(cross(n, along));
    if (up.z < 0.0) up = -up;
    return vec2(dot(p, along), dot(p, up));
}
vec3 textured(vec3 c, vec3 n, vec3 p) {
    int kind = int(vTex.x + 0.5);
    if (kind == 0) return c;
    vec2 uv = surfaceUV(n, p);
    float courses = vTex.y, boards = vTex.z;
    bool stagger = vTex.w > 0.5;
    if (kind == 1) {  // lap siding, board and batten, flatwork joints
        float k = 1.0;
        if (courses > 0.0) {
            k -= 0.35 * lines(uv.y, courses, 0.012);
            k -= 0.10 * (1.0 - fract(uv.y / courses)) * clamp(1.0 - fwidth(uv.y) / courses * 3.0, 0.0, 1.0);
        }
        if (boards > 0.0) k -= 0.30 * lines(uv.x, boards, 0.05);
        return c * k;
    }
    if (kind == 2 || kind == 7) {  // brick, shingles: staggered courses with a little variation per piece
        float row = floor(uv.y / courses);
        float x = uv.x / boards + (stagger ? 0.5 * mod(row, 2.0) : 0.0) + (kind == 7 ? hash(vec2(row, 3.0)) : 0.0);
        float piece = hash(vec2(floor(x), row));
        float joint = kind == 2 ? 0.010 : 0.006;
        float k = 1.0 - 0.45 * lines(uv.y, courses, joint) - 0.35 * lines(x * boards, boards, joint);
        float vary = kind == 2 ? 0.16 : 0.12;
        return c * k * (1.0 - vary * 0.5 + vary * piece);
    }
    if (kind == 3) return c * (0.94 + 0.08 * noise(uv * 40.0) + 0.04 * noise(uv * 3.0));
    if (kind == 4) {  // boards: planks with staggered ends and grain
        if (courses <= 0.0) return c * (0.95 + 0.07 * noise(vec2(uv.x * 40.0, uv.y * 3.0)));
        float row = floor(uv.y / courses);
        float x = uv.x / boards + hash(vec2(row, 7.0));
        float piece = hash(vec2(floor(x), row));
        float grain = noise(vec2(uv.x * 6.0, uv.y * 90.0));
        float k = 1.0 - 0.40 * lines(uv.y, courses, 0.004) - 0.40 * lines(x * boards, boards, 0.004);
        return c * k * (0.88 + 0.18 * piece) * (0.95 + 0.08 * grain);
    }
    if (kind == 5) {  // tile with grout
        float g = max(lines(uv.x, courses, 0.006), lines(uv.y, boards, 0.006));
        float piece = hash(floor(uv / vec2(courses, boards)));
        return mix(c * (0.96 + 0.06 * piece), vec3(0.80, 0.78, 0.74), g * 0.8);
    }
    if (kind == 6) return c * (0.92 + 0.12 * noise(uv * 220.0));
    if (kind == 8) {  // standing seam: a bright rib and a shadow beside it
        float rib = lines(uv.x, boards, 0.025);
        float shade = lines(uv.x + 0.02, boards, 0.02);
        return c * (1.0 + 0.30 * rib - 0.20 * shade);
    }
    if (kind == 9) {  // OSB flakes and sheet joints
        float flakes = noise(uv * 60.0) * 0.6 + noise(uv * 23.0 + 5.0) * 0.4;
        float k = 1.0 - 0.35 * max(lines(uv.x, boards, 0.004), lines(uv.y, courses, 0.004));
        return c * k * (0.86 + 0.24 * flakes);
    }
    if (kind == 10) {  // concrete: cloudy, with fine aggregate; poured walls show form seams and tie holes
        float px = max(fwidth(uv.x), 1e-5);
        float fineFade = clamp(1.0 - px * 150.0, 0.0, 1.0);
        float m = noise(uv * 1.1) * 0.45 + noise(uv * 4.3) * 0.35 + noise(uv * 19.0) * 0.20;
        float speck = (hash(floor(uv * 350.0)) - 0.5) * fineFade;
        float k = 0.86 + 0.20 * m + 0.10 * speck;
        if (abs(n.z) < 0.3) {
            k -= 0.10 * max(lines(uv.x, 2.44, 0.006), lines(uv.y, 0.61, 0.004));
            vec2 tie = (fract(uv / 0.61 + vec2(0.25, 0.5)) - 0.5) * 0.61;
            k -= 0.30 * (1.0 - smoothstep(0.010, 0.010 + px, length(tie))) * fineFade;
        }
        return c * k;
    }
    if (kind == 11 && soft > 0.5)  // a rendering's lawn: one soft green, barely varied, nothing repeating
        return c * vec3(0.90, 1.0, 0.86) * (0.97 + 0.06 * noise(uv * 0.03));
    if (kind == 11) {  // grass: patches of greener and drier turf, and blades up close
        float px = max(fwidth(uv.x), 1e-5);
        float patches = noise(uv * 0.12) * 0.55 + noise(uv * 0.5) * 0.30 + noise(uv * 2.2) * 0.15;
        vec3 g = mix(c * vec3(0.80, 0.92, 0.78), c * vec3(1.18, 1.10, 0.80), patches);
        float blades = noise(vec2(uv.x * 210.0, uv.y * 150.0)) * 0.55 + noise(uv * 70.0) * 0.45;
        float fade = clamp(1.0 - px * 60.0, 0.0, 1.0);
        float clumps = noise(uv * 9.0);
        return g * (1.0 + (blades - 0.5) * 0.45 * fade + (clumps - 0.5) * 0.16);
    }
    if (kind == 12) return interior > 0.5 && vInside > 0.5 ? c * 1.10 : c * 1.55;  // ceilings: no sun reaches them, but rooms bounce light up
    return c;
}
// Window glass, drawn after everything else and blended over it: mostly clear
// head-on, more of the sky reflected at a glancing angle (Fresnel), and a glint of sun.
vec4 glass(vec3 n, vec3 L) {
    vec3 V = normalize(eye - vWorld);
    // A pane is a thin box: only its face toward the eye, so it isn't tinted twice.
    if (dot(n, V) < 0.0)
        discard;
    float cosT = clamp(dot(n, V), 0.0, 1.0);
    float fresnel = 0.04 + 0.96 * pow(1.0 - cosT, 5.0);
    vec3 R = reflect(-V, n);
    vec3 refl = mix(vec3(0.42, 0.44, 0.40), skyColour * 1.08, smoothstep(-0.15, 0.25, R.z));
    float lit = shadowOn > 0.5 ? sunlit() : 1.0;
    float spec = pow(max(dot(R, L), 0.0), 180.0) * lit * 1.4;
    vec3 tint = vColour;
    float a = 0.12 + 0.62 * fresnel;
    vec3 c = mix(tint * 0.45 + refl * 0.30, refl, fresnel) + vec3(spec);
    a = min(0.95, a + spec * 0.6);
    float fog = clamp((length(eye - vWorld) - 80.0) / 500.0, 0.0, 0.5);
    return vec4(mix(c, skyColour, fog), a);
}
void main() {
    if (glassPass > 0.5) {
        fragColour = glass(normalize(vNormal), normalize(lightDir));
        return;
    }
    vec3 n = normalize(vNormal);
    // Thin walls are single faces: light whichever side faces the camera.
    if (dot(n, eye - vWorld) < 0.0)
        n = -n;
    vec3 L = normalize(lightDir);
    float sun = max(dot(n, L), 0.0);
    if (shadowOn > 0.5 && sun > 0.0)
        sun *= soft > 0.5 ? mix(1.0, sunlit(), 0.55) : sunlit();
    vec3 ambient = mix(vec3(0.40, 0.38, 0.35), vec3(0.62, 0.70, 0.80), 0.5 + 0.5 * n.z);
    // Soft (pictures for the plan set): more light from the sky and less from the sun, so shadows are gentle.
    vec3 light = soft > 0.5 ? ambient * 1.02 + vec3(1.0, 0.97, 0.90) * sun * 0.58 : ambient * 0.78 + vec3(1.0, 0.95, 0.86) * sun * 0.82;
    if (interior > 0.5 && vInside > 0.5) {
        // Inside, walking: daylight bounced round the room and the lights on. A warm, even
        // light, a little brighter on floors, and a soft fill from where you stand so
        // corners and edges still read.
        vec3 V = normalize(eye - vWorld);
        // The light leans a little one way, so walls meeting at a corner differ.
        float lean = 0.07 * dot(n, normalize(vec3(0.55, 0.35, 0.0)));
        vec3 room = vec3(0.86, 0.84, 0.80) * (0.78 + 0.10 * n.z + lean);
        float fill = 0.16 * max(dot(n, V), 0.0);
        light = room + vec3(fill) + vec3(1.0, 0.95, 0.86) * sun * 0.70;
    }
    vec3 c = textured(vColour, normalize(vNormal), vWorld) * light;
    float dist = length(eye - vWorld);
    float fog = clamp((dist - 80.0) / 500.0, 0.0, 0.5) + 0.5 * smoothstep(250.0, 1400.0, dist);
    fragColour = vec4(mix(c, skyColour, fog), 1.0);
}
)";

const char *kDepthVertexShader = R"(#version 410 core
layout(location = 0) in vec3 position;
uniform mat4 lightMvp;
void main() { gl_Position = lightMvp * vec4(position, 1.0); }
)";

const char *kDepthFragmentShader = R"(#version 410 core
void main() {}
)";

constexpr int kShadowSize = 2048;

constexpr float kMm = 0.001f;
constexpr float kFovDegrees = 40.0f;  // the model is in millimetres; the view works in metres

} // namespace

void View3D::setDefaultSurfaceFormat()
{
    QSurfaceFormat format;
    format.setVersion(4, 1);  // the newest OpenGL macOS offers
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    format.setSamples(4);
    QSurfaceFormat::setDefaultFormat(format);
}

View3D::View3D(Document *doc, QWidget *parent) : QOpenGLWidget(parent), m_doc(doc)
{
    setMinimumSize(200, 200);
    setToolTip(tr("Drag to turn the house, right-drag to move, scroll to zoom, double-click to reset"));
    setFocusPolicy(Qt::StrongFocus);
    m_walkTimer.setInterval(16);
    connect(&m_walkTimer, &QTimer::timeout, this, &View3D::walkTick);
    m_changeTimer.setSingleShot(true);
    connect(&m_changeTimer, &QTimer::timeout, this, qOverload<>(&QWidget::update));
    connect(doc, &Document::changed, this, [this] {
        m_dirty = true;
        // Quick rebuilds draw at once; slow ones wait for the edits to pause.
        if (m_lastRebuildMs < 30)
            update();
        else
            m_changeTimer.start(int(std::min<qint64>(m_lastRebuildMs * 2, 400)));
    });
}

View3D::~View3D()
{
    makeCurrent();
    if (m_shadowFbo)
        glDeleteFramebuffers(1, &m_shadowFbo);
    if (m_shadowTex)
        glDeleteTextures(1, &m_shadowTex);
    m_depthProgram.reset();
    m_skyProgram.reset();
    m_vbo.destroy();
    m_vao.destroy();
    m_program.reset();
    doneCurrent();
}

void View3D::initializeGL()
{
    initializeOpenGLFunctions();
    m_program = std::make_unique<QOpenGLShaderProgram>();
    m_program->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader);
    m_program->addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShader);
    m_program->link();
    m_depthProgram = std::make_unique<QOpenGLShaderProgram>();
    m_depthProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, kDepthVertexShader);
    m_depthProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, kDepthFragmentShader);
    m_depthProgram->link();
    m_skyProgram = std::make_unique<QOpenGLShaderProgram>();
    m_skyProgram->addShaderFromSourceCode(QOpenGLShader::Vertex, kSkyVertexShader);
    m_skyProgram->addShaderFromSourceCode(QOpenGLShader::Fragment, kSkyFragmentShader);
    m_skyProgram->link();
    m_vao.create();
    m_vbo.create();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_MULTISAMPLE);
}

void View3D::resizeGL(int, int)
{
    // A view that was framed while it was still squeezed (a hidden tab, a splitter
    // laying out) would leave the house a speck in the distance. Frame it again for
    // the real size, unless the camera has been moved since.
    if (m_autoFit && m_yaw == m_fitYaw && m_pitch == m_fitPitch && m_distance == m_fitDistance && m_target == m_fitTarget
        && !m_mesh.empty()) {
        fitCamera();
        rememberAutoFit();
    }
}

void View3D::rememberAutoFit()
{
    m_autoFit = true;
    m_fitYaw = m_yaw;
    m_fitPitch = m_pitch;
    m_fitDistance = m_distance;
    m_fitTarget = m_target;
}

void View3D::rebuild()
{
    // Show the floor being drawn and everything below it, so you can see into it.
    // Walking, every floor and the roof are there, so floors above are ceilings.
    const Project &p = m_doc->project();
    if (m_meshSource)
        m_mesh = m_meshSource(m_options);
    else
    {
        MeshOptions options = m_options;
        options.landscape = true;  // trees and shrubs from the site plan
        options.openDoors = m_walking;  // walking through, the doors stand open
        m_mesh = buildMesh(p, (m_walking || m_allLevels) && !p.levels().empty() ? p.levels().back().id : p.activeLevel(), options);
    }
    if (anySurfaceHidden())
        std::erase_if(m_mesh.triangles, [this](const Triangle &t) { return !surfaceShown(t.surface); });
    if (m_fitPending && !m_mesh.empty()) {
        fitCamera();
        m_fitPending = false;
        if (m_pendingZoom > 0) {
            m_yaw = m_pendingYaw;
            m_pitch = m_pendingPitch;
            m_distance *= m_pendingZoom;
        } else {
            rememberAutoFit();
        }
    }
    m_pendingZoom = 0;
}

// Trim and fascia go together, as they are named together in the 3D menu.
static int surfaceGroup(Surface s) { return s == Surface::Fascia ? int(Surface::Trim) : int(s); }

bool View3D::surfaceShown(Surface s) const
{
    const int g = surfaceGroup(s);
    if (m_onlySurface >= 0)
        return g == m_onlySurface;
    return std::find(m_hiddenSurfaces.begin(), m_hiddenSurfaces.end(), g) == m_hiddenSurfaces.end();
}

void View3D::hideSurface(Surface s)
{
    if (m_onlySurface >= 0) {
        // Hiding the one kind showing brings everything else back instead.
        m_onlySurface = -1;
        m_hiddenSurfaces.clear();
    }
    m_hiddenSurfaces.push_back(surfaceGroup(s));
    m_dirty = true;
    update();
}

void View3D::showOnlySurface(Surface s)
{
    m_hiddenSurfaces.clear();
    m_onlySurface = surfaceGroup(s);
    m_dirty = true;
    update();
}

void View3D::showAllSurfaces()
{
    m_hiddenSurfaces.clear();
    m_onlySurface = -1;
    m_dirty = true;
    update();
}

void View3D::resetCamera()
{
    // Fit on the next frame, once the model has been rebuilt.
    m_fitPending = true;
    m_dirty = true;
    update();
}

// Keeps the orbit camera near the house: after a long session of zooming toward
// far-off ground and panning, the target could wander kilometres away and leave
// nothing but sky on screen.
void View3D::keepCameraSane()
{
    auto finite = [](QVector3D v) { return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z()); };
    if (!finite(m_target) || !std::isfinite(m_distance) || !std::isfinite(m_yaw) || !std::isfinite(m_pitch)) {
        fitCamera();
        return;
    }
    m_yaw = std::fmod(m_yaw, 360.0f);
    m_pitch = std::clamp(m_pitch, 3.0f, 89.0f);
    QVector3D lo(-20, -20, -5), hi(20, 20, 15);
    float radius = 20;
    if (!m_mesh.empty()) {
        lo = QVector3D(float(m_mesh.min.x), float(m_mesh.min.y), float(m_mesh.min.z)) * float(kMm);
        hi = QVector3D(float(m_mesh.max.x), float(m_mesh.max.y), float(m_mesh.max.z)) * float(kMm);
        radius = std::max(20.0f, (hi - lo).length() / 2);
    }
    const QVector3D margin(radius, radius, radius * 0.5f);
    const QVector3D a = lo - margin, b = hi + margin;
    m_target = QVector3D(std::clamp(m_target.x(), a.x(), b.x()), std::clamp(m_target.y(), a.y(), b.y()),
                         std::clamp(m_target.z(), a.z(), b.z()));
    m_distance = std::clamp(m_distance, 1.0f, std::max(60.0f, radius * 6));
}

void View3D::fitCamera()
{
    if (m_mesh.empty()) {
        m_target = {6, 4, 0};
        m_distance = 20;
    } else {
        const Vec3 c = (m_mesh.min + m_mesh.max) * 0.5;
        m_target = QVector3D(c.x, c.y, c.z * 0.6) * kMm;
        const Vec3 size = m_mesh.max - m_mesh.min;
        const double radius = std::sqrt(size.x * size.x + size.y * size.y + size.z * size.z) * 0.5 * kMm;
        // Fit the bounding sphere in whichever of the vertical or horizontal field of view is narrower.
        const double halfV = qDegreesToRadians(kFovDegrees / 2.0);
        const double aspect = double(std::max(1, width())) / std::max(1, height());
        const double halfH = std::atan(std::tan(halfV) * aspect);
        m_distance = float(std::max(4.0, radius / std::sin(std::min(halfV, halfH)) * 1.05));
    }
    m_yaw = -125.0f;  // from the front-left, looking in
    m_pitch = 16.0f;  // low enough to see the horizon and the sky behind the roof
}

void View3D::upload()
{
    std::vector<Vertex> verts;
    verts.reserve(m_mesh.triangles.size() * 3 + 6);
    // Walking, surfaces inside the rooms are lit as rooms. A face is inside when a
    // step off it, along its normal, is in a room on the plan (roofs and siding never are).
    const Project &project = m_doc->project();
    std::vector<std::pair<Polygon, std::pair<double, double>>> rooms;  // outline, floor and ceiling heights
    if (m_walking && !m_meshSource)
        for (const Room &r : project.rooms())
            if (const Level *l = project.level(r.level); l && r.boundary.size() >= 3 && r.type != RoomType::Porch)
                rooms.push_back({r.boundary, {l->elevation - 400.0, l->elevation + l->height + 5000.0}});  // vaults rise into the roof
    auto inside = [&](const Triangle &t) {
        if (rooms.empty() || t.surface == Surface::Roof || t.surface == Surface::Siding || t.surface == Surface::Fascia)
            return false;
        const Vec3 c = (t.p[0] + t.p[1] + t.p[2]) * (1.0 / 3.0) + t.normal * 60.0;
        for (const auto &[outline, z] : rooms)
            if (c.z > z.first && c.z < z.second && containsPoint(outline, {c.x, c.y}))
                return true;
        return false;
    };
    auto add = [&](const Triangle &t) {
        const QVector3D c = t.color ? rgbVec(t.color) : colourFor(t.surface, project.exterior);
        const TexParams tx = texFor(t, project.exterior);
        const float in = inside(t) ? 1.f : 0.f;
        for (const Vec3 &p : t.p)
            verts.push_back({float(p.x) * kMm, float(p.y) * kMm, float(p.z) * kMm, float(t.normal.x),
                             float(t.normal.y), float(t.normal.z), c.x(), c.y(), c.z(), tx.kind, tx.courses,
                             tx.boards, tx.staggered, in});
    };
    // Glass goes last, after the ground: it is blended over the rest, and casts no
    // shadow, so the sun comes in through the windows.
    for (const Triangle &t : m_mesh.triangles)
        if (t.surface != Surface::Glass)
            add(t);
    // A ground plane around the house.
    m_groundFirst = int(verts.size());
    const float pad = 15.0f;
    const float x0 = m_mesh.empty() ? -10.f : float(m_mesh.min.x) * kMm - pad;
    const float y0 = m_mesh.empty() ? -10.f : float(m_mesh.min.y) * kMm - pad;
    const float x1 = m_mesh.empty() ? 30.f : float(m_mesh.max.x) * kMm + pad;
    const float y1 = m_mesh.empty() ? 30.f : float(m_mesh.max.y) * kMm + pad;
    const QVector3D g(0.34f, 0.47f, 0.24f);  // turf green
    const float gz = float(m_mesh.groundZ) * kMm - 0.002f;
    if (!m_mesh.slope.on) {
        for (auto [x, y] : {std::pair{x0, y0}, {x1, y0}, {x1, y1}, {x0, y0}, {x1, y1}, {x0, y1}})
            verts.push_back({x, y, gz, 0, 0, 1, g.x(), g.y(), g.z(), float(TexGrass), 0, 0, 0, 0});
        // And on out to the horizon, so the house sits in a landscape that fades into
        // the haze instead of on a square of turf floating in the sky.
        const float far = 1500.0f;
        const float X0 = x0 - far, Y0 = y0 - far, X1 = x1 + far, Y1 = y1 + far;
        auto quad = [&](float ax, float ay, float bx, float by) {
            for (auto [x, y] : {std::pair{ax, ay}, {bx, ay}, {bx, by}, {ax, ay}, {bx, by}, {ax, by}})
                verts.push_back({x, y, gz, 0, 0, 1, g.x(), g.y(), g.z(), float(TexGrass), 0, 0, 0, 0});
        };
        quad(X0, Y0, X1, y0);  // in front
        quad(X0, y1, X1, Y1);  // behind
        quad(X0, y0, x0, y1);  // left
        quad(x1, y0, X1, y1);  // right
    } else {
        // A walkout or split level: the ground falls across the house. Strips across the
        // fall, broken where the slope starts and ends so the creases fall on the house.
        const GroundSlope &sl = m_mesh.slope;
        const Vec2 d = sl.down, across = d.perpendicular();
        double s0 = 1e18, s1 = -1e18, t0 = 1e18, t1 = -1e18;
        for (auto [x, y] : {std::pair{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}) {
            const Vec2 c{x / kMm, y / kMm};
            s0 = std::min(s0, dot(c, d)), s1 = std::max(s1, dot(c, d));
            t0 = std::min(t0, dot(c, across)), t1 = std::max(t1, dot(c, across));
        }
        std::vector<double> cuts{s0};
        for (double s : {sl.s0, sl.s1})
            if (s > s0 && s < s1)
                cuts.push_back(s);
        cuts.push_back(s1);
        std::sort(cuts.begin(), cuts.end());
        auto at = [&](double s, double t) {
            const Vec2 c = d * s + across * t;
            return QVector3D(float(c.x) * kMm, float(c.y) * kMm, float(sl.at(c)) * kMm - 0.002f);
        };
        for (size_t i = 0; i + 1 < cuts.size(); ++i) {
            const QVector3D a = at(cuts[i], t0), b = at(cuts[i + 1], t0), c = at(cuts[i + 1], t1), e = at(cuts[i], t1);
            QVector3D n = QVector3D::crossProduct(b - a, c - a).normalized();
            if (n.z() < 0)
                n = -n;
            for (const QVector3D &v : {a, b, c, a, c, e})
                verts.push_back({v.x(), v.y(), v.z(), n.x(), n.y(), n.z(), g.x(), g.y(), g.z(), float(TexGrass), 0, 0, 0, 0});
        }
    }
    m_groundCount = int(verts.size()) - m_groundFirst;
    m_glassFirst = int(verts.size());
    for (const Triangle &t : m_mesh.triangles)
        if (t.surface == Surface::Glass)
            add(t);
    m_glassCount = int(verts.size()) - m_glassFirst;
    m_vertexCount = int(verts.size());

    m_vao.bind();
    m_vbo.bind();
    m_vbo.allocate(verts.data(), int(verts.size() * sizeof(Vertex)));
    m_program->bind();
    m_program->enableAttributeArray(0);
    m_program->enableAttributeArray(1);
    m_program->enableAttributeArray(2);
    m_program->enableAttributeArray(3);
    m_program->enableAttributeArray(4);
    m_program->setAttributeBuffer(0, GL_FLOAT, offsetof(Vertex, px), 3, sizeof(Vertex));
    m_program->setAttributeBuffer(1, GL_FLOAT, offsetof(Vertex, nx), 3, sizeof(Vertex));
    m_program->setAttributeBuffer(2, GL_FLOAT, offsetof(Vertex, r), 3, sizeof(Vertex));
    m_program->setAttributeBuffer(3, GL_FLOAT, offsetof(Vertex, tk), 4, sizeof(Vertex));
    m_program->setAttributeBuffer(4, GL_FLOAT, offsetof(Vertex, inside), 1, sizeof(Vertex));
    m_vao.release();
}

QVector3D View3D::eyePosition() const
{
    if (m_walking) {
        const Level *l = m_doc->project().level(m_walkLevel);
        const double z = (l ? l->elevation : 0.0) + kEyeHeight + m_walkLift;
        return QVector3D(float(m_walkPos.x), float(m_walkPos.y), float(z)) * kMm;
    }
    const float yaw = qDegreesToRadians(m_yaw), pitch = qDegreesToRadians(m_pitch);
    return m_target + m_distance * QVector3D(std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch));
}

QMatrix4x4 View3D::viewMatrix() const
{
    QMatrix4x4 view;
    const QVector3D eye = eyePosition();
    if (m_walking) {
        const float yaw = qDegreesToRadians(m_walkYaw), pitch = qDegreesToRadians(m_walkPitch);
        const QVector3D look(std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch));
        view.lookAt(eye, eye + look, {0, 0, 1});
    } else {
        view.lookAt(eye, m_target, {0, 0, 1});
    }
    return view;
}

QMatrix4x4 View3D::projectionMatrix(float aspect) const
{
    QMatrix4x4 projection;
    if (m_walking)
        projection.perspective(65.0f, aspect, 0.05f, 2000.0f);
    else
        projection.perspective(kFovDegrees, aspect, 0.1f, 2000.0f);
    return projection;
}

void View3D::setSunHour(double hour)
{
    m_sunHour = std::clamp(hour, 6.0, 19.5);
    update();
}

QVector3D View3D::sunDirection() const
{
    // A mid-latitude sun at the equinox: up in the east, south at noon, down in the west.
    const double t = (m_sunHour - 6.0) / 12.0;
    const double elevation = qDegreesToRadians(std::max(6.0, 58.0 * std::sin(std::numbers::pi * std::clamp(t, 0.0, 1.0))));
    const double azimuth = qDegreesToRadians(90.0 + 180.0 * t);  // from north, clockwise
    const double northTurn = qDegreesToRadians(m_doc->project().site.northAngle);
    const QVector3D north(float(std::sin(northTurn)), float(std::cos(northTurn)), 0);
    const QVector3D east(float(std::cos(northTurn)), float(-std::sin(northTurn)), 0);
    const QVector3D flat = north * float(std::cos(azimuth)) + east * float(std::sin(azimuth));
    return (flat * float(std::cos(elevation)) + QVector3D(0, 0, float(std::sin(elevation)))).normalized();
}

void View3D::ensureShadowMap()
{
    if (m_shadowFbo)
        return;
    glGenTextures(1, &m_shadowTex);
    glBindTexture(GL_TEXTURE_2D, m_shadowTex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, kShadowSize, kShadowSize, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGenFramebuffers(1, &m_shadowFbo);
    glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, m_shadowTex, 0);
    const GLenum none = GL_NONE;
    glDrawBuffers(1, &none);
    glReadBuffer(GL_NONE);
    m_shadows = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}

void View3D::drawScene(GLuint target, int w, int h)
{
    if (m_dirty) {
        QElapsedTimer t;
        t.start();
        rebuild();
        upload();
        m_dirty = false;
        m_lastRebuildMs = t.elapsed();
    }
    // The sun's view of the house, for shadows.
    const QVector3D L = sunDirection();
    QVector3D centre(6, 4, 0);
    float radius = 20;
    if (!m_mesh.empty()) {
        const Vec3 c = (m_mesh.min + m_mesh.max) * 0.5;
        const Vec3 size = m_mesh.max - m_mesh.min;
        centre = QVector3D(float(c.x), float(c.y), float(c.z)) * kMm;
        radius = float(std::sqrt(size.x * size.x + size.y * size.y + size.z * size.z) * 0.5 * kMm) + 8.0f;
    }
    QMatrix4x4 lightView, lightProj;
    lightView.lookAt(centre + L * radius * 2.0f, centre, std::abs(L.z()) > 0.99f ? QVector3D(0, 1, 0) : QVector3D(0, 0, 1));
    lightProj.ortho(-radius, radius, -radius, radius, 0.1f, radius * 4.0f);
    const QMatrix4x4 lightMvp = lightProj * lightView;

    ensureShadowMap();
    if (m_shadows) {
        glBindFramebuffer(GL_FRAMEBUFFER, m_shadowFbo);
        glViewport(0, 0, kShadowSize, kShadowSize);
        glClear(GL_DEPTH_BUFFER_BIT);
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(2.0f, 4.0f);
        m_depthProgram->bind();
        m_depthProgram->setUniformValue("lightMvp", lightMvp);
        m_vao.bind();
        glDrawArrays(GL_TRIANGLES, 0, m_groundFirst);  // the ground casts nothing
        m_vao.release();
        glDisable(GL_POLYGON_OFFSET_FILL);
    }

    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glViewport(0, 0, w, h);
    // Pictures for the plan set: a paler sky, like a rendering's.
    const QColor sky = m_soft ? QColor::fromRgbF(theme().sky.redF() * 0.45 + 0.55, theme().sky.greenF() * 0.45 + 0.55,
                                                 theme().sky.blueF() * 0.45 + 0.55)
                              : theme().sky;
    glClearColor(sky.redF(), sky.greenF(), sky.blueF(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    const QMatrix4x4 viewProjection = projectionMatrix(float(w) / std::max(1, h)) * viewMatrix();
    if (m_skyProgram && m_skyProgram->isLinked()) {
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_FALSE);
        m_skyProgram->bind();
        m_skyProgram->setUniformValue("inverseViewProjection", viewProjection.inverted());
        m_skyProgram->setUniformValue("horizon", QVector3D(sky.redF(), sky.greenF(), sky.blueF()));
        m_skyProgram->setUniformValue("zenith", QVector3D(0.42f, 0.62f, 0.85f));
        m_skyProgram->setUniformValue("below", QVector3D(0.80f, 0.80f, 0.78f));
        m_vao.bind();
        glDrawArrays(GL_TRIANGLES, 0, 3);
        m_vao.release();
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
    }
    m_program->bind();
    m_program->setUniformValue("mvp", viewProjection);
    m_program->setUniformValue("lightMvp", lightMvp);
    m_program->setUniformValue("lightDir", L);
    m_program->setUniformValue("eye", eyePosition());
    m_program->setUniformValue("skyColour", QVector3D(sky.redF(), sky.greenF(), sky.blueF()));
    m_program->setUniformValue("shadowOn", m_shadows ? 1.0f : 0.0f);
    m_program->setUniformValue("glassPass", 0.0f);
    m_program->setUniformValue("interior", m_walking ? 1.0f : 0.0f);
    m_program->setUniformValue("soft", m_soft ? 1.0f : 0.0f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_shadowTex);
    m_program->setUniformValue("shadowMap", 0);
    m_vao.bind();
    glDrawArrays(GL_TRIANGLES, 0, m_showGround ? m_glassFirst : m_groundFirst);
    // Then the glass, see-through: blended over what is behind it, without hiding it from later panes.
    if (m_glassCount > 0) {
        m_program->setUniformValue("glassPass", 1.0f);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glDrawArrays(GL_TRIANGLES, m_glassFirst, m_glassCount);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    m_vao.release();
}

void View3D::setMeshOptions(const MeshOptions &options)
{
    m_options = options;
    m_dirty = true;
    update();
}

void View3D::setShowGround(bool on)
{
    m_showGround = on;
    update();
}

void View3D::paintGL()
{
    const qreal dpr = devicePixelRatioF();
    drawScene(defaultFramebufferObject(), int(width() * dpr), int(height() * dpr));
}

QImage View3D::renderImage(double scale)
{
    makeCurrent();
    const QSize size(int(width() * scale), int(height() * scale));
    QOpenGLFramebufferObjectFormat format;
    format.setAttachment(QOpenGLFramebufferObject::Depth);
    format.setSamples(4);
    QOpenGLFramebufferObject fbo(size, format);
    drawScene(fbo.handle(), size.width(), size.height());
    QImage image = fbo.toImage();
    doneCurrent();
    return image;
}

std::vector<QImage> View3D::presentationImages(QSize size)
{
    // Save the camera and view, show the whole finished house, then put everything back.
    const QVector3D target = m_target;
    const float yaw = m_yaw, pitch = m_pitch, distance = m_distance;
    const bool walking = m_walking;
    const hewn::MeshOptions options = m_options;
    const bool ground = m_showGround;
    m_walking = false;
    m_allLevels = true;
    m_options = MeshOptions{};
    m_showGround = true;
    m_dirty = true;
    std::vector<QImage> out;
    makeCurrent();
    QOpenGLFramebufferObjectFormat format;
    format.setAttachment(QOpenGLFramebufferObject::Depth);
    format.setSamples(4);
    QOpenGLFramebufferObject fbo(size, format);
    if (m_dirty) {
        rebuild();
        upload();
        m_dirty = false;
    }
    m_soft = true;
    fitCamera();
    m_distance *= 0.72f;
    m_pitch = 16.0f;
    const float backYaw = m_yaw + 180.0f;
    const std::vector<double> &cover = m_doc->project().planSet.coverCamera;
    if (cover.size() == 6) {
        // The view chosen for the cover.
        m_target = QVector3D(float(cover[0]), float(cover[1]), float(cover[2]));
        m_yaw = float(cover[3]), m_pitch = float(cover[4]), m_distance = float(cover[5]);
    }
    drawScene(fbo.handle(), size.width(), size.height());
    out.push_back(fbo.toImage());
    fitCamera();
    m_distance *= 0.72f;
    m_pitch = 16.0f;
    m_yaw = backYaw;  // the back corner
    drawScene(fbo.handle(), size.width(), size.height());
    out.push_back(fbo.toImage());
    m_soft = false;
    doneCurrent();
    m_target = target;
    m_yaw = yaw;
    m_pitch = pitch;
    m_distance = distance;
    m_walking = walking;
    m_allLevels = false;
    m_options = options;
    m_showGround = ground;
    m_dirty = true;
    update();
    return out;
}

// ----------------------------------------------------------------- walking

void View3D::startWalk()
{
    const WalkPose pose = walkStart(m_doc->project());
    m_walkPos = pose.position;
    m_walkLevel = pose.level;
    m_walkYaw = float(qRadiansToDegrees(std::atan2(pose.facing.y, pose.facing.x)));
    m_walkPitch = 0;
    m_walkLift = 0;
}

// Up or down the stairs: the eye follows the treads, easing from one to the next.
void View3D::followStairs(double dt)
{
    const double target = walkStairHeight(m_doc->project(), m_walkLevel, m_walkPos);
    const double k = dt <= 0 ? 1.0 : std::min(1.0, dt * 10.0);
    m_walkLift += (target - m_walkLift) * k;
    if (std::abs(target - m_walkLift) < 1.0)
        m_walkLift = target;
}

void View3D::walkTo(Vec2 to, double dt)
{
    const Id before = m_walkLevel;
    const Project &p = m_doc->project();
    m_walkPos = walkMove(p, m_walkLevel, m_walkPos, to);
    if (m_walkLevel != before) {
        // Onto another floor: keep the eye where it was, measured from the new floor.
        const Level *a = p.level(before), *b = p.level(m_walkLevel);
        if (a && b)
            m_walkLift += a->elevation - b->elevation;
    }
    followStairs(dt);
}

void View3D::setWalking(bool on)
{
    if (on == m_walking)
        return;
    m_walking = on;
    m_keys.clear();
    if (on) {
        startWalk();
        setFocus();
        m_walkClock.start();
        m_walkTimer.start();
        setToolTip(tr("W A S D or arrows to walk, drag to look around, Page Up/Down to change floors, Esc to stop"));
    } else {
        m_walkTimer.stop();
        setToolTip(tr("Drag to turn the house, right-drag to move, scroll to zoom, double-click to reset"));
    }
    m_dirty = true;
    update();
    emit walkingChanged(on);
}

void View3D::changeWalkFloor(int step)
{
    const auto &levels = m_doc->project().levels();
    for (size_t i = 0; i < levels.size(); ++i)
        if (levels[i].id == m_walkLevel) {
            const int j = std::clamp(int(i) + step, 0, int(levels.size()) - 1);
            m_walkLevel = levels[size_t(j)].id;
            break;
        }
    // Land somewhere you can stand: in a room, clear of walls and stair holes.
    m_walkPos = walkLanding(m_doc->project(), m_walkLevel, m_walkPos);
    m_walkLift = 0;
    followStairs(0);
    update();
}

void View3D::walkTick()
{
    const double dt = std::min(0.1, m_walkClock.restart() / 1000.0);
    if (m_keys.isEmpty()) {
        if (std::abs(walkStairHeight(m_doc->project(), m_walkLevel, m_walkPos) - m_walkLift) > 0.5) {
            followStairs(dt);
            update();
        }
        return;
    }
    const bool run = m_keys.contains(Qt::Key_Shift);
    const double speed = (run ? 3.0 : 1.4) * 1000.0 * dt;  // mm this tick
    const double yaw = qDegreesToRadians(double(m_walkYaw));
    const Vec2 forward{std::cos(yaw), std::sin(yaw)}, right{std::sin(yaw), -std::cos(yaw)};
    Vec2 move{0, 0};
    if (m_keys.contains(Qt::Key_W) || m_keys.contains(Qt::Key_Up))
        move = move + forward;
    if (m_keys.contains(Qt::Key_S) || m_keys.contains(Qt::Key_Down))
        move = move - forward;
    if (m_keys.contains(Qt::Key_D))
        move = move + right;
    if (m_keys.contains(Qt::Key_A))
        move = move - right;
    if (m_keys.contains(Qt::Key_Left))
        m_walkYaw += float(90.0 * dt);
    if (m_keys.contains(Qt::Key_Right))
        m_walkYaw -= float(90.0 * dt);
    if (move.length() > 1e-6)
        walkTo(m_walkPos + move.normalized() * speed, dt);
    else
        followStairs(dt);
    update();
}

void View3D::keyPressEvent(QKeyEvent *event)
{
    if (!m_walking) {
        if (event->key() == Qt::Key_Escape && m_colorTool != ColorTool::Off) {
            setColorTool(ColorTool::Off);
            return;
        }
        QOpenGLWidget::keyPressEvent(event);
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        setWalking(false);
        return;
    }
    if (event->key() == Qt::Key_PageUp || event->key() == Qt::Key_PageDown) {
        changeWalkFloor(event->key() == Qt::Key_PageUp ? 1 : -1);
        return;
    }
    if (!event->isAutoRepeat())
        m_keys.insert(event->key());
}

void View3D::keyReleaseEvent(QKeyEvent *event)
{
    if (m_walking && !event->isAutoRepeat())
        m_keys.remove(event->key());
    else
        QOpenGLWidget::keyReleaseEvent(event);
}

void View3D::focusOutEvent(QFocusEvent *event)
{
    m_keys.clear();
    QOpenGLWidget::focusOutEvent(event);
}

void View3D::mousePressEvent(QMouseEvent *event)
{
    m_lastMouse = event->pos();
    m_pressPos = event->pos();
    m_dragged = false;
    setFocus();
}

void View3D::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_dragged || m_walking)
        return;
    const bool menu = event->button() == Qt::RightButton;
    if (!menu && event->button() == Qt::LeftButton && m_colorTool == ColorTool::Off) {
        emit clicked(pickAt(event->position()), event->globalPosition().toPoint());
        return;
    }
    if (!menu && !(event->button() == Qt::LeftButton && m_colorTool != ColorTool::Off))
        return;
    const Pick pick = pickAt(event->position());
    if (pick.hit)
        emit surfaceClicked(pick, event->globalPosition().toPoint(), menu);
}

void View3D::setColorTool(ColorTool tool)
{
    if (m_colorTool == tool)
        return;
    m_colorTool = tool;
    setMouseTracking(tool != ColorTool::Off);
    if (tool == ColorTool::Off)
        QToolTip::hideText();
    emit colorToolChanged(tool);
    setCursor(tool == ColorTool::Eyedropper ? Qt::CrossCursor
              : tool == ColorTool::Paint    ? Qt::PointingHandCursor
                                            : Qt::ArrowCursor);
}

QVector3D View3D::rayAt(QPointF pos) const
{
    const QVector3D eye = eyePosition();
    const QMatrix4x4 inv = (projectionMatrix(float(std::max(1, width())) / std::max(1, height())) * viewMatrix()).inverted();
    const float nx = float(2.0 * pos.x() / std::max(1, width()) - 1.0), ny = float(1.0 - 2.0 * pos.y() / std::max(1, height()));
    const QVector3D far = inv.map(QVector3D(nx, ny, 1.0f));
    return (far - eye).normalized();
}

// Nearest triangle hit along a ray (Moller-Trumbore), in metres; 1e9 if none.
float View3D::hitDistance(QVector3D eye, QVector3D dir, int *triangle) const
{
    float best = 1e9f;
    for (size_t i = 0; i < m_mesh.triangles.size(); ++i) {
        const Triangle &t = m_mesh.triangles[i];
        const QVector3D v0 = QVector3D(float(t.p[0].x), float(t.p[0].y), float(t.p[0].z)) * kMm;
        const QVector3D e1 = QVector3D(float(t.p[1].x), float(t.p[1].y), float(t.p[1].z)) * kMm - v0;
        const QVector3D e2 = QVector3D(float(t.p[2].x), float(t.p[2].y), float(t.p[2].z)) * kMm - v0;
        const QVector3D h = QVector3D::crossProduct(dir, e2);
        const float a = QVector3D::dotProduct(e1, h);
        if (std::abs(a) < 1e-9f)
            continue;
        const QVector3D sv = eye - v0;
        const float u = QVector3D::dotProduct(sv, h) / a;
        if (u < 0 || u > 1)
            continue;
        const QVector3D q = QVector3D::crossProduct(sv, e1);
        const float v = QVector3D::dotProduct(dir, q) / a;
        if (v < 0 || u + v > 1)
            continue;
        const float d = QVector3D::dotProduct(e2, q) / a;
        if (d > 0.01f && d < best) {
            best = d;
            if (triangle)
                *triangle = int(i);
        }
    }
    return best;
}

View3D::Pick View3D::pickAt(QPointF pos) const
{
    Pick pick;
    const QVector3D eye = eyePosition();
    const QVector3D dir = rayAt(pos);
    int index = -1;
    const float d = hitDistance(eye, dir, &index);
    if (index < 0)
        return pick;
    const Triangle &t = m_mesh.triangles[size_t(index)];
    const QVector3D at = (eye + dir * d) / kMm;
    const QVector3D back = (eye + dir * std::max(0.0f, d - 0.15f)) / kMm;
    pick.hit = true;
    pick.surface = t.surface;
    pick.point = {at.x(), at.y(), at.z()};
    pick.cameraSide = {back.x(), back.y(), back.z()};
    pick.normal = t.normal;
    pick.color = t.color ? t.color : surfaceColor(t.surface, m_doc->project().exterior);
    return pick;
}

void View3D::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint d = event->pos() - m_lastMouse;
    m_lastMouse = event->pos();
    if ((event->pos() - m_pressPos).manhattanLength() > 4)
        m_dragged = true;
    if (event->buttons() == Qt::NoButton) {
        if (m_colorTool != ColorTool::Off && !m_walking)
            showHoverTip(event->position(), event->globalPosition().toPoint());
        return;
    }
    if (m_walking) {
        if (event->buttons() & Qt::LeftButton) {
            m_walkYaw -= d.x() * 0.25f;
            m_walkPitch = std::clamp(m_walkPitch - d.y() * 0.2f, -75.0f, 75.0f);
            update();
        }
        return;
    }
    const bool pan = (event->buttons() & (Qt::RightButton | Qt::MiddleButton)) ||
                     ((event->buttons() & Qt::LeftButton) && (event->modifiers() & Qt::ShiftModifier));
    if (pan) {
        const float yaw = qDegreesToRadians(m_yaw);
        const QVector3D right(-std::sin(yaw), std::cos(yaw), 0);
        const float scale = m_distance * 0.0015f;
        m_target += (-d.x() * right + d.y() * QVector3D(std::cos(yaw), std::sin(yaw), 0) * -1.0f) * scale;
    } else if (event->buttons() & Qt::LeftButton) {
        m_yaw -= d.x() * 0.4f;
        m_pitch = std::clamp(m_pitch + d.y() * 0.3f, 3.0f, 89.0f);
    }
    keepCameraSane();
    update();
}

void View3D::showHoverTip(QPointF pos, QPoint globalPos)
{
    // Picking walks every triangle, so on a big house look at most every 40 ms.
    if (m_hoverClock.isValid() && m_hoverClock.elapsed() < 40)
        return;
    m_hoverClock.restart();
    const Pick pick = pickAt(pos);
    const QString text = pick.hit && m_hoverText ? m_hoverText(pick) : QString();
    if (text.isEmpty())
        QToolTip::hideText();
    else
        QToolTip::showText(globalPos + QPoint(16, 20), text, this);
}

void View3D::wheelEvent(QWheelEvent *event)
{
    if (m_walking) {
        // Scrolling steps forward or back.
        const double yaw = qDegreesToRadians(double(m_walkYaw));
        const double step = event->angleDelta().y() * 2.0;
        walkTo(m_walkPos + Vec2{std::cos(yaw), std::sin(yaw)} * step, 0);
        update();
        return;
    }
    // Zoom toward whatever is under the mouse: the house if the pointer is on it, else the ground.
    const float factor = std::clamp(std::pow(0.999f, float(event->angleDelta().y())), 0.2f, 5.0f);
    const float next = std::clamp(m_distance * factor, 1.0f, 500.0f);
    const float f = next / m_distance;
    const QVector3D eye = eyePosition();
    const QVector3D dir = rayAt(event->position());
    const float best = hitDistance(eye, dir, nullptr);
    QVector3D focus = m_target;
    if (best < 1e8f) {
        focus = eye + dir * best;
    } else if (dir.z() < -1e-3f) {
        const float gz = float(m_mesh.groundZ) * kMm;
        focus = eye + dir * ((gz - eye.z()) / dir.z());  // the ground
    }
    // Ground near the horizon is very far off: zooming toward it would fling
    // the camera away, so don't reach further than a few times the distance.
    const float reach = (focus - eye).length(), maxReach = m_distance * 3;
    if (reach > maxReach)
        focus = eye + (focus - eye) * (maxReach / reach);
    // Scale the camera about the focus point: it stays under the mouse.
    m_target = focus + (m_target - focus) * f;
    m_distance = next;
    keepCameraSane();
    update();
}

void View3D::mouseDoubleClickEvent(QMouseEvent *)
{
    if (m_walking) {
        startWalk();
        update();
    } else {
        resetCamera();
    }
}
