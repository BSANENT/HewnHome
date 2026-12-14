#pragma once
// A live 3D view of the plan. Drag to orbit, right-drag (or two-finger drag
// with Shift) to pan, scroll to zoom. Rebuilt whenever the plan changes.
// The sun casts shadows and can be set to a time of day. Walk mode puts the
// camera at eye height: W A S D or the arrows to move, drag to look around,
// Page Up and Page Down to change floors, Esc to stop.
#include "mesh.h"
#include "model.h"

#include <QElapsedTimer>
#include <QImage>
#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QSet>
#include <QTimer>
#include <QVector3D>
#include <functional>
#include <memory>

class Document;

class View3D : public QOpenGLWidget, protected QOpenGLExtraFunctions {
    Q_OBJECT
public:
    explicit View3D(Document *doc, QWidget *parent = nullptr);
    ~View3D() override;

    // Frames the whole house from the front-left corner.
    void resetCamera();
    // Puts the orbit camera at a target (metres, y up), angle and distance.
    void setOrbit(QVector3D target, float yaw, float pitch, float distance)
    {
        m_target = target;
        m_yaw = yaw;
        m_pitch = pitch;
        m_distance = distance;
        m_fitPending = false;
        update();
    }

    // Frames the whole house from an angle (yaw and pitch in degrees), `zoom` times the fitted distance.
    void frameHouse(float yaw, float pitch, float zoom = 1.0f)
    {
        if (m_mesh.empty()) {
            m_fitPending = true;
            m_dirty = true;
        } else {
            fitCamera();
        }
        m_yaw = yaw;
        m_pitch = pitch;
        m_distance *= zoom;
        m_pendingYaw = yaw, m_pendingPitch = pitch, m_pendingZoom = zoom;
        update();
    }
    float yaw() const { return m_yaw; }
    // The orbit camera as the plan set keeps it for the cover picture (PlanSetSettings::coverCamera).
    std::vector<double> cameraPose() const
    {
        return {m_target.x(), m_target.y(), m_target.z(), m_yaw, m_pitch, m_distance};
    }
    void setYaw(float yaw)
    {
        m_yaw = yaw;
        update();
    }

    // Sets the format every 3D view needs (call before QApplication is created).
    static void setDefaultSurfaceFormat();

    // Hour of the day, 6 (sunrise) to 19 (evening). The site plan's north sets where the sun is.
    void setSunHour(double hour);
    // Hide the ground to see the foundation below grade.
    void setShowGround(bool on);
    // Finished or framing view, and which parts to leave off.
    void setMeshOptions(const hewn::MeshOptions &options);
    const hewn::MeshOptions &meshOptions() const { return m_options; }
    bool showGround() const { return m_showGround; }
    double sunHour() const { return m_sunHour; }

    // Shows another model instead of the document's (the Pole Barn section uses this).
    void setMeshSource(std::function<hewn::Mesh(const hewn::MeshOptions &)> source)
    {
        m_meshSource = std::move(source);
        markDirty();
    }
    // The model changed: rebuild on the next frame.
    void markDirty()
    {
        m_dirty = true;
        update();
    }

    void setWalking(bool on);
    bool isWalking() const { return m_walking; }
    // Walking: stand at a point of a floor (model millimetres), looking along yaw (degrees from +x) and pitch.
    void setWalkPose(hewn::Vec2 position, hewn::Id level, float yaw, float pitch = 0)
    {
        m_walkPos = position;
        m_walkLevel = level;
        m_walkYaw = yaw;
        m_walkPitch = pitch;
        m_walkLift = 0;
        followStairs(0);
        update();
    }

    // What is under a point of the widget: the nearest surface, in model millimetres.
    struct Pick {
        bool hit = false;
        hewn::Surface surface = hewn::Surface::Wall;
        hewn::Vec3 point, normal;
        hewn::Vec3 cameraSide;  // a little way back toward the camera, to find the room it faces
        unsigned color = 0;     // the colour it is drawn in
    };
    Pick pickAt(QPointF pos) const;

    // Hide this / show only this: leave a kind of surface out of the 3D (the roof,
    // the glass, the cabinets...), or show nothing else. Not saved with the plan.
    void hideSurface(hewn::Surface s);
    void showOnlySurface(hewn::Surface s);
    void showAllSurfaces();
    bool anySurfaceHidden() const { return !m_hiddenSurfaces.empty() || m_onlySurface >= 0; }
    bool surfaceShown(hewn::Surface s) const;

