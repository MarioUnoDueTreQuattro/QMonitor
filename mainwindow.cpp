#include "mainwindow.h"
#include "about.h"
#include "memoryreader.h"
#include "settings_dialog.h"
#include "ui_mainwindow.h"
#include "utils.h"
#include <QCloseEvent>
#include <QFile>
#include <QMenu>
#include <QMessageBox>
#include <QRegularExpression>
#include <QTextStream>
#include <QWindow>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <QPainterPath>
#include <cstring>

namespace
{
constexpr QLatin1String kGeometry("Geometry/MainWindow");
constexpr QLatin1String kWindowState("Geometry/windowState");
constexpr QLatin1String kGraphSplitter("Geometry/graphSplitter");
constexpr QLatin1String kRoundCornersSize("RoundCornersSize");
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), ui(new Ui::MainWindow), m_iface("wlp2s0"), m_lastRx(0), m_lastTx(0)
{
    ui->setupUi(this);
    // if (statusBar())
    // {
    // statusBar()->hide();
    // }
    if (QStatusBar *oldStatus = findChild<QStatusBar *>(QString(), Qt::FindDirectChildrenOnly))
    {
        qDebug() << "Deleting statusBar";
        setStatusBar(nullptr);
        oldStatus->deleteLater();
    }
    if (QMenuBar *oldBar = findChild<QMenuBar * >(QString(), Qt::FindDirectChildrenOnly))
    {
        qDebug() << "Deleting menubar";
        // QMenuBar *oldBar = menuBar();
        setMenuBar(nullptr);
        // Se vuoi liberare la memoria e distruggerla definitivamente:
        //delete oldBar;
        // oppure, più sicuro in Qt durante gli eventi:
        oldBar->deleteLater();
    }
    // setStyleSheet("QMainWindow { border: 0px; background: palette(window); }");
    // setAttribute(Qt::WA_TranslucentBackground);
    // setStyleSheet(R"(
    // QMainWindow {
    // background: palette(window);
    // border: 0px;
    // }
    // QWidget#centralwidget {
    // background-color: palette(window);
    // border-radius: 12px;
    // border: 0px solid palette(mid); /* opzionale: un bordino sottile per staccare dallo sfondo */
    // }
    // )");
    setNetworkInterface(m_iface);
    m_netForm = new GraphForm("Network", this);
    m_cpuForm = new GraphForm("CPU", this);
    m_memForm = new GraphForm("Memory", this);
    m_netForm->setWindowFlags(Qt::Window);
    m_cpuForm->setWindowFlags(Qt::Window);
    m_memForm->setWindowFlags(Qt::Window);
    setWindowTitle("Network");
    // setWindowTitle(QString("QMonitor [%1]").arg(m_iface));
    m_networkHistory = new SampleHistory(2, this); // rx, tx (bytes/s)
    m_cpuHistory = new SampleHistory(1, this); // total load (%)
    m_memoryHistory = new SampleHistory(3, this); // ram, swap, zram (% of their total)
    m_networkHistory->setHistoryName("Net");
    m_cpuHistory->setHistoryName("CPU");
    m_memoryHistory->setHistoryName("Mem");
    ui->netGraph->setSampleHistory(m_networkHistory);
    ui->cpuGraph->setSampleHistory(m_cpuHistory);
    ui->memGraph->setSampleHistory(m_memoryHistory);
    m_netForm->setSampleHistory(m_networkHistory);
    m_cpuForm->setSampleHistory(m_cpuHistory);
    m_memForm->setSampleHistory(m_memoryHistory);
    ui->netGraph->setUnitMode(GraphWidget::UnitMode::UnitModeNet);
    ui->cpuGraph->setUnitMode(GraphWidget::UnitMode::UnitModePercent);
    ui->memGraph->setUnitMode(GraphWidget::UnitMode::UnitModeMemory);
    m_netForm->setUnit(GraphWidget::UnitMode::UnitModeNet);
    m_cpuForm->setUnit(GraphWidget::UnitMode::UnitModePercent);
    m_memForm->setUnit(GraphWidget::UnitMode::UnitModeMemory);
    settings = new QSettings();
    m_MonitorNet = settings->value("MonitorNet", true).toBool();
    m_MonitorCPU = settings->value("MonitorCPU", true).toBool();
    m_MonitorMemory = settings->value("MonitorMemory", true).toBool();
    m_updateIntervalNet = settings->value("UpdateIntervalNet", 2000).toInt();
    m_updateIntervalCPU = settings->value("UpdateIntervalCPU", 2000).toInt();
    m_updateIntervalRAM = settings->value("UpdateIntervalRAM", 2000).toInt();
    m_timerNet = new QTimer(this);
    m_timerNet->setTimerType(Qt::CoarseTimer);
    connect(m_timerNet, &QTimer::timeout, this, &MainWindow::updateStats);
    m_timerNet->start(m_updateIntervalNet);
    m_timerCPU = new QTimer(this);
    m_timerCPU->setTimerType(Qt::CoarseTimer);
    connect(m_timerCPU, &QTimer::timeout, this, &MainWindow::sampleCpu);
    m_timerCPU->start(m_updateIntervalCPU);
    m_timerRAM = new QTimer(this);
    m_timerRAM->setTimerType(Qt::CoarseTimer);
    connect(m_timerRAM, &QTimer::timeout, this, &MainWindow::sampleMemory);
    m_timerRAM->start(m_updateIntervalRAM);
    ui->labelAvg->setText("");
    ui->labelMax->setText("");
    ui->labelCurrent->setText("");
    ui->labelCurrent->setVisible(true);
    ui->labelAvg_2->setText("");
    ui->labelMax_2->setText("");
    ui->labelCurrent_2->setText("");
    ui->labelCurrent_2->setVisible(true);
    ui->labelAvg_3->setText("");
    ui->labelMax_3->setText("");
    ui->labelCurrent_3->setText("");
    ui->labelCurrent_3->setVisible(true);
    readSettings();
    // ui->btnPause->setVisible(false);
    // ui->btnReset->setVisible(false);
    ui->horizontalSpacer_2->changeSize(0, 0); // setVisible(false);
    ui->horizontalSpacer_4->changeSize(0, 0); // setVisible(false);
    ui->horizontalSpacer_7->changeSize(0, 0); // setVisible(false);
    setupConnections();
    createTrayIcons();
    m_saveGeometryTimer = new QTimer(this);
    m_saveGeometryTimer->setSingleShot(true);
    m_saveGeometryTimer->setInterval(200);
    connect(m_saveGeometryTimer, &QTimer::timeout, this, &MainWindow::saveWindowGeometry);
}

MainWindow::~MainWindow()
{
    delete settings;
    delete ui;
}

