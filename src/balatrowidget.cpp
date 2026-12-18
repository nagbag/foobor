#include "balatrowidget.h"
#include <QOpenGLFunctions>
#include <QApplication>
#include <QWindow>

static const char *vertSrc = R"(
#version 330 core
in vec2 position;
void main() {
    gl_Position = vec4(position, 0.0, 1.0);
}
)";

static const char *fragSrc = R"(
#version 330 core
uniform vec2  iResolution;
uniform float iTime;
uniform float uSaturation;
uniform vec4  colour1;
uniform vec4  colour2;
uniform vec4  colour3;
out vec4 fragColor;

#define SPIN_ROTATION -2.0
#define SPIN_SPEED 7.0
#define CONTRAST 3.5
#define LIGHTING 0.4
#define SPIN_AMOUNT 0.25
#define SPIN_EASE 1.0

vec4 effect(vec2 screenSize, vec2 screen_coords) {
    vec2 uv = (screen_coords - 0.5 * screenSize) / length(screenSize);

    float uv_len = length(uv);
    float speed = SPIN_ROTATION * SPIN_EASE * 0.2 + 302.2;
    float new_pixel_angle = atan(uv.y, uv.x) + speed
        - SPIN_EASE * 20.0 * (1.0 * SPIN_AMOUNT * uv_len + (1.0 - 1.0 * SPIN_AMOUNT));

    vec2 mid = (screenSize / length(screenSize)) / 2.0;
    uv = vec2(uv_len * cos(new_pixel_angle) + mid.x,
              uv_len * sin(new_pixel_angle) + mid.y) - mid;

    uv *= 30.0;
    float spd = iTime * SPIN_SPEED;
    vec2 uv2 = vec2(uv.x + uv.y);

    for (int i = 0; i < 5; i++) {
        uv2 += sin(max(uv.x, uv.y)) + uv;
        uv  += 0.5 * vec2(cos(5.1123314 + 0.353 * uv2.y + spd * 0.131121),
                          sin(uv2.x - 0.113 * spd));
        uv  -= 1.0 * cos(uv.x + uv.y) - 1.0 * sin(uv.x * 0.711 - uv.y);
    }

    float contrast_mod = 0.25 * CONTRAST + 0.5 * SPIN_AMOUNT + 1.2;
    float paint_res = min(2.0, max(0.0, length(uv) * 0.035 * contrast_mod));
    float c1p = max(0.0, 1.0 - contrast_mod * abs(1.0 - paint_res));
    float c2p = max(0.0, 1.0 - contrast_mod * abs(paint_res));
    float c3p = 1.0 - min(1.0, c1p + c2p);
    float light = (LIGHTING - 0.2) * max(c1p * 5.0 - 4.0, 0.0)
                + LIGHTING * max(c2p * 5.0 - 4.0, 0.0);




    vec4 col = (0.3 / CONTRAST) * colour1
             + (1.0 - 0.3 / CONTRAST) * (colour1 * c1p + colour2 * c2p
             + vec4(c3p * colour3.rgb, c3p * colour1.a)) + light;

    // Desaturate when not playing
    float grey = dot(col.rgb, vec3(0.299, 0.587, 0.114));
    col.rgb = mix(vec3(grey), col.rgb, uSaturation);
    return col;
}

void main() {
    fragColor = effect(iResolution, gl_FragCoord.xy);
}
)";


BalatroBgWidget::BalatroBgWidget(QWidget *parent)
    : QOpenGLWidget(parent)
    , m_c1(Qt::black), m_c2(Qt::black), m_c3(Qt::black)
{
    connect(&m_timer, &QTimer::timeout, this, [this]{
        if (shouldRender()) update();
    });
    m_timer.start(16); // ~60fps
    m_elapsed.start();
}

void BalatroBgWidget::setColors(const QColor &c1, const QColor &c2, const QColor &c3)
{
    m_c1 = c1; m_c2 = c2; m_c3 = c3;
    update();
}

void BalatroBgWidget::initializeGL()
{
    m_program.addShaderFromSourceCode(QOpenGLShader::Vertex,   vertSrc);
    m_program.addShaderFromSourceCode(QOpenGLShader::Fragment, fragSrc);
    m_program.link();

    // Core-profile GL (what macOS gives us) has no client-side vertex arrays
    // and requires a VAO, so the quad lives in a VBO captured by a VAO.
    static const float verts[] = { -1,-1,  1,-1,  1,1,  -1,-1,  1,1,  -1,1 };
    m_vao.create();
    QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);
    m_vbo.create();
    m_vbo.bind();
    m_vbo.allocate(verts, sizeof(verts));
    m_program.bind();
    const int loc = m_program.attributeLocation("position");
    m_program.enableAttributeArray(loc);
    m_program.setAttributeBuffer(loc, GL_FLOAT, 0, 2);
    m_program.release();
    m_vbo.release();
}

void BalatroBgWidget::resizeGL(int w, int h) {
    QOpenGLContext::currentContext()->functions()->glViewport(0, 0, w, h);
    emit resized();
}
void BalatroBgWidget::paintGL()
{
    QOpenGLFunctions *f = QOpenGLContext::currentContext()->functions();

    // Real time delta since last frame
    qint64 now = m_elapsed.elapsed();
    float dt = (now - m_lastElapsed) / 1000.0f;
    m_lastElapsed = now;

    // Clamp dt to avoid huge jumps if the window was hidden etc.
    dt = qMin(dt, 0.1f);

    // Advance blend
    if (m_playing)
        m_blend = qMin(1.0f, m_blend + dt / 2.0f);
    else
        m_blend = qMax(0.0f, m_blend - dt / 5.0f);

    float speed      = 0.15f + m_blend * (1.0f - 0.15f);
    float saturation = 0.4f  + m_blend * (1.0f - 0.4f);

    // Accumulate shader time at current speed
    m_shaderTime += dt * speed;

    m_program.bind();
    // gl_FragCoord is in device pixels; width()/height() are logical, so on a
    // Retina / scaled display the shader would see half the real resolution.
    const qreal dpr = devicePixelRatioF();
    m_program.setUniformValue("iResolution", QVector2D(width() * dpr, height() * dpr));
    m_program.setUniformValue("iTime",       m_shaderTime);
    m_program.setUniformValue("uSaturation", saturation);
    m_program.setUniformValue("colour1",     QVector4D(m_c1.redF(), m_c1.greenF(), m_c1.blueF(), 1.0f));
    m_program.setUniformValue("colour2",     QVector4D(m_c2.redF(), m_c2.greenF(), m_c2.blueF(), 1.0f));
    m_program.setUniformValue("colour3",     QVector4D(m_c3.redF(), m_c3.greenF(), m_c3.blueF(), 1.0f));

    QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);
    f->glDrawArrays(GL_TRIANGLES, 0, 6);
    m_program.release();
}
void BalatroBgWidget::setPlaying(bool playing)
{
    m_playing = playing;
}
bool BalatroBgWidget::shouldRender() const
{
    if (!m_animationsEnabled || !isVisible())
        return false;
    QWidget *topLevel = window();
    if (!topLevel)
        return true;
    if (topLevel->isMinimized())
        return false;
    if (m_stopMode == StopMode::NotExposed) {
        if (QWindow *handle = topLevel->windowHandle()) {
            if (!handle->isExposed())
                return false;
        }
    }
    return true;
}
void BalatroBgWidget::setStopMode(StopMode mode)
{
    m_stopMode = mode;
}


void BalatroBgWidget::setAnimationsEnabled(bool enabled)
{
    m_animationsEnabled = enabled;
}