    // Colour tools: off, pick up a colour (eyedropper), or paint it on with a click.
    enum class ColorTool { Off, Eyedropper, Paint };
    void setColorTool(ColorTool tool);
    ColorTool colorTool() const { return m_colorTool; }
    // While a colour tool is on: what a click on the part under the mouse would do
    // ("Paint siding Navy"), shown beside the pointer. Empty: nothing to say.
    void setHoverText(std::function<QString(const Pick &)> text) { m_hoverText = std::move(text); }

    // The whole finished house from the front corner (or the plan set's cover camera) and the
    // back corner, for the plan set: softer light and plain lawn, as a rendering would have.
    std::vector<QImage> presentationImages(QSize size);

    // The current view at `scale` times the widget's size, for saving.
    QImage renderImage(double scale);

signals:
    void walkingChanged(bool on);
    // A click without dragging: the right button (a menu), or the left with a colour tool on.
    void surfaceClicked(const View3D::Pick &pick, QPoint globalPos, bool menu);
    // A left click without dragging, with no colour tool on (the Pole Barn section selects with it).
    void clicked(const View3D::Pick &pick, QPoint globalPos);
    void colorToolChanged(View3D::ColorTool tool);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    void rebuild();
    void fitCamera();
    void keepCameraSane();
    void upload();
    void ensureShadowMap();
    void drawScene(GLuint target, int w, int h);
    QMatrix4x4 viewMatrix() const;
    QMatrix4x4 projectionMatrix(float aspect) const;
    QVector3D eyePosition() const;
    QVector3D rayAt(QPointF pos) const;  // direction from the eye through a widget point
    float hitDistance(QVector3D eye, QVector3D dir, int *triangle) const;
    QVector3D sunDirection() const;
    void walkTick();
    void startWalk();
    void changeWalkFloor(int step);
    void walkTo(hewn::Vec2 to, double dt);
    void followStairs(double dt);

    Document *m_doc;
    float m_pendingYaw = 0, m_pendingPitch = 0, m_pendingZoom = 0;  // frameHouse() before the model was built
    hewn::Mesh m_mesh;
    std::vector<int> m_hiddenSurfaces;
    int m_onlySurface = -1;
    bool m_dirty = true;
    // Model edits come in bursts while dragging. On a big house a rebuild takes
    // a while, so the 3D catches up a moment later instead of on every mouse move.
    QTimer m_changeTimer;
    qint64 m_lastRebuildMs = 0;
    std::function<hewn::Mesh(const hewn::MeshOptions &)> m_meshSource;
    bool m_fitPending = true;
    // The camera as the last automatic fit left it, to fit again on a resize until it moves.
    void rememberAutoFit();
    bool m_autoFit = false;
    float m_fitYaw = 0, m_fitPitch = 0, m_fitDistance = 0;
    QVector3D m_fitTarget;
    bool m_allLevels = false;
    int m_vertexCount = 0;
    int m_groundFirst = 0, m_groundCount = 0;
    int m_glassFirst = 0, m_glassCount = 0;  // window glass, drawn last and blended

    std::unique_ptr<QOpenGLShaderProgram> m_program;
    std::unique_ptr<QOpenGLShaderProgram> m_depthProgram;
    std::unique_ptr<QOpenGLShaderProgram> m_skyProgram;
    QOpenGLVertexArrayObject m_vao;
    QOpenGLBuffer m_vbo{QOpenGLBuffer::VertexBuffer};
    GLuint m_shadowFbo = 0, m_shadowTex = 0;
    bool m_shadows = true;
    bool m_showGround = true;
    bool m_soft = false;  // presentation pictures: softer light, plain lawn
    hewn::MeshOptions m_options;

    // Orbit camera around m_target, in metres.
    QVector3D m_target;
    float m_yaw = -125.0f;    // degrees, around the vertical axis
    float m_pitch = 16.0f;   // degrees above the horizon
    float m_distance = 20.0f;
    QPoint m_lastMouse;
    QPoint m_pressPos;
    bool m_dragged = false;
    ColorTool m_colorTool = ColorTool::Off;
    std::function<QString(const Pick &)> m_hoverText;
    QElapsedTimer m_hoverClock;
    void showHoverTip(QPointF pos, QPoint globalPos);
    double m_sunHour = 15.0;

    // Walk mode: the eye in model millimetres on a floor, looking along m_walkYaw.
    bool m_walking = false;
    hewn::Vec2 m_walkPos;
    hewn::Id m_walkLevel = 0;
    float m_walkYaw = 90.0f, m_walkPitch = 0.0f;
    double m_walkLift = 0;  // mm above the floor's level: partway up a stair
    QSet<int> m_keys;
    QTimer m_walkTimer;
    QElapsedTimer m_walkClock;
};