void MainWindow::setupConnections()
{
    //connect(qApp, SIGNAL(aboutToQuit()), this, SLOT(saveSettings()));
    connect(m_netForm->graphWidget(), &GraphWidget::hideRequested, this, &MainWindow::hideForm);
    connect(m_cpuForm->graphWidget(), &GraphWidget::hideRequested, this, &MainWindow::hideForm);
    connect(m_memForm->graphWidget(), &GraphWidget::hideRequested, this, &MainWindow::hideForm);
    connect(ui->netGraph, &GraphWidget::settingsRequested, this, &MainWindow::settingsRequested);
    connect(ui->netGraph, &GraphWidget::aboutRequested, this, &MainWindow::aboutDialogRequested);
    connect(ui->netGraph, &GraphWidget::hideRequested, this, &MainWindow::hide);
    connect(ui->netGraph, &GraphWidget::pauseStateChanged, this, &MainWindow::on_pauseChanged);
    connect(ui->cpuGraph, &GraphWidget::settingsRequested, this, &MainWindow::settingsRequested);
    connect(ui->cpuGraph, &GraphWidget::aboutRequested, this, &MainWindow::aboutDialogRequested);
    connect(ui->cpuGraph, &GraphWidget::hideRequested, this, &MainWindow::hide);
    connect(ui->cpuGraph, &GraphWidget::pauseStateChanged, this, &MainWindow::on_pauseChanged);
    connect(ui->memGraph, &GraphWidget::settingsRequested, this, &MainWindow::settingsRequested);
    connect(ui->memGraph, &GraphWidget::aboutRequested, this, &MainWindow::aboutDialogRequested);
    connect(ui->memGraph, &GraphWidget::hideRequested, this, &MainWindow::hide);
    connect(ui->memGraph, &GraphWidget::pauseStateChanged, this, &MainWindow::on_pauseChanged);
    connect(ui->netGraph, &GraphWidget::pauseRequested, this, &MainWindow::pauseRequested);
    connect(ui->cpuGraph, &GraphWidget::pauseRequested, this, &MainWindow::pauseRequested);
    connect(ui->memGraph, &GraphWidget::pauseRequested, this, &MainWindow::pauseRequested);
    connect(m_netForm, &GraphForm::pauseStateChanged, this, &MainWindow::pauseRequested);
    connect(m_cpuForm, &GraphForm::pauseStateChanged, this, &MainWindow::pauseRequested);
    connect(m_memForm, &GraphForm::pauseStateChanged, this, &MainWindow::pauseRequested);
    connect(m_netForm, &GraphForm::settingsRequested, this, &MainWindow::settingsRequested);
    connect(m_cpuForm, &GraphForm::settingsRequested, this, &MainWindow::settingsRequested);
    connect(m_memForm, &GraphForm::settingsRequested, this, &MainWindow::settingsRequested);
    connect(m_netForm, &GraphForm::aboutRequested, this, &MainWindow::aboutDialogRequested);
    connect(m_cpuForm, &GraphForm::aboutRequested, this, &MainWindow::aboutDialogRequested);
    connect(m_memForm, &GraphForm::aboutRequested, this, &MainWindow::aboutDialogRequested);
    connect(m_netForm->graphWidget(), &GraphWidget::sampleHistoryResizeProposed, this, &MainWindow::resizeSampleHistory);
    connect(ui->netGraph, &GraphWidget::sampleHistoryResizeProposed, this, &MainWindow::resizeSampleHistory);
    connect(m_cpuForm->graphWidget(), &GraphWidget::sampleHistoryResizeProposed, this, &MainWindow::resizeSampleHistory);
    connect(ui->cpuGraph, &GraphWidget::sampleHistoryResizeProposed, this, &MainWindow::resizeSampleHistory);
    connect(m_memForm->graphWidget(), &GraphWidget::sampleHistoryResizeProposed, this, &MainWindow::resizeSampleHistory);
    connect(ui->memGraph, &GraphWidget::sampleHistoryResizeProposed, this, &MainWindow::resizeSampleHistory);
}

void MainWindow::resizeSampleHistory(SampleHistory *sampleHistory, int iSize)
{
    //qDebug() << sampleHistory->historyName() << iSize;
    if (sampleHistory == nullptr)
    {
        return;
    }
    GraphWidget *mainGraph = nullptr;
    GraphWidget *formGraph = nullptr;
    QWidget *formWindow = nullptr;
    if (sampleHistory == m_networkHistory)
    {
        mainGraph = ui->netGraph;
        formWindow = m_netForm;
        formGraph = (m_netForm != nullptr) ? m_netForm->graphWidget() : nullptr;
    }
    else if (sampleHistory == m_cpuHistory)
    {
        mainGraph = ui->cpuGraph;
        formWindow = m_cpuForm;
        formGraph = (m_cpuForm != nullptr) ? m_cpuForm->graphWidget() : nullptr;
    }
    else if (sampleHistory == m_memoryHistory)
    {
        mainGraph = ui->memGraph;
        formWindow = m_memForm;
        formGraph = (m_memForm != nullptr) ? m_memForm->graphWidget() : nullptr;
    }
    else
    {
        return;
    }
    int maxWidth = 0;
    if (mainGraph != nullptr)
    {
        maxWidth = qMax(maxWidth, mainGraph->graphWidth());
    }
    if (formGraph != nullptr && (formWindow == nullptr || formWindow->isVisible()))
    {
        maxWidth = qMax(maxWidth, formGraph->graphWidth());
    }
    if (maxWidth > 0)
    {
        sampleHistory->setMaxSamples(maxWidth);
    }
    /*
        QString sampleHistoryName = sampleHistory->historyName();
        if (sampleHistoryName == "Net")
        {
            int iMaxGraphWidth = qMax(m_netForm->graphWidget()->graphWidth(), ui->netGraph->graphWidth());
            m_networkHistory->setMaxSamples(iMaxGraphWidth);
        }
        else if (sampleHistoryName == "CPU")
        {
            int iMaxGraphWidth = qMax(m_cpuForm->graphWidget()->graphWidth(), ui->cpuGraph->graphWidth());
            m_cpuHistory->setMaxSamples(iMaxGraphWidth);
        }
        else if (sampleHistoryName == "Mem")
        {
            int iMaxGraphWidth = qMax(m_memForm->graphWidget()->graphWidth(), ui->memGraph->graphWidth());
            m_memoryHistory->setMaxSamples(iMaxGraphWidth);
        }
    */
}

void MainWindow::hideForm(QWidget *form)
{
    form->hide();
}

void MainWindow::saveSettings()
{
    qDebug() << __PRETTY_FUNCTION__;
    settings->setValue(kGraphSplitter, ui->graphSplitter->saveState());
}

bool MainWindow::isAnyGraphEnabled() const
{
    return m_MonitorNet || m_MonitorCPU || m_MonitorMemory;
}

void MainWindow::createTrayActions()
{
    m_actToggleNetWindow = new QAction(tr("Hide/Show Net"), this);
    m_actToggleCPUWindow = new QAction(tr("Hide/Show CPU"), this);
    m_actToggleMemWindow = new QAction(tr("Hide/Show Memory"), this);
    m_actToggleNetWindow->setIcon(QIcon::fromTheme("password-show-on"));
    m_actToggleCPUWindow->setIcon(QIcon::fromTheme("password-show-on"));
    m_actToggleMemWindow->setIcon(QIcon::fromTheme("password-show-on"));
    // m_actToggleNetWindow->setVisible(false);
    // m_actToggleCPUWindow->setVisible(false);
    // m_actToggleMemWindow->setVisible(false);
    m_actToggleWindow = new QAction(tr("Hide/Show"), this);
    m_actToggleWindow->setIcon(QIcon::fromTheme("password-show-on"));
    m_actPause = new QAction(tr("Pause"), this);
    m_actPause->setIcon(QIcon::fromTheme("media-playback-pause"));
    m_actPause->setCheckable(true);
    m_actPause->setChecked(false);
    m_actSettings = new QAction(tr("Settings..."), this);
    m_actSettings->setIcon(QIcon::fromTheme("configure"));
    m_actAbout = new QAction(tr("About..."), this);
    m_actAbout->setIcon(QIcon::fromTheme("QMonitor").pixmap(32, 32));
    m_actQuit = new QAction(tr("Exit"), this);
    m_actQuit->setIcon(QIcon::fromTheme("application-exit"));
    connect(m_actToggleNetWindow, &QAction::triggered, this, &MainWindow::toggleNetWindow);
    connect(m_actToggleCPUWindow, &QAction::triggered, this, &MainWindow::toggleCPUWindow);
    connect(m_actToggleMemWindow, &QAction::triggered, this, &MainWindow::toggleMemWindow);
    connect(m_actToggleWindow, &QAction::triggered, this, &MainWindow::toggleMainWindow);
    connect(m_actPause, &QAction::triggered, this, &MainWindow::pauseRequested);
    connect(m_actSettings, &QAction::triggered, this, &MainWindow::settingsRequested);
    connect(m_actAbout, &QAction::triggered, this, &MainWindow::aboutDialogRequested);
    connect(m_actQuit, &QAction::triggered, this, &MainWindow::quitApplication);
}

