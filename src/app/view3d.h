#pragma once
// A live 3D view of the plan. Drag to orbit, right-drag (or two-finger drag
// with Shift) to pan, scroll to zoom. Rebuilt whenever the plan changes.
#include "mesh.h"

#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QVector3D>
#include <memory>

class Document;

class View3D : public QOpenGLWidget, protected QOpenGLExtraFunctions {
    Q_OBJECT
public:
    explicit View3D(Document *doc, QWidget *parent = nullptr);
    ~View3D() override;

    // Frames the whole house from the front-left corner.
    void resetCamera();

    // Sets the format every 3D view needs (call before QApplication is created).
    static void setDefaultSurfaceFormat();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    void rebuild();
    void fitCamera();
    void upload();
    QMatrix4x4 viewMatrix() const;

    Document *m_doc;
    hewn::Mesh m_mesh;
    bool m_dirty = true;
    bool m_fitPending = true;
    int m_vertexCount = 0;
    int m_groundFirst = 0, m_groundCount = 0;

    std::unique_ptr<QOpenGLShaderProgram> m_program;
    QOpenGLVertexArrayObject m_vao;
    QOpenGLBuffer m_vbo{QOpenGLBuffer::VertexBuffer};

    // Orbit camera around m_target, in metres.
    QVector3D m_target;
    float m_yaw = -125.0f;    // degrees, around the vertical axis
    float m_pitch = 28.0f;   // degrees above the horizon
    float m_distance = 20.0f;
    QPoint m_lastMouse;
};
