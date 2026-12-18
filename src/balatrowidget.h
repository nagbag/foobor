#pragma once
#include <QOpenGLWidget>
#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QTimer>
#include <QColor>
#include <QElapsedTimer>

class BalatroBgWidget : public QOpenGLWidget
{
    Q_OBJECT
public:
    explicit BalatroBgWidget(QWidget *parent = nullptr);
    void setColors(const QColor &c1, const QColor &c2, const QColor &c3);
    void setPlaying(bool playing);
    void setAnimationsEnabled(bool enabled);
    enum class StopMode { Minimized, NotExposed };
    void setStopMode(StopMode mode);

signals:
    void resized();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

private:
    QOpenGLShaderProgram m_program;
    QOpenGLVertexArrayObject m_vao;   // required by core-profile contexts (macOS)
    QOpenGLBuffer        m_vbo{QOpenGLBuffer::VertexBuffer};
    QTimer               m_timer;
    QElapsedTimer        m_elapsed;
    QColor               m_c1, m_c2, m_c3;
    bool  m_playing = false;
    float m_blend   = 0.0f;  // 0 = paused, 1 = playing
    float m_shaderTime  = 0.0f;
    qint64 m_lastElapsed = 0;
    bool shouldRender() const;
    bool m_animationsEnabled = true;
    StopMode m_stopMode = StopMode::Minimized;
};



// test commit