QMenu *MainWindow::createTrayMenu(QAction *specificToggleAction)
{
    // Each tray icon needs its own QMenu: sharing one menu between several
    // QSystemTrayIcon objects breaks the D-Bus menu export (No id for action).
    // The QActions themselves can safely be shared.
    QMenu *menu = new QMenu(this);
    if (specificToggleAction)
    {
        menu->addAction(specificToggleAction);
    }
    menu->addAction(m_actToggleWindow);
    menu->addAction(m_actPause);
    menu->addSeparator();
    menu->addAction(m_actSettings);
    menu->addAction(m_actAbout);
    menu->addSeparator();
    menu->addAction(m_actQuit);
    return menu;
}

void MainWindow::createTrayIcons()
{
    createTrayActions();
    m_trayIconNet = new QSystemTrayIcon(this);
    m_trayIconCPU = new QSystemTrayIcon(this);
    m_trayIconRAM = new QSystemTrayIcon(this);
    m_trayIconNet->setIcon(windowIcon());
    m_trayIconCPU->setIcon(windowIcon());
    m_trayIconRAM->setIcon(windowIcon());
    connect(m_trayIconNet, &QSystemTrayIcon::activated, this, &MainWindow::trayIconNetActivated);
    connect(m_trayIconCPU, &QSystemTrayIcon::activated, this, &MainWindow::trayIconCPUActivated);
    connect(m_trayIconRAM, &QSystemTrayIcon::activated, this, &MainWindow::trayIconMemActivated);
    m_trayIconNet->setContextMenu(createTrayMenu(m_actToggleNetWindow));
    m_trayIconCPU->setContextMenu(createTrayMenu(m_actToggleCPUWindow));
    m_trayIconRAM->setContextMenu(createTrayMenu(m_actToggleMemWindow));
    if (m_MonitorNet) m_trayIconNet->show();
    if (m_MonitorCPU) m_trayIconCPU->show();
    if (m_MonitorMemory) m_trayIconRAM->show();
    if (!isAnyGraphEnabled())
    {
        QMessageBox messageBox(this);
        messageBox.setIcon(QMessageBox::Warning);
        messageBox.setWindowTitle(tr("No graph enabled"));
        messageBox.setText(tr("At least one graph must be enabled."));
        messageBox.setInformativeText(tr("Select Network, CPU or Memory to continue."));
        messageBox.setStandardButtons(QMessageBox::Ok);
        messageBox.exec();
        settingsRequested();
    }
}

void MainWindow::setNetworkInterface(const QString &interfaceName)
{
    // Single place where the interface name changes: keep the search key in sync
    m_iface = interfaceName;
    m_netInterfaceKey = interfaceName.toLatin1() + ':';
}

void MainWindow::trayIconNetActivated(QSystemTrayIcon::ActivationReason reason)
{
    qDebug() << __PRETTY_FUNCTION__;
    if (reason == QSystemTrayIcon::Trigger) toggleNetWindow();
}

void MainWindow::trayIconCPUActivated(QSystemTrayIcon::ActivationReason reason)
{
    qDebug() << __PRETTY_FUNCTION__;
    if (reason == QSystemTrayIcon::Trigger) toggleCPUWindow();
}

void MainWindow::trayIconMemActivated(QSystemTrayIcon::ActivationReason reason)
{
    qDebug() << __PRETTY_FUNCTION__;
    if (reason == QSystemTrayIcon::Trigger) toggleMemWindow();
}

void MainWindow::toggleMainWindow()
{
    qDebug() << __PRETTY_FUNCTION__;
    if (isVisible())
    {
        hide();
        settings->setValue("MainWinVisible", false);
    }
    else
    {
        show();
        raise();
        activateWindow();
        settings->setValue("MainWinVisible", true);
    }
}

void MainWindow::toggleCPUWindow()
{
    qDebug() << __PRETTY_FUNCTION__;
    const bool bTitle = settings->value("WindowHideTitlebar", false).toBool();
    const bool bAlwaysOnTop = settings->value("WindowAlwaysOnTop", false).toBool();
    const bool bHideInTaskbar = settings->value("WindowHideInTaskbar", false).toBool();
    if (m_cpuForm->isVisible())
    {
        m_cpuForm->hide();
        settings->setValue("WinVisibleCPU", false);
    }
    else
    {
        m_cpuForm->setWindowFrameless(bTitle);
        m_cpuForm->setWindowAlwaysOnTop(bAlwaysOnTop);
        m_cpuForm->setWindowShowInTaskbar(!bHideInTaskbar);
        m_cpuForm->show();
        m_cpuForm->raise();
        m_cpuForm->activateWindow();
        settings->setValue("WinVisibleCPU", true);
    }
}

void MainWindow::toggleNetWindow()
{
    qDebug() << __PRETTY_FUNCTION__;
    const bool bTitle = settings->value("WindowHideTitlebar", false).toBool();
    const bool bAlwaysOnTop = settings->value("WindowAlwaysOnTop", false).toBool();
    const bool bHideInTaskbar = settings->value("WindowHideInTaskbar", false).toBool();
    if (m_netForm->isVisible())
    {
        m_netForm->hide();
        settings->setValue("WinVisibleNetwork", false);
    }
    else
    {
        m_netForm->setWindowFrameless(bTitle);
        m_netForm->setWindowAlwaysOnTop(bAlwaysOnTop);
        m_netForm->setWindowShowInTaskbar(!bHideInTaskbar);
        m_netForm->show();
        m_netForm->raise();
        m_netForm->activateWindow();
        settings->setValue("WinVisibleNetwork", true);
    }
}

void MainWindow::toggleMemWindow()
{
    qDebug() << __PRETTY_FUNCTION__;
    const bool bTitle = settings->value("WindowHideTitlebar", false).toBool();
    const bool bAlwaysOnTop = settings->value("WindowAlwaysOnTop", false).toBool();
    const bool bHideInTaskbar = settings->value("WindowHideInTaskbar", false).toBool();
    if (m_memForm->isVisible())
    {
        m_memForm->hide();
        settings->setValue("WinVisibleMemory", false);
    }
    else
    {
        m_memForm->setWindowFrameless(bTitle);
        m_memForm->setWindowAlwaysOnTop(bAlwaysOnTop);
        m_memForm->setWindowShowInTaskbar(!bHideInTaskbar);
        m_memForm->show();
        m_memForm->raise();
        m_memForm->activateWindow();
        settings->setValue("WinVisibleMemory", true);
    }
}

void MainWindow::quitApplication()
{
    m_isQuitting = true;
    this->close();
    m_netForm->close();
    m_cpuForm->close();
    m_memForm->close();
    qApp->quit();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_saveGeometryTimer) m_saveGeometryTimer->stop();
    if (m_isQuitting)
    {
        if (isVisible()) saveWindowGeometry();
        event->accept();
        return;
    }
    // if (m_trayIcon)
    // m_trayIcon->hide();
    // QMainWindow::closeEvent(event);
    // event->accept();
    hide();
    if (m_saveGeometryTimer)
    {
        m_saveGeometryTimer->start();
    }
    event->ignore();
}

