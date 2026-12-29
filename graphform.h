#ifndef GRAPHFORM_H
#define GRAPHFORM_H

#include <QWidget>
#include <QSettings>
#include "graphwidget.h"

namespace Ui
{
class GraphForm;
}

class GraphForm : public QWidget
{
    Q_OBJECT

public:
    explicit GraphForm(const QString &name = "GraphForm", QWidget *parent = nullptr);
    ~GraphForm();
    void setUnit(GraphWidget::UnitMode unit);
    void setSampleHistory(SampleHistory *newSampleHistory);
    void setColors(const QVector<QColor> &newColors);
    void setBorderColor(const QColor &newColor);
    void setGridLinesColor(const QColor &newColor);
    void setGridLinesStyle(int);
    void setLabelColor(const QColor &newColor);
    void setMaxVal(qint64 newMaxVal);
    void setWindowOpacityPercent(int percent);
    void setWindowFrameless(bool frameless);
    void setWindowAlwaysOnTop(bool enabled);
    void setWindowShowInTaskbar(bool showInTaskbar);
    GraphWidget *graphWidget() const;
    void setMaxGridDivisions(int newMaxGridDivisions);
    void setCurrentText(QString);
    void setTooltipText(QString);
    void setPaused(bool pauseState);

protected:
    void closeEvent(QCloseEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
private:
    Ui::GraphForm *ui;
    QTimer *m_saveGeometryTimer;
    QSettings *settings;
    QPoint m_dragPosition;
    QPoint m_dragStartPosition;
    SampleHistory *m_sampleHistory;
    QVector<QColor> m_colors;
    qint64 m_maxVal;      // Valore massimo corrente sull'asse Y (in Byte/s)
    int m_maxGridDivisions;
    bool m_isDragging = false;
    bool m_hasBeenShown = false;
    bool m_geometryRestored = false;
    void updateX11SkipTaskbar();
    void readSettings();
    void on_actionSettings_triggered();
    void aboutDialogRequested();
    void on_pauseChanged(bool pauseState);
private slots:
    void savePosition();
signals:
    void settingsRequested(); // custom signal
    void aboutRequested(); // custom signal
    void hideRequested(QWidget *form); // custom signal
    void pauseStateChanged(QWidget *, bool pauseState); // custom signal

};

#endif // GRAPHFORM_H
