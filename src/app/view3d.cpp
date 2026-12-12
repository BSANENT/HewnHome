#include "view3d.h"
#include "theme.h"

#include "document.h"

#include <QMouseEvent>
#include <QSurfaceFormat>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <vector>

using namespace hewn;

namespace {

// Interleaved vertex: position (metres), normal, colour.
struct Vertex {
    float px, py, pz;
    float nx, ny, nz;
    float r, g, b;
};

QVector3D rgbVec(unsigned rgb)
{
    return {((rgb >> 16) & 0xff) / 255.0f, ((rgb >> 8) & 0xff) / 255.0f, (rgb & 0xff) / 255.0f};
}

QVector3D colourFor(Surface s, const ExteriorFinish &ext)
{
    const unsigned trim = ext.trimColor ? ext.trimColor : ext.sidingColor;  // 0 = match siding
    switch (s) {
    case Surface::Siding: return rgbVec(ext.sidingColor);
    case Surface::Trim: return rgbVec(trim);
    case Surface::Wall: return {0.93f, 0.92f, 0.89f};
    case Surface::Floor: return {0.78f, 0.64f, 0.46f};
    case Surface::Glass: return {0.55f, 0.72f, 0.85f};
    case Surface::Stair: return {0.70f, 0.55f, 0.38f};
    case Surface::Roof: return rgbVec(ext.roofColor);
    case Surface::Fascia: return rgbVec(trim);
    case Surface::Cabinet: return {0.62f, 0.47f, 0.32f};
    case Surface::Counter: return {0.82f, 0.81f, 0.78f};
    case Surface::Appliance: return {0.74f, 0.76f, 0.78f};
    case Surface::Porcelain: return {0.97f, 0.97f, 0.96f};
    case Surface::Deck: return {0.66f, 0.50f, 0.36f};
    case Surface::Railing: return {0.95f, 0.94f, 0.91f};
    case Surface::Furniture: return {0.55f, 0.42f, 0.30f};
    case Surface::Fabric: return {0.62f, 0.64f, 0.66f};
    }
    return {1, 1, 1};
}

const char *kVertexShader = R"(#version 410 core
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec3 colour;
uniform mat4 mvp;
out vec3 vNormal;
out vec3 vColour;
void main() {
    vNormal = normal;
    vColour = colour;
    gl_Position = mvp * vec4(position, 1.0);
}
)";

const char *kFragmentShader = R"(#version 410 core
in vec3 vNormal;
in vec3 vColour;
uniform vec3 lightDir;
out vec4 fragColour;
void main() {
    vec3 n = normalize(vNormal);
    // Soft sun plus sky light, lighting both faces so thin walls never go black.
    float sun = abs(dot(n, normalize(lightDir)));
    float sky = 0.55 + 0.25 * n.z;
    fragColour = vec4(vColour * (0.35 + 0.45 * sun + 0.25 * sky), 1.0);
}
)";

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
    connect(doc, &Document::changed, this, [this] {
        m_dirty = true;
        update();
    });
}

View3D::~View3D()
{
    makeCurrent();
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
    m_vao.create();
    m_vbo.create();
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_MULTISAMPLE);
}

void View3D::resizeGL(int, int) {}

void View3D::rebuild()
{
    // Show the floor being drawn and everything below it, so you can see into it.
    m_mesh = buildMesh(m_doc->project(), m_doc->project().activeLevel());
    if (m_fitPending && !m_mesh.empty()) {
        fitCamera();
        m_fitPending = false;
    }
}

void View3D::resetCamera()
{
    // Fit on the next frame, once the model has been rebuilt.
    m_fitPending = true;
    m_dirty = true;
    update();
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
    m_pitch = 28.0f;
}

void View3D::upload()
{
    std::vector<Vertex> verts;
    verts.reserve(m_mesh.triangles.size() * 3 + 6);
    for (const Triangle &t : m_mesh.triangles) {
        const QVector3D c = t.color ? rgbVec(t.color) : colourFor(t.surface, m_doc->project().exterior);
        for (const Vec3 &p : t.p)
            verts.push_back({float(p.x) * kMm, float(p.y) * kMm, float(p.z) * kMm, float(t.normal.x),
                             float(t.normal.y), float(t.normal.z), c.x(), c.y(), c.z()});
    }
    // A ground plane around the house.
    m_groundFirst = int(verts.size());
    const float pad = 15.0f;
    const float x0 = m_mesh.empty() ? -10.f : float(m_mesh.min.x) * kMm - pad;
    const float y0 = m_mesh.empty() ? -10.f : float(m_mesh.min.y) * kMm - pad;
    const float x1 = m_mesh.empty() ? 30.f : float(m_mesh.max.x) * kMm + pad;
    const float y1 = m_mesh.empty() ? 30.f : float(m_mesh.max.y) * kMm + pad;
    const QVector3D g(0.80f, 0.85f, 0.76f);
    for (auto [x, y] : {std::pair{x0, y0}, {x1, y0}, {x1, y1}, {x0, y0}, {x1, y1}, {x0, y1}})
        verts.push_back({x, y, -0.002f, 0, 0, 1, g.x(), g.y(), g.z()});
    m_groundCount = 6;
    m_vertexCount = int(verts.size());

    m_vao.bind();
    m_vbo.bind();
    m_vbo.allocate(verts.data(), int(verts.size() * sizeof(Vertex)));
    m_program->bind();
    m_program->enableAttributeArray(0);
    m_program->enableAttributeArray(1);
    m_program->enableAttributeArray(2);
    m_program->setAttributeBuffer(0, GL_FLOAT, offsetof(Vertex, px), 3, sizeof(Vertex));
    m_program->setAttributeBuffer(1, GL_FLOAT, offsetof(Vertex, nx), 3, sizeof(Vertex));
    m_program->setAttributeBuffer(2, GL_FLOAT, offsetof(Vertex, r), 3, sizeof(Vertex));
    m_vao.release();
}

QMatrix4x4 View3D::viewMatrix() const
{
    const float yaw = qDegreesToRadians(m_yaw), pitch = qDegreesToRadians(m_pitch);
    const QVector3D eye = m_target + m_distance * QVector3D(std::cos(pitch) * std::cos(yaw),
                                                            std::cos(pitch) * std::sin(yaw), std::sin(pitch));
    QMatrix4x4 view;
    view.lookAt(eye, m_target, {0, 0, 1});
    return view;
}

void View3D::paintGL()
{
    if (m_dirty) {
        rebuild();
        upload();
        m_dirty = false;
    }
    glClearColor(theme().sky.redF(), theme().sky.greenF(), theme().sky.blueF(), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    QMatrix4x4 projection;
    projection.perspective(kFovDegrees, float(width()) / std::max(1, height()), 0.1f, 2000.0f);

    m_program->bind();
    m_program->setUniformValue("mvp", projection * viewMatrix());
    m_program->setUniformValue("lightDir", QVector3D(-0.4f, -0.7f, 0.6f));
    m_vao.bind();
    glDrawArrays(GL_TRIANGLES, 0, m_vertexCount);
    m_vao.release();
}

void View3D::mousePressEvent(QMouseEvent *event) { m_lastMouse = event->pos(); }

void View3D::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint d = event->pos() - m_lastMouse;
    m_lastMouse = event->pos();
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
    update();
}

void View3D::wheelEvent(QWheelEvent *event)
{
    m_distance = std::clamp(m_distance * std::pow(0.999f, float(event->angleDelta().y())), 1.0f, 500.0f);
    update();
}

void View3D::mouseDoubleClickEvent(QMouseEvent *) { resetCamera(); }