void MainWindow::moveEvent(QMoveEvent *event)
{
    qDebug() << __PRETTY_FUNCTION__ << event->pos();
    QMainWindow::moveEvent(event);
    if (m_saveGeometryTimer)
    {
        m_saveGeometryTimer->start();
    }
    // 2. Chiama la funzione di salvataggio
    // saveSettings();
    // (Opzionale) Puoi usare event->pos() per vedere la nuova posizione, ma
    // QWidget::pos() è più diretto dopo la chiamata alla base.
    // qDebug() << "Window moved to: " << pos();
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    qDebug() << __PRETTY_FUNCTION__ << event->size();
    if (windowFlags() & Qt::FramelessWindowHint)
    {
        int iRoundCornersSize = settings->value(kRoundCornersSize, 12).toInt();
        QPainterPath path;
        path.addRoundedRect(rect(), iRoundCornersSize, iRoundCornersSize);
        setMask(path.toFillPolygon().toPolygon());
    }
    else
    {
        clearMask();
    }
    if (m_saveGeometryTimer)
    {
        m_saveGeometryTimer->start();
    }
}

void MainWindow::saveWindowGeometry()
{
    if (m_hasBeenShown)
    {
        if (isVisible())
        {
            qDebug() << __PRETTY_FUNCTION__ << "-> SAVING";
            settings->setValue(kGeometry, saveGeometry());
            settings->setValue(kWindowState, saveState());
            qDebug() << __PRETTY_FUNCTION__ << kGeometry;
            qDebug() << this->pos();
        }
        settings->setValue("MainWinVisible", isVisible());
        qDebug() << __PRETTY_FUNCTION__ << "MainWinVisible" << isVisible();
        settings->setValue(kGraphSplitter, ui->graphSplitter->saveState());
        qDebug() << __PRETTY_FUNCTION__ << "graphSplitter->saveState()" << isVisible();
        settings->sync();
    }
}

void MainWindow::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        m_dragPosition = event->position().toPoint();
        m_dragStartPosition = event->globalPosition().toPoint();
        m_isDragging = false;
        event->accept();
    }
    QMainWindow::mousePressEvent(event);
}

void MainWindow::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() & Qt::LeftButton)
    {
        if (!m_isDragging)
        {
            // Check if movement exceeds 4 pixels threshold
            QPoint currentGlobal = event->globalPosition().toPoint();
            if ((currentGlobal - m_dragStartPosition).manhattanLength() > 4)
            {
                m_isDragging = true;
            }
        }
        if (m_isDragging)
        {
            move(event->globalPosition().toPoint() - m_dragPosition);
            event->accept();
        }
    }
    QMainWindow::mouseMoveEvent(event);
}

void MainWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
    {
        m_isDragging = false;
        event->accept();
    }
    QMainWindow::mouseReleaseEvent(event);
}

void MainWindow::showEvent(QShowEvent *event)
{
    qDebug() << __PRETTY_FUNCTION__;
    QMainWindow::showEvent(event);
    // Delay the EWMH state enforcement slightly to ensure Openbox has fully mapped the window
    if (!m_hasBeenShown)
    {
        m_hasBeenShown = true;
        // Ripristina la geometria della finestra
        restoreGeometry(settings->value(kGeometry).toByteArray());
        // Ripristina lo stato di barre degli strumenti e pannelli agganciati
        restoreState(settings->value(kWindowState).toByteArray());
    }
    QTimer::singleShot(200, this, [this]()
    { updateX11SkipTaskbar(); });
}

void MainWindow::updateX11SkipTaskbar()
{
    if (!isVisible())
        return;
    createWinId();
    if (QWindow *nativeWin = windowHandle())
    {
        Display *display = XOpenDisplay(nullptr);
        if (display)
        {
            Atom atomState = XInternAtom(display, "_NET_WM_STATE", False);
            Atom atomSkip = XInternAtom(display, "_NET_WM_STATE_SKIP_TASKBAR", False);
            if (atomState != None && atomSkip != None)
            {
                // Determine target state based on window flags (Qt::Tool means hidden from taskbar)
                bool showInTaskbar = !windowFlags().testFlag(Qt::Tool);
                XEvent xev;
                std::memset(&xev, 0, sizeof(xev));
                xev.type = ClientMessage;
                xev.xclient.window = nativeWin->winId();
                xev.xclient.message_type = atomState;
                xev.xclient.format = 32;
                // action: 1 = add property (hide from taskbar), 0 = remove property (show in taskbar)
                xev.xclient.data.l[0] = showInTaskbar ? 0 : 1;
                xev.xclient.data.l[1] = atomSkip;
                xev.xclient.data.l[2] = 0;
                xev.xclient.data.l[3] = 0;
                xev.xclient.data.l[4] = 0;
                XSendEvent(display, DefaultRootWindow(display), False,
                    SubstructureRedirectMask | SubstructureNotifyMask, &xev);
                XFlush(display);
            }
            XCloseDisplay(display);
        }
    }
    int iWindowOpacity = settings->value("WindowOpacity", 100).toInt();
    setWindowOpacityPercent(100);
    setWindowOpacityPercent(iWindowOpacity);
}

void MainWindow::readSettings()
{
    qDebug() << __PRETTY_FUNCTION__;
    ui->graphSplitter->restoreState(settings->value(kGraphSplitter).toByteArray());
    m_bShowAvgMax = settings->value("ShowAvgMaxNet", true).toBool();
    ui->labelAvg->setVisible(m_bShowAvgMax);
    ui->labelMax->setVisible(m_bShowAvgMax);
    ui->labelAvg_2->setVisible(m_bShowAvgMax);
    ui->labelMax_2->setVisible(m_bShowAvgMax);
    ui->labelAvg_3->setVisible(m_bShowAvgMax);
    ui->labelMax_3->setVisible(m_bShowAvgMax);
    bool bIsVisible = settings->value("MainWinVisible", true).toBool();
    if (!bIsVisible)
    {
        QTimer::singleShot(500, this, &MainWindow::hide);
    }
    bool bTitle = settings->value("WindowHideTitlebar", false).toBool();
    setWindowFrameless(bTitle);
    int iWindowOpacity = settings->value("WindowOpacity", 100).toInt();
    setWindowOpacityPercent(iWindowOpacity);
    bool alwaysOnTop = settings->value("WindowAlwaysOnTop", false).toBool();
    setWindowAlwaysOnTop(alwaysOnTop);
    bool bHideInTaskbar = settings->value("WindowHideInTaskbar", false).toBool();
    setWindowShowInTaskbar(!bHideInTaskbar);
    QString savedDevice = settings->value("NetworkDevice", "wlp2s0").toString();
    m_iface = savedDevice;
    setNetworkInterface(m_iface);
    setGraphsSettings();
    // Ripristina la geometria della finestra
    //restoreGeometry(settings->value(kGeometry).toByteArray());
    // Ripristina lo stato di barre degli strumenti e pannelli agganciati
    //restoreState(settings->value(kWindowState).toByteArray());
}

bool MainWindow::isWindowAlwaysOnTop() const
{
    return windowFlags().testFlag(Qt::WindowStaysOnTopHint);
}

void MainWindow::setWindowAlwaysOnTop(bool enabled)
{
    const bool bWindowBypassWM = settings->value("WindowBypassWM", false).toBool();
    const bool wasVisible = isVisible();
    Qt::WindowFlags flags = windowFlags();
    if (enabled)
    {
        flags |= Qt::WindowStaysOnTopHint;
        if (bWindowBypassWM)
        {
            flags |= Qt::BypassWindowManagerHint;
        }
        else
        {
            flags &= ~Qt::BypassWindowManagerHint;
        }
    }
    else
    {
        flags &= ~Qt::WindowStaysOnTopHint;
        flags &= ~Qt::BypassWindowManagerHint;
    }
    setWindowFlags(flags);
    // Necessario dopo setWindowFlags()
    if (wasVisible)
    {
        show();
        raise();
        // activateWindow();
    }
}
/*
void MainWindow::setWindowAlwaysOnTop(bool enabled)
{
const bool wasVisible = isVisible();
Qt::WindowFlags flags = windowFlags();
if (enabled)
{
flags |= Qt::WindowStaysOnTopHint;
// flags |= Qt::BypassWindowManagerHint;
}
else
{
flags &= ~Qt::WindowStaysOnTopHint;
// flags &= ~Qt::BypassWindowManagerHint;
}
setWindowFlags(flags);
if (wasVisible)
{
show();
raise();
}
// Enforce EWMH _NET_WM_STATE_ABOVE on X11 / Openbox to stay above full-screen windows
if (isVisible())
{
createWinId();
if (QWindow *nativeWin = windowHandle())
{
Display *display = XOpenDisplay(nullptr);
if (display)
{
Atom atomState = XInternAtom(display, "_NET_WM_STATE", False);
Atom atomAbove = XInternAtom(display, "_NET_WM_STATE_ABOVE", False);
if (atomState != None && atomAbove != None)
{
XEvent xev;
std::memset(&xev, 0, sizeof(xev));
xev.type = ClientMessage;
xev.xclient.window = nativeWin->winId();
xev.xclient.message_type = atomState;
xev.xclient.format = 32;
// action: 1 = add property (always on top), 0 = remove property (normal)
xev.xclient.data.l[0] = enabled ? 1 : 0;
xev.xclient.data.l[1] = atomAbove;
xev.xclient.data.l[2] = 0;
xev.xclient.data.l[3] = 0;
xev.xclient.data.l[4] = 0;
XSendEvent(display, DefaultRootWindow(display), False,
SubstructureRedirectMask | SubstructureNotifyMask, &xev);
XFlush(display);
}
XCloseDisplay(display);
}
}
}
}
*/
void MainWindow::setWindowOpacityPercent(int percent)
{
    if (percent < 10) percent = 10;
    const int clamped = qBound(0, percent, 100);
    setWindowOpacity(clamped / 100.0);
}

void MainWindow::setWindowFrameless(bool frameless)
{
    const bool bVisible = isVisible();
    Qt::WindowFlags flags = windowFlags();
    setAttribute(Qt::WA_TranslucentBackground, false);
    // Colore di sfondo del tema reso opaco al 100% (evita la doppia trasparenza)
    //QColor bgColor = palette().color(QPalette::Window);
    // QColor bgColor = QColor("black");
    // bgColor.setAlpha(255);
    // const QString bgHex = bgColor.name(QColor::HexRgb);
    if (frameless)
    {
        flags |= Qt::FramelessWindowHint;
    }
    else
    {
        flags &= ~Qt::FramelessWindowHint;
        // Facoltativo: ripristina una title bar standard
        // flags |= Qt::WindowTitleHint |
        // Qt::WindowSystemMenuHint |
        // Qt::WindowMinMaxButtonsHint |
        // Qt::WindowCloseButtonHint;
    }
    setStyleSheet("QMainWindow { border: 0px; background: palette(window); }");
    setWindowFlags(flags);
    // Applica o rimuove subito la maschera arrotondata
    if (frameless)
    {
        int iRoundCornersSize = settings->value(kRoundCornersSize, 12).toInt();
        QPainterPath path;
        path.addRoundedRect(rect(), iRoundCornersSize, iRoundCornersSize);
        setMask(path.toFillPolygon().toPolygon());
    }
    else
    {
        clearMask();
    }
    if (bVisible)
    {
        show();
        raise();
    }
}

void MainWindow::setWindowShowInTaskbar(bool showInTaskbar)
{
    const bool wasVisible = isVisible();
    Qt::WindowFlags flags = windowFlags();
    // Clear only window type bits
    flags &= ~Qt::WindowType_Mask;
    if (showInTaskbar)
    {
        flags |= Qt::Window;
    }
    else
    {
        flags |= Qt::Tool;
    }
    setWindowFlags(flags);
    if (wasVisible)
    {
        show();
        raise();
    }
    updateX11SkipTaskbar();
}
// void MainWindow::setWindowShowInTaskbar(bool showInTaskbar)
// {
// const bool wasVisible = isVisible();
// Qt::WindowFlags flags = windowFlags();
//     // Rimuove il tipo corrente, senza cancellare gli hint
// flags &= ~Qt::WindowType_Mask;
// if (showInTaskbar)
// flags |= Qt::Window;
// else
// flags |= Qt::Tool;
// setWindowFlags(flags);
// if (wasVisible)
// {
// show();
// raise();
// }
// }

void MainWindow::sampleCpu()
{
    bool graphIsPaused = ui->netGraph->paused();
    if (graphIsPaused || !m_MonitorCPU) return;
    QVector<qint64> values;
    values << m_cpuReader.readLoadPercent();
    m_cpuHistory->addSample(values); // scale is fixed at 100
    // qDebug() << __PRETTY_FUNCTION__ << values;
    m_trayIconCPU->setIcon(ui->netGraph->renderTrayPixmap(*m_cpuHistory, colors_cpu, 100, m_trayIconsSize));
    QString sText = QString("CPU load: %1%").arg(m_cpuHistory->latestValue(0));
    m_trayIconCPU->setToolTip(sText);
    m_cpuForm->setCurrentText(sText);
    ui->labelCurrent_2->setText(sText);
    // m_cpuForm->setTooltipText(sText);
    m_cpuForm->update();
    ui->cpuGraph->update();
}

void MainWindow::sampleMemory()
{
    bool graphIsPaused = ui->netGraph->paused();
    if (graphIsPaused || !m_MonitorMemory) return;
    MemorySnapshot snapshot = MemoryReader::read(false);
    // Scale is stored as a member, read by the widget and by the tray renderer
    m_memoryScaleBytes = snapshot.maxTotalBytes;
    m_memForm->setMaxVal(m_memoryScaleBytes);
    ui->memGraph->setMaxVal(m_memoryScaleBytes);
    QVector<qint64> values;
    // values << snapshot.ramUsedBytes << snapshot.swapUsedBytes << snapshot.zramUsedBytes;
    values << snapshot.ramUsedBytes << snapshot.zramUsedBytes << snapshot.swapUsedBytes;
    m_memoryHistory->addSample(values); // emits historyChanged() after the scale is updated
    m_trayIconRAM->setIcon(ui->netGraph->renderTrayPixmap(*m_memoryHistory, colors_ram, m_memoryScaleBytes, m_trayIconsSize));
    /*
    QString sMemory = QString("RAM used: %1\n").arg(formatBytesToMB(m_memoryHistory->latestValue(0)));
    sMemory.append(QString("Swap used: %1\n").arg(formatBytesToMB(m_memoryHistory->latestValue(2))));
    sMemory.append(QString("ZRam used: %1").arg(formatBytesToMB(m_memoryHistory->latestValue(1))));
    */
    QString sMemory = QString("RAM used: %1\nSwap used: %2\nZRam used: %3")
        .arg(
            formatBytesToMB(m_memoryHistory->latestValue(0)),
            formatBytesToMB(m_memoryHistory->latestValue(2)),
            formatBytesToMB(m_memoryHistory->latestValue(1)));
    m_trayIconRAM->setToolTip(sMemory);
    m_memForm->setCurrentText(sMemory);
    ui->labelCurrent_3->setText(sMemory);
    // m_memForm->setTooltipText(sMemory);
    m_memForm->update();
    ui->memGraph->update();
}

void MainWindow::readColors()
{
    colors_net.clear();
    colors_cpu.clear();
    colors_ram.clear();
    QColor defaultColor = QColor(255, 0, 0, 255);
    defaultColor = QColor(settings->value("pushButtonCPU", defaultColor.name()).toString());
    int iAlplha = settings->value("CPUOpacity", 100).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    colors_cpu.append(defaultColor);
    defaultColor = QColor(0, 170, 255, 255);
    defaultColor = QColor(settings->value("pushButtonColorRAM", defaultColor.name()).toString());
    iAlplha = settings->value("RAMOpacity", 100).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    colors_ram.append(defaultColor);
    defaultColor = QColor(170, 170, 0, 255);
    defaultColor = QColor(settings->value("pushButtonColorZram", defaultColor.name()).toString());
    iAlplha = settings->value("ZRamOpacity", 100).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    colors_ram.append(defaultColor);
    defaultColor = QColor(255, 80, 255, 255);
    defaultColor = QColor(settings->value("pushButtonColorSwap", defaultColor.name()).toString());
    iAlplha = settings->value("SwapOpacity", 100).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    colors_ram.append(defaultColor);
    defaultColor = QColor(0, 192, 0, 255);
    defaultColor = QColor(settings->value("pushButtonColorDownload", defaultColor.name()).toString());
    iAlplha = settings->value("DownloadOpacity", 100).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    colors_net.append(defaultColor);
    defaultColor = QColor(255, 85, 0, 255);
    defaultColor = QColor(settings->value("pushButtonColorUpload", defaultColor.name()).toString());
    iAlplha = settings->value("UploadOpacity", 100).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    colors_net.append(defaultColor);
    ui->netGraph->setColors(colors_net);
    ui->cpuGraph->setColors(colors_cpu);
    ui->memGraph->setColors(colors_ram);
    m_netForm->setColors(colors_net);
    m_cpuForm->setColors(colors_cpu);
    m_memForm->setColors(colors_ram);
    // set border and grid colors
    defaultColor = QColor(48, 48, 48, 255);
    defaultColor = QColor(settings->value("pushButtonColorBorder", defaultColor.name()).toString());
    iAlplha = settings->value("BorderOpacity", 75).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    ui->netGraph->setBorderColor(defaultColor);
    ui->cpuGraph->setBorderColor(defaultColor);
    ui->memGraph->setBorderColor(defaultColor);
    m_cpuForm->setBorderColor(defaultColor);
    m_netForm->setBorderColor(defaultColor);
    m_memForm->setBorderColor(defaultColor);
    defaultColor = QColor(48, 48, 48, 255);
    defaultColor = QColor(settings->value("pushButtonColorGridLines", defaultColor.name()).toString());
    iAlplha = settings->value("GridLinesOpacity", 75).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    ui->netGraph->setGridLinesColor(defaultColor);
    ui->cpuGraph->setGridLinesColor(defaultColor);
    ui->memGraph->setGridLinesColor(defaultColor);
    m_cpuForm->setGridLinesColor(defaultColor);
    m_netForm->setGridLinesColor(defaultColor);
    m_memForm->setGridLinesColor(defaultColor);
    defaultColor = QColor(160, 160, 160, 255);
    defaultColor = QColor(settings->value("pushButtonColorLabel", defaultColor.name()).toString());
    iAlplha = settings->value("LabelOpacity", 100).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    ui->netGraph->setLabelColor(defaultColor);
    ui->cpuGraph->setLabelColor(defaultColor);
    ui->memGraph->setLabelColor(defaultColor);
    m_cpuForm->setLabelColor(defaultColor);
    m_netForm->setLabelColor(defaultColor);
    m_memForm->setLabelColor(defaultColor);
    // grid style
    const int rawValue = settings->value("GridLinesStyle", static_cast<int>(Qt::DotLine)).toInt();
    Qt::PenStyle style = Qt::DotLine;
    if (rawValue >= static_cast<int>(Qt::SolidLine) && rawValue <= static_cast<int>(Qt::DashDotDotLine)) style = static_cast<Qt::PenStyle>(rawValue);
    //const auto style = static_cast<Qt::PenStyle>(rawValue);
    ui->netGraph->setGridLinesStyle(style);
    ui->cpuGraph->setGridLinesStyle(style);
    ui->memGraph->setGridLinesStyle(style);
    m_cpuForm->setGridLinesStyle(style);
    m_netForm->setGridLinesStyle(style);
    m_memForm->setGridLinesStyle(style);
}

void MainWindow::updateStats()
{
    bool graphIsPaused = ui->netGraph->paused();
    if (graphIsPaused || !m_MonitorNet) return;
    qint64 rx = 0, tx = 0;
    if (readNetDev(m_iface, rx, tx))
    {
        qint64 currentTime = QDateTime::currentMSecsSinceEpoch();
        if (m_lastRx > 0 && m_lastTime > 0)
        {
            qint64 elapsedMs = currentTime - m_lastTime;
            // Ignoriamo chiamate duplicate troppo ravvicinate (< 400ms)
            if (elapsedMs < 400) return;
            double seconds = elapsedMs / 1000.0;
            qint64 rxDiff = rx - m_lastRx;
            qint64 txDiff = tx - m_lastTx;
            qint64 rxSpeed = (rxDiff > 0 && seconds > 0) ? static_cast<qint64>(rxDiff / seconds) : 0;
            qint64 txSpeed = (txDiff > 0 && seconds > 0) ? static_cast<qint64>(txDiff / seconds) : 0;
            m_lastRx = rx;
            m_lastTx = tx;
            m_lastTime = currentTime;
            QString s_rxSpeed = Utils::formatBytes(rxSpeed) + "/s";
            QString s_txSpeed = Utils::formatBytes(txSpeed) + "/s";
            // 1. Aggiornamento della velocità istantanea
            // Inseriamo prima il punto nello storico del widget grafico
            if (ui->netGraph)
            {
                QVector<qint64> values;
                // values << snapshot.ramUsedBytes << snapshot.swapUsedBytes << snapshot.zramUsedBytes;
                values << rxSpeed << txSpeed;
                m_networkHistory->addSample(values); // emits historyChanged() after the scale is updated
                m_netScaleBytes = m_networkHistory->maxValueInLast(m_trayIconsSize, 0);
                m_trayIconNet->setIcon(ui->netGraph->renderTrayPixmap(*m_networkHistory, colors_net, m_netScaleBytes, m_trayIconsSize));
                //ui->netGraph->addData(rxSpeed, txSpeed);
                const qint64 maxValueNet = qMax(m_networkHistory->maxValue(), 1024);
                ui->netGraph->setMaxVal(maxValueNet);
                ui->netGraph->update();
                m_netForm->setMaxVal(maxValueNet);
                m_netForm->update();
                // m_trayIcon->showMessage(QString(""),QString("Down: %1\nUp: %2").arg(formatBytes(rxSpeed)).arg(formatBytes(txSpeed)),QSystemTrayIcon::Information,5000);
                QString sNetTooltip = QString("Down: %1\nUp: %2").arg(s_rxSpeed, s_txSpeed);
                m_trayIconNet->setToolTip(sNetTooltip);
                // m_netForm->setTooltipText(sNetTooltip);
                m_netForm->setCurrentText(sNetTooltip);
                ui->labelCurrent->setText(sNetTooltip);
            }
            if (isVisible())
            {
                /*if (ui->labelCurrent && statusBar()->isVisible())
                {
                    // ui->labelSpeed->setText(QString("DL: %1 | UL: %2")
                    // .arg(formatBytes(rxSpeed))
                    // .arg(formatBytes(txSpeed)));
                    ui->statusbar->showMessage(QString("DL: %1 - UL: %2")
                        .arg(s_rxSpeed, s_txSpeed));
                }*/
                // 2. Aggiornamento della velocità media (prelevata dallo storico del grafico)
                if (m_bShowAvgMax)
                {
                    if (ui->labelAvg)
                    {
                        ui->labelAvg->setText(QString("Avg DL: %1 - UL: %2")
                            .arg(Utils::formatBytes(ui->netGraph->getAvgRx()), Utils::formatBytes(ui->netGraph->getAvgTx())));
                    }
                    // 3. Aggiornamento della velocità massima (picco storico)
                    if (ui->labelMax)
                    {
                        ui->labelMax->setText(QString("Max DL: %1 - UL: %2")
                            .arg(Utils::formatBytes(ui->netGraph->getMaxRx()), Utils::formatBytes(ui->netGraph->getMaxTx())));
                    }
                }
            }
            // m_trayIconNet->setIcon(ui->netGraph->renderTrayIcon(m_trayIconsSize));
        }
        else
        {
            // Prima esecuzione: inizializzazione dei riferimenti
            m_lastRx = rx;
            m_lastTx = tx;
            m_lastTime = currentTime;
            // m_trayIconNet->setIcon(ui->netGraph->renderTrayIcon(m_trayIconsSize));
            m_trayIconNet->setIcon(ui->netGraph->renderTrayPixmap(*m_networkHistory, colors_net, m_netScaleBytes, m_trayIconsSize));
        }
    }
}

bool MainWindow::readNetDev(const QString &targetIface, qint64 &rxBytes, qint64 &txBytes)
{
    QFile file("/proc/net/dev");
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QByteArray content = file.readAll();
    file.close();
    // const QByteArray key = targetIface.toLatin1() + ':';
    int pos = 0;
    // while ((pos = content.indexOf(key, pos)) >= 0)
    while ((pos = content.indexOf(m_netInterfaceKey, pos)) >= 0)
    {
        // Accept the match only at the start of the name:
        // "veth0:" must not match when looking for "eth0:"
        if (pos == 0 || content.at(pos - 1) == ' ' || content.at(pos - 1) == '\n')
            break;
        // pos += key.size();
        pos += m_netInterfaceKey.size();
    }
    if (pos < 0)
        return false;
    // Fields after the colon: 0 = rx bytes, 8 = tx bytes
    // const char *cursor = content.constData() + pos + key.size();   // buffer is null-terminated
    const char *cursor = content.constData() + pos + m_netInterfaceKey.size();
    char *end = nullptr;
    rxBytes = strtoll(cursor, &end, 10);
    if (end == cursor)
        return false;
    cursor = end;
    for (int skipped = 0; skipped < 7; ++skipped) // fields 1..7
    {
        strtoll(cursor, &end, 10);
        if (end == cursor)
            return false;
        cursor = end;
    }
    txBytes = strtoll(cursor, &end, 10);
    return end != cursor;
}

/*
bool MainWindow::readNetDev(const QString &targetIface, qint64 &rxBytes, qint64 &txBytes)
{
QFile file("/proc/net/dev");
if (!file.open(QIODevice::ReadOnly))
return false;

const QByteArray content = file.readAll();
file.close();

// Built once, not for every line
const QByteArray interfacePrefix = targetIface.toLatin1() + ':';

const QList<QByteArray> lines = content.split('\n');
for (int i = 0; i < lines.size(); ++i)
{
// Lines look like " eth0: 1234 5 0 0 0 0 0 0 5678 ..."
// The two header lines never start with an interface name.
const QByteArray line = lines.at(i).trimmed();
if (!line.startsWith(interfacePrefix))
continue;

// Split only what follows the colon: with long interface names the
// first counter can be glued to the colon, so the old index-based
// approach (parts[1], parts[9]) could break.
// Fields after the colon: 0 = rx bytes, 8 = tx bytes
const QList<QByteArray> fields = line.mid(interfacePrefix.size()).simplified().split(' ');
if (fields.size() < 9)
return false;

rxBytes = fields.at(0).toLongLong();
txBytes = fields.at(8).toLongLong();
return true;
}
return false;
}
*/

/*
bool MainWindow::readNetDev(const QString & targetIface, qint64 & rxBytes, qint64 & txBytes)
{
QFile file("/proc/net/dev");
if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return false;
QTextStream in(&file);
in.readLine();
in.readLine();
while (!in.atEnd())
{
QString line = in.readLine().trimmed();
if (line.startsWith(targetIface + ":"))
{
QStringList parts = line.split(QRegularExpression("\\s+"), Qt::SkipEmptyParts);
if (parts.size() >= 10)
{
rxBytes = parts[1].toLongLong();
txBytes = parts[9].toLongLong();
return true;
}
}
}
return false;
}
*/
/*
QString MainWindow::formatBytesNet(qint64 bytes)
{
// if (bytes < 1024) return QString("%1 B/s").arg(bytes);
// if (bytes < 1024 * 1024) return QString("%1 KB/s").arg(bytes / 1024.0, 0, 'f', 1);
// return QString("%1 MB/s").arg(bytes / (BYTES_PER_MB), 0, 'f', 1);
if (bytes < 1024) return QString("%1 B").arg(bytes);
const bool isKb = bytes < BYTES_PER_MB;
const double value = isKb ? bytes / 1024.0 : bytes / BYTES_PER_MB;
const char *unit = isKb ? "KB" : "MB";
if (value < 20.0) return QString("%1 %2").arg(value, 0, 'f', 1).arg(unit);
return QString("%1 %2").arg(qRound(value)).arg(unit);
}
*/

QString MainWindow::formatBytesToMB(qint64 bytes)
{
    return QString("%1 MB").arg(bytes / (BYTES_PER_MB), 0, 'f', 0);
}

void MainWindow::on_pauseChanged()
{
    qDebug() << __PRETTY_FUNCTION__;
    if (ui->netGraph->paused() == false)
        m_actPause->setText("Pause");
    else
        m_actPause->setText("Resume");
}

void MainWindow::pauseRequested()
{
    qDebug() << __PRETTY_FUNCTION__;
    if (ui->netGraph->paused() == false)
        // if (m_timer->isActive())
    {
        // m_timer->stop();
        // ui->btnPause->setText("Resume");
        ui->netGraph->setPaused(true);
        ui->cpuGraph->setPaused(true);
        ui->memGraph->setPaused(true);
        m_cpuForm->setPaused(true);
        m_netForm->setPaused(true);
        m_memForm->setPaused(true);
        m_actPause->setText("Resume");
        m_actPause->setChecked(true);
    }
    else
    {
        // m_timer->start(2000);
        // ui->btnPause->setText("Pause");
        ui->netGraph->setPaused(false);
        ui->cpuGraph->setPaused(false);
        ui->memGraph->setPaused(false);
        m_cpuForm->setPaused(false);
        m_netForm->setPaused(false);
        m_memForm->setPaused(false);
        m_actPause->setText("Pause");
        m_actPause->setChecked(false);
        // Importante: azzeriamo i contatori precedenti alla ripresa,
        // altrimenti il primo delta dopo la pausa calcolerebbe un tempo enorme o un salto sballato.
        m_lastRx = 0;
        m_lastTx = 0;
    }
}

/*
void MainWindow::on_btnReset_clicked()
{
    // Puliamo il grafico
    ui->netGraph->resetGraph();
    ui->cpuGraph->resetGraph();
    ui->memGraph->resetGraph();
    // Azzeriamo anche i contatori di rete per ripartire puliti con il prossimo delta
    m_lastRx = 0;
    m_lastTx = 0;
}
 */

void MainWindow::settingsRequested()
{
    SettingsDialog settingsDialog;
    connect(&settingsDialog, SIGNAL(accepted()), this, SLOT(settingsDialogAccepted()));
    connect(&settingsDialog, SIGNAL(applyClicked()), this, SLOT(settingsDialogAccepted()));
    settingsDialog.exec();
    return;
}

void MainWindow::setGraphsSettings()
{
    ui->netGraph->setMaxGridDivisions(settings->value("MaxGridDivisionsNetwork", 4).toInt());
    ui->cpuGraph->setMaxGridDivisions(settings->value("MaxGridDivisionsCPU", 4).toInt());
    ui->memGraph->setMaxGridDivisions(settings->value("MaxGridDivisionsMemory", 4).toInt());
    m_netForm->setMaxGridDivisions(settings->value("MaxGridDivisionsNetwork", 4).toInt());
    m_cpuForm->setMaxGridDivisions(settings->value("MaxGridDivisionsCPU", 4).toInt());
    m_memForm->setMaxGridDivisions(settings->value("MaxGridDivisionsMemory", 4).toInt());
    m_trayIconsSize = settings->value("TrayIconsSize", 32).toInt();
    m_updateIntervalNet = settings->value("UpdateIntervalNet", 2000).toInt();
    m_updateIntervalCPU = settings->value("UpdateIntervalCPU", 2000).toInt();
    m_updateIntervalRAM = settings->value("UpdateIntervalRAM", 2000).toInt();
    m_timerNet->setInterval(m_updateIntervalNet);
    m_timerCPU->setInterval(m_updateIntervalCPU);
    m_timerRAM->setInterval(m_updateIntervalRAM);
    ui->netGraph->setUpdateInterval(m_updateIntervalNet);
    ui->cpuGraph->setUpdateInterval(m_updateIntervalCPU);
    ui->memGraph->setUpdateInterval(m_updateIntervalRAM);
    m_netForm->graphWidget()->setUpdateInterval(m_updateIntervalNet);
    m_cpuForm->graphWidget()->setUpdateInterval(m_updateIntervalCPU);
    m_memForm->graphWidget()->setUpdateInterval(m_updateIntervalRAM);
    /*
    QColor defaultColor = QColor(0, 192, 0, 255);
    defaultColor = QColor(settings->value("pushButtonColorDownload", defaultColor.name()).toString());
    int iAlplha = settings->value("DownloadOpacity", 100).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    ui->netGraph->setDownloadColor(defaultColor);
    defaultColor = QColor(255, 85, 0, 255);
    defaultColor = QColor(settings->value("pushButtonColorUpload", defaultColor.name()).toString());
    iAlplha = settings->value("UploadOpacity", 100).toInt();
    iAlplha = qRound(iAlplha * 255.0 / 100.0);
    defaultColor.setAlpha(iAlplha);
    ui->netGraph->setUploadColor(defaultColor);
    */
    bool bDrawModeLines = settings->value("DrawModeLinesNet", true).toBool();
    // if (bDrawModeLines) ui->netGraph->setDrawMode(0); else ui->netGraph->setDrawMode(1);
    ui->netGraph->setDrawMode(bDrawModeLines ? GraphWidget::DrawMode::DrawModeLines : GraphWidget::DrawMode::DrawModeBars);
    m_netForm->graphWidget()->setDrawMode(bDrawModeLines ? GraphWidget::DrawMode::DrawModeLines : GraphWidget::DrawMode::DrawModeBars);
    bDrawModeLines = settings->value("DrawModeLinesCPU", true).toBool();
    ui->cpuGraph->setDrawMode(bDrawModeLines ? GraphWidget::DrawMode::DrawModeLines : GraphWidget::DrawMode::DrawModeBars);
    m_cpuForm->graphWidget()->setDrawMode(bDrawModeLines ? GraphWidget::DrawMode::DrawModeLines : GraphWidget::DrawMode::DrawModeBars);
    bDrawModeLines = settings->value("DrawModeLinesMem", true).toBool();
    ui->memGraph->setDrawMode(bDrawModeLines ? GraphWidget::DrawMode::DrawModeLines : GraphWidget::DrawMode::DrawModeBars);
    m_memForm->graphWidget()->setDrawMode(bDrawModeLines ? GraphWidget::DrawMode::DrawModeLines : GraphWidget::DrawMode::DrawModeBars);
    readColors();
}

void MainWindow::settingsDialogAccepted()
{
    qDebug() << __PRETTY_FUNCTION__;
    m_bShowAvgMax = settings->value("ShowAvgMaxNet", true).toBool();
    ui->labelAvg->setVisible(m_bShowAvgMax);
    ui->labelMax->setVisible(m_bShowAvgMax);
    // ui->horizontalLayout->invalidate();
    // ui->horizontalLayout->parentWidget()->adjustSize();
    // ui->horizontalLayout->parentWidget()->setVisible(false);
    // ui->horizontalLayout->parentWidget()->setVisible(true);
    bool bTitle = settings->value("WindowHideTitlebar", false).toBool();
    setWindowFrameless(bTitle);
    m_cpuForm->setWindowFrameless(bTitle);
    m_memForm->setWindowFrameless(bTitle);
    m_netForm->setWindowFrameless(bTitle);
    int iWindowOpacity = settings->value("WindowOpacity", 100).toInt();
    setWindowOpacityPercent(iWindowOpacity);
    m_cpuForm->setWindowOpacity(iWindowOpacity);
    m_memForm->setWindowOpacity(iWindowOpacity);
    m_netForm->setWindowOpacity(iWindowOpacity);
    bool alwaysOnTop = settings->value("WindowAlwaysOnTop", false).toBool();
    setWindowAlwaysOnTop(alwaysOnTop);
    m_cpuForm->setWindowAlwaysOnTop(alwaysOnTop);
    m_memForm->setWindowAlwaysOnTop(alwaysOnTop);
    m_netForm->setWindowAlwaysOnTop(alwaysOnTop);
    bool bHideInTaskbar = settings->value("WindowHideInTaskbar", false).toBool();
    setWindowShowInTaskbar(!bHideInTaskbar);
    m_cpuForm->setWindowShowInTaskbar(!bHideInTaskbar);
    m_memForm->setWindowShowInTaskbar(!bHideInTaskbar);
    m_netForm->setWindowShowInTaskbar(!bHideInTaskbar);
    m_MonitorNet = settings->value("MonitorNet", true).toBool();
    m_MonitorCPU = settings->value("MonitorCPU", true).toBool();
    m_MonitorMemory = settings->value("MonitorMemory", true).toBool();
    if (m_MonitorNet)
        m_trayIconNet->show();
    else
        m_trayIconNet->hide();
    if (m_MonitorCPU)
        m_trayIconCPU->show();
    else
        m_trayIconCPU->hide();
    if (m_MonitorMemory)
        m_trayIconRAM->show();
    else
        m_trayIconRAM->hide();
    if (!isAnyGraphEnabled())
    {
        QMessageBox messageBox(this);
        messageBox.setIcon(QMessageBox::Warning);
        messageBox.setWindowTitle(tr("No graph enabled"));
        messageBox.setText(tr("At least one graph must be enabled."));
        messageBox.setInformativeText(tr("Select Network, CPU or Memory to continue."));
        messageBox.setStandardButtons(QMessageBox::Ok);
        messageBox.exec();
        settingsRequested();
    }
    QString savedDevice = settings->value("NetworkDevice", "wlp2s0").toString();
    m_iface = savedDevice;
    setNetworkInterface(m_iface);
    setGraphsSettings();
}

void MainWindow::aboutDialogRequested()
{
    AboutDialog aboutDlg(this);
    aboutDlg.exec();
}
