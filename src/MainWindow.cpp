#include "MainWindow.h"
#include "Exporter.h"
#include "TimelineWidget.h"

#include <QAudioOutput>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QDialog>
#include <QMenu>
#include <QMenuBar>
#include <QTextBrowser>
#include <QToolButton>
#include <QSplitter>
#include <QStatusBar>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QVideoWidget>

#include <cmath>

static const char *kVideoFilter = "Videos (*.mp4 *.mov *.mkv *.avi *.webm *.m4v *.wmv *.flv *.mts *.ts);;All files (*)";

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(tr("ReelCut"));
    setAcceptDrops(true);
    m_ffmpeg = media::findTool("ffmpeg");
    m_ffprobe = media::findTool("ffprobe");

    m_player = new QMediaPlayer(this);
    m_audio = new QAudioOutput(this);
    m_player->setAudioOutput(m_audio);
    m_exporter = new Exporter(this);

    buildUi();
    buildShortcuts();

    connect(m_player, &QMediaPlayer::positionChanged, this, [this] {
        updatePositionUi();
        // Preview the result: jump over parts that are cut out, play sped-up or slowed parts at
        // their speed.
        Clip *c = current();
        const bool playing = m_player->playbackState() == QMediaPlayer::PlayingState;
        double rate = 1.0;
        if (c && m_skipCut->isChecked() && playing) {
            const double t = posSeconds();
            if (!seg::contains(c->keep, t)) {
                const double next = seg::nextKeptStart(c->keep, t);
                if (next >= 0)
                    seekSeconds(next);
                else
                    m_player->pause();
            } else {
                rate = seg::speedAt(c->keep, t);
            }
        }
        if (std::fabs(m_player->playbackRate() - rate) > 1e-3)
            m_player->setPlaybackRate(rate);
    });
    connect(m_player, &QMediaPlayer::playbackStateChanged, this, [this](QMediaPlayer::PlaybackState s) {
        m_playBtn->setText(s == QMediaPlayer::PlayingState ? tr("Pause") : tr("Play"));
        m_playAction->setText(s == QMediaPlayer::PlayingState ? tr("&Pause") : tr("&Play"));
    });
    connect(m_player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString &msg) {
        statusBar()->showMessage(tr("Playback error: %1").arg(msg));
    });
    connect(m_exporter, &Exporter::progress, this, [this](double f) { m_progress->setValue(int(f * 1000)); });
    connect(m_exporter, &Exporter::jobStarted, this, [this](const QString &l) {
        statusBar()->showMessage(l + QStringLiteral("…"));
        m_progress->setFormat(l + QStringLiteral(" — %p%"));
    });
    connect(m_exporter, &Exporter::logLine, this, &MainWindow::log);
    connect(m_exporter, &Exporter::finished, this, [this](bool ok, const QString &msg) {
        if (m_converting)
            onConvertFinished(ok, msg);
        else
            onExportFinished(ok, msg);
    });

    if (m_ffmpeg.isEmpty() || m_ffprobe.isEmpty()) {
        log(tr("ffmpeg / ffprobe not found. Put them on the PATH or next to reelcut.exe."));
        QMessageBox::warning(this, tr("ffmpeg not found"),
                             tr("This editor uses ffmpeg and ffprobe to read and export videos, but they were not "
                                "found on the PATH or next to the program.\n\nInstall ffmpeg (for example "
                                "\"winget install Gyan.FFmpeg.Essentials\") and start the editor again."));
    } else {
        log(tr("Using %1").arg(m_ffmpeg));
    }
    updatePlanSummary();
    resize(1280, 860);
}

// ---------------------------------------------------------------- UI

void MainWindow::buildUi()
{
    // Left: the clip list, in output order.
    auto *left = new QWidget;
    left->setMinimumWidth(250);
    auto *ll = new QVBoxLayout(left);
    ll->setContentsMargins(6, 6, 0, 6);
    auto *listTitle = new QLabel(tr("<b>Clips</b> (exported top to bottom; drag to reorder)"));
    listTitle->setWordWrap(true);
    m_list = new QListWidget;
    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    m_list->setDefaultDropAction(Qt::MoveAction);
    m_list->setWordWrap(true);
    m_list->setFocusPolicy(Qt::ClickFocus);
    ll->addWidget(listTitle);
    ll->addWidget(m_list, 1);
    m_editWidgets << m_list;
    connect(m_list, &QListWidget::currentRowChanged, this, &MainWindow::loadClip);
    connect(m_list->model(), &QAbstractItemModel::rowsMoved, this, &MainWindow::syncOrderFromList);

    // Right: player, timeline and edit controls.
    auto *right = new QWidget;
    auto *rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 6, 6, 6);
    m_video = new QVideoWidget;
    m_video->setMinimumSize(480, 270);
    m_video->setStyleSheet("background: black;");
    m_player->setVideoOutput(m_video);
    rl->addWidget(m_video, 1);

    m_clipInfo = new QLabel(tr("Add a video with “Add clips…” or drop files here."));
    m_clipInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    rl->addWidget(m_clipInfo);

    m_timeline = new TimelineWidget;
    connect(m_timeline, &TimelineWidget::seekRequested, this, &MainWindow::seekSeconds);
    rl->addWidget(m_timeline);

    auto mkBtn = [this](const QString &text, const QString &tip, auto slot) {
        auto *b = new QPushButton(text);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QPushButton::clicked, this, slot);
        return b;
    };

    auto *transport = new QHBoxLayout;
    transport->addWidget(mkBtn(tr("|◀"), tr("Go to start (Home)"), [this] { seekSeconds(0); }));
    transport->addWidget(mkBtn(tr("◀ 1s"), tr("Back 1 second (Shift+Left)"), [this] { seekSeconds(posSeconds() - 1); }));
    transport->addWidget(mkBtn(tr("◀ frame"), tr("Back one frame (Left)"), [this] { stepFrames(-1); }));
    m_playBtn = mkBtn(tr("Play"), tr("Play / pause (Space)"), [this] { togglePlay(); });
    m_playBtn->setMinimumWidth(80);
    transport->addWidget(m_playBtn);
    transport->addWidget(mkBtn(tr("frame ▶"), tr("Forward one frame (Right)"), [this] { stepFrames(1); }));
    transport->addWidget(mkBtn(tr("1s ▶"), tr("Forward 1 second (Shift+Right)"), [this] { seekSeconds(posSeconds() + 1); }));
    transport->addWidget(mkBtn(tr("▶|"), tr("Go to end (End)"), [this] {
        if (Clip *c = current())
            seekSeconds(c->info.duration);
    }));
    m_posLabel = new QLabel;
    QFont mono("Consolas");
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSize(11);
    m_posLabel->setFont(mono);
    transport->addSpacing(12);
    transport->addWidget(m_posLabel, 1);
    m_skipCut = new QCheckBox(tr("Preview edits"));
    m_skipCut->setToolTip(tr("While playing, skip the parts that are cut out and play sped-up or slowed sections at their speed."));
    m_skipCut->setFocusPolicy(Qt::NoFocus);
    m_skipCut->setChecked(true);
    transport->addWidget(m_skipCut);
    rl->addLayout(transport);

    auto *edit = new QHBoxLayout;
    QList<QPushButton *> editBtns = {
        mkBtn(tr("Set In  [I]"), tr("Mark the start of a section at the current frame"), [this] { setIn(); }),
        mkBtn(tr("Set Out  [O]"), tr("Mark the end of a section; the current frame is included"), [this] { setOut(); }),
        mkBtn(tr("Clear"), tr("Clear In and Out (Esc)"), [this] { clearInOut(); }),
        mkBtn(tr("✂ Cut out In–Out  [X]"), tr("Remove the section between In and Out from this clip"), [this] { applyEdit(true); }),
        mkBtn(tr("Keep only In–Out  [K]"), tr("Remove everything outside In and Out from this clip"), [this] { applyEdit(false); }),
        mkBtn(tr("Snap cuts to keyframes"),
              tr("Move every cut of every clip outward to the nearest keyframe, so the export can be lossless.\n"
                 "Kept parts only get a little longer, never shorter."),
              [this] { snapAll(); }),
        mkBtn(tr("Reset clip"), tr("Keep the whole clip again"), [this] { resetClip(); }),
    };
    m_speedMenu = new QMenu(tr("&Speed"), this);
    buildSpeedMenu();
    auto *speedBtn = new QToolButton;
    speedBtn->setText(tr("Speed of In–Out ▾"));
    speedBtn->setToolTip(tr("Play the section between In and Out faster or slower in the export"));
    speedBtn->setMenu(m_speedMenu);
    speedBtn->setPopupMode(QToolButton::InstantPopup);
    speedBtn->setFocusPolicy(Qt::NoFocus);
    editBtns.insert(5, nullptr); // placeholder: the speed button goes after "Keep only"
    for (QPushButton *b : editBtns) {
        if (!b) {
            edit->addWidget(speedBtn);
            m_editWidgets << speedBtn;
            continue;
        }
        edit->addWidget(b);
        m_editWidgets << b;
    }
    edit->addStretch(1);
    rl->addLayout(edit);
    m_inOutLabel = new QLabel;
    rl->addWidget(m_inOutLabel);

    auto *split = new QSplitter;
    split->addWidget(left);
    split->addWidget(right);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setSizes({300, 980});

    // Bottom: export.
    auto *exportBox = new QGroupBox(tr("Export to MP4"));
    auto *el = new QVBoxLayout(exportBox);
    auto *row1 = new QHBoxLayout;
    m_mode = new QComboBox;
    m_mode->addItem(tr("Lossless when possible (stream copy), otherwise re-encode"));
    m_mode->addItem(tr("Always re-encode (H.264 CRF 18 + AAC; frame-exact)"));
    connect(m_mode, &QComboBox::currentIndexChanged, this, &MainWindow::updatePlanSummary);
    m_outEdit = new QLineEdit;
    m_outEdit->setPlaceholderText(tr("Output file (.mp4)"));
    auto *browse = new QPushButton(tr("Browse…"));
    connect(browse, &QPushButton::clicked, this, &MainWindow::browseOutput);
    m_exportBtn = new QPushButton(tr("Export"));
    m_exportBtn->setDefault(true);
    connect(m_exportBtn, &QPushButton::clicked, this, &MainWindow::startExport);
    m_cancelBtn = new QPushButton(tr("Cancel"));
    m_cancelBtn->setEnabled(false);
    connect(m_cancelBtn, &QPushButton::clicked, m_exporter, &Exporter::cancel);
    row1->addWidget(new QLabel(tr("Mode:")));
    row1->addWidget(m_mode);
    row1->addWidget(new QLabel(tr("Save as:")));
    row1->addWidget(m_outEdit, 1);
    row1->addWidget(browse);
    row1->addWidget(m_exportBtn);
    row1->addWidget(m_cancelBtn);
    m_editWidgets << m_mode << m_outEdit << browse;
    el->addLayout(row1);
    m_planLabel = new QLabel;
    m_planLabel->setWordWrap(true);
    m_planLabel->setTextFormat(Qt::RichText);
    el->addWidget(m_planLabel);
    m_progress = new QProgressBar;
    m_progress->setRange(0, 1000);
    m_progress->setValue(0);
    m_progress->setFormat(tr("Ready"));
    m_progress->setTextVisible(true);
    el->addWidget(m_progress);
    m_log = new QPlainTextEdit;
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    m_log->setFont(mono);
    m_log->setPlaceholderText(tr("ffmpeg log"));
    m_log->setFixedHeight(90);
    el->addWidget(m_log);

    auto *central = new QWidget;
    auto *cl = new QVBoxLayout(central);
    cl->setContentsMargins(0, 0, 0, 0);
    cl->addWidget(split, 1);
    cl->addWidget(exportBox);
    setCentralWidget(central);
    updatePositionUi();
}

void MainWindow::buildShortcuts()
{
    // Every command is a QAction in the menu bar, so its shortcut is shown there and works
    // anywhere in the window. Some are also on the toolbar.
    auto act = [this](QMenu *menu, const QString &text, const QKeySequence &key, auto fn, bool editing = false) {
        QAction *a = menu->addAction(text);
        if (!key.isEmpty())
            a->setShortcut(key);
        connect(a, &QAction::triggered, this, fn);
        if (editing)
            m_editActions << a; // disabled while exporting
        return a;
    };

    QMenu *file = menuBar()->addMenu(tr("&File"));
    QAction *newA = act(file, tr("&New session"), QKeySequence::New, [this] { newSession(); }, true);
    QAction *addA = act(file, tr("&Add clips…"), QKeySequence::Open, [this] { onAddClicked(); }, true);
    file->addSeparator();
    act(file, tr("&Export…"), QKeySequence(Qt::CTRL | Qt::Key_E), [this] { startExport(); });
    act(file, tr("&Convert WebM to MP4…"), QKeySequence(), [this] { convertWebm(); }, true);
    file->addSeparator();
    act(file, tr("E&xit"), QKeySequence(Qt::ALT | Qt::Key_F4), [this] { close(); });

    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    QAction *undoA = act(edit, tr("&Undo"), QKeySequence::Undo, [this] { undo(); }, true);
    edit->addSeparator();
    act(edit, tr("Set &In"), QKeySequence(Qt::Key_I), [this] { setIn(); });
    act(edit, tr("Set &Out"), QKeySequence(Qt::Key_O), [this] { setOut(); });
    act(edit, tr("&Clear In/Out"), QKeySequence(Qt::Key_Escape), [this] { clearInOut(); });
    act(edit, tr("Cu&t out In–Out"), QKeySequence(Qt::Key_X), [this] { applyEdit(true); }, true);
    act(edit, tr("&Keep only In–Out"), QKeySequence(Qt::Key_K), [this] { applyEdit(false); }, true);
    act(edit, tr("&Snap cuts to keyframes"), QKeySequence(), [this] { snapAll(); }, true);
    act(edit, tr("&Reset clip"), QKeySequence(), [this] { resetClip(); }, true);
    edit->addSeparator();
    QAction *remA = act(edit, tr("Re&move clip"), QKeySequence(), [this] { removeCurrent(); }, true);
    QAction *upA = act(edit, tr("Move clip u&p"), QKeySequence(), [this] { moveCurrent(-1); }, true);
    QAction *downA = act(edit, tr("Move clip do&wn"), QKeySequence(), [this] { moveCurrent(1); }, true);

    QMenu *play = menuBar()->addMenu(tr("&Playback"));
    m_playAction = act(play, tr("&Play"), QKeySequence(Qt::Key_Space), [this] { togglePlay(); });
    play->addSeparator();
    act(play, tr("Next &frame"), QKeySequence(Qt::Key_Right), [this] { stepFrames(1); });
    act(play, tr("P&revious frame"), QKeySequence(Qt::Key_Left), [this] { stepFrames(-1); });
    act(play, tr("Forward 1 &second"), QKeySequence(Qt::SHIFT | Qt::Key_Right), [this] { seekSeconds(posSeconds() + 1); });
    act(play, tr("&Back 1 second"), QKeySequence(Qt::SHIFT | Qt::Key_Left), [this] { seekSeconds(posSeconds() - 1); });
    act(play, tr("Go to s&tart"), QKeySequence(Qt::Key_Home), [this] { seekSeconds(0); });
    act(play, tr("Go to &end"), QKeySequence(Qt::Key_End), [this] {
        if (Clip *c = current())
            seekSeconds(c->info.duration);
    });

    menuBar()->addMenu(m_speedMenu);

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    act(help, tr("&Manual"), QKeySequence(Qt::Key_F1), [this] { showManual(); });
    act(help, tr("&About ReelCut"), QKeySequence(), [this] {
        QMessageBox::about(this, tr("About ReelCut"),
                           tr("<b>ReelCut</b><br>Cut sections out of videos and merge clips into one MP4.<br>"
                              "Uses ffmpeg: %1").arg(m_ffmpeg.isEmpty() ? tr("not found") : m_ffmpeg.toHtmlEscaped()));
    });

    auto *tb = addToolBar(tr("Main"));
    tb->setMovable(false);
    tb->setToolButtonStyle(Qt::ToolButtonTextOnly);
    tb->addAction(newA);
    tb->addAction(addA);
    tb->addSeparator();
    tb->addAction(m_playAction);
    tb->addSeparator();
    tb->addAction(remA);
    tb->addAction(upA);
    tb->addAction(downA);
    tb->addSeparator();
    tb->addAction(undoA);
}

void MainWindow::newSession()
{
    if (m_exporter->isRunning())
        return;
    if (!m_clips.isEmpty() && m_unsaved
        && QMessageBox::question(this, tr("New session"),
                                 tr("Clear all %n clip(s) and their cuts? Your edits have not been exported yet.",
                                    nullptr, int(m_clips.size())))
               != QMessageBox::Yes)
        return;
    m_player->stop();
    m_player->setSource(QUrl());
    m_clips.clear();
    m_undo.clear();
    m_currentId = -1;
    m_in = m_out = -1;
    m_unsaved = false;
    m_outEdit->clear();
    m_progress->setValue(0);
    m_progress->setFormat(tr("Ready"));
    refreshList();
    loadClip(-1);
    updatePlanSummary();
    log(tr("=== New session"));
    statusBar()->showMessage(tr("New session: add clips to start."), 5000);
}

void MainWindow::showManual()
{
    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(tr("ReelCut manual"));
    dlg->resize(720, 640);
    auto *lay = new QVBoxLayout(dlg);
    auto *text = new QTextBrowser;
    text->setOpenExternalLinks(false);
    text->setHtml(tr(R"(
<h2>ReelCut manual</h2>
<p>Cut sections out of a video, or join several clips into one MP4.</p>

<h3>1. Open videos</h3>
<p><b>File &rarr; Add clips…</b> (Ctrl+O), or drag video files onto the window. Every clip appears in the list on
the left. They are exported <b>top to bottom</b>: drag them in the list, or use <b>Move up / Move down</b>,
to change the order.</p>
<p><b>File &rarr; New session</b> (Ctrl+N) clears all clips and cuts so you can start over.</p>

<h3>2. Watch and find the spot</h3>
<p>Click a clip in the list to show it. <b>Play / Pause</b>: Space, the Play button, or <b>Playback &rarr; Play</b>.</p>
<ul>
<li>Left / Right arrow: one frame back / forward</li>
<li>Shift+Left / Shift+Right: one second back / forward</li>
<li>Home / End: start / end of the clip</li>
<li>Click or drag on the timeline bar to jump</li>
</ul>
<p>The line under the timeline shows the exact time and frame number.</p>

<h3>3. Cut</h3>
<ol>
<li>Go to the first frame of a section and press <b>I</b> (Set In).</li>
<li>Go to its last frame and press <b>O</b> (Set Out). That frame is included.</li>
<li>Press <b>X</b> to <b>cut the section out</b>, or <b>K</b> to <b>keep only that section</b>.</li>
</ol>
<p>Repeat for as many sections as you like. <b>Ctrl+Z</b> undoes, <b>Reset clip</b> keeps the whole clip again,
Esc clears In/Out. On the timeline, <span style="color:#3c9650"><b>green</b></span> is kept,
<span style="color:#962d2d"><b>red</b></span> is cut out, and the small white ticks are keyframes.
With <i>Preview edits</i> on, playback jumps over the red parts and plays sped-up or slowed parts at their speed, so you can preview the result.</p>

<h3>Change the speed of a section</h3>
<ol>
<li>Mark the section with <b>I</b> and <b>O</b>, as for a cut.</li>
<li>Open the <b>Speed</b> menu, or the <b>Speed of In–Out</b> button, and pick a speed: 0.25×, 0.5× or 0.75× is slower,
1.5×, 2× or 4× is faster. <b>Custom speed…</b> takes any value from 0.1 to 16.</li>
</ol>
<p>On the timeline, faster parts are <span style="color:#d7821e"><b>orange</b></span> and slower parts
<span style="color:#3773c8"><b>blue</b></span>, labelled with their speed. Video and sound both change speed; the sound keeps its
pitch. <b>1× (normal speed)</b> on a section, or <b>Speed &rarr; Reset speed of this clip</b>, undoes it, and so does Ctrl+Z.
A speed change needs a <b>re-encode</b>: when any section has one, the whole export is re-encoded, and the line above the
progress bar says so.</p>

<h3>4. Merge</h3>
<p>Add all the clips you want to join, cut each as needed, and put them in order. The export joins every kept
part of every clip into one video.</p>

<h3>5. Export</h3>
<p>Choose where to save under <b>Save as</b> and press <b>Export</b> (Ctrl+E). The line above the progress bar
tells you, before you start, which way it will be done:</p>
<ul>
<li><b style="color:#2a2">Lossless</b>: the video is copied, not re-encoded. No quality loss and very fast.
This needs every cut on a keyframe and all clips in the same format (size, frame rate, codecs).</li>
<li><b style="color:#c80">Re-encode</b>: converted to H.264 + AAC. Slower, with a tiny quality loss, but cuts are
exact to the frame and any mix of clips works.</li>
</ul>
<p>To get a lossless export, press <b>Snap cuts to keyframes</b>: it moves each cut outward to the nearest
keyframe, so a little more is kept, never less. To always re-encode, pick it in the <b>Mode</b> list.
<b>Cancel</b> stops an export; no half-written file is left behind.</p>

<h3>Convert WebM to MP4</h3>
<p><b>File &rarr; Convert WebM to MP4…</b> converts one or more whole WebM files to H.264 + AAC, which plays almost
everywhere. Each MP4 is saved next to its WebM file with the same name; if that name is taken, a number is added.
Your clips and cuts are not affected.</p>

<h3>Good to know</h3>
<ul>
<li>Your original files are never changed. Exporting onto one of the input files is refused.</li>
<li>Only one video and one audio track are exported; subtitles and extra audio tracks are dropped.</li>
<li>Edits are not saved: export before closing the window.</li>
<li>ffmpeg must be installed (on the PATH, or next to reelcut.exe).</li>
</ul>
)"));
    lay->addWidget(text);
    auto *close = new QPushButton(tr("Close"));
    connect(close, &QPushButton::clicked, dlg, &QDialog::close);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(close);
    lay->addLayout(row);
    dlg->show();
}

void MainWindow::log(const QString &line)
{
    m_log->appendPlainText(line);
}

// ---------------------------------------------------------------- clips

MainWindow::Clip *MainWindow::current()
{
    const int i = indexOfId(m_currentId);
    return i >= 0 ? &m_clips[i] : nullptr;
}

int MainWindow::indexOfId(int id) const
{
    for (int i = 0; i < m_clips.size(); ++i)
        if (m_clips[i].id == id)
            return i;
    return -1;
}

void MainWindow::onAddClicked()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Add video clips"), QString(), tr(kVideoFilter));
    addFiles(files);
}

void MainWindow::addFiles(const QStringList &paths)
{
    if (m_ffprobe.isEmpty() || m_exporter->isRunning())
        return;
    int firstNew = -1;
    for (const QString &p : paths) {
        const QString path = QFileInfo(p).absoluteFilePath();
        Clip c;
        c.id = m_nextId++;
        c.info = media::probe(m_ffprobe, path);
        if (!c.info.ok) {
            QMessageBox::warning(this, tr("Can't open clip"), tr("%1\n\n%2").arg(path, c.info.error));
            continue;
        }
        c.keep = {{0, c.info.duration}};
        m_clips.append(c);
        log(tr("Added %1: %2, %3").arg(QFileInfo(path).fileName(), media::formatTime(c.info.duration), c.info.summary()));
        if (firstNew < 0)
            firstNew = int(m_clips.size() - 1);
        readKeyframes(c.id);
    }
    suggestOutput();
    refreshList();
    if (firstNew >= 0)
        m_list->setCurrentRow(firstNew);
    if (firstNew >= 0)
        m_unsaved = true;
    updatePlanSummary();
}

void MainWindow::readKeyframes(int clipId)
{
    const int i = indexOfId(clipId);
    if (i < 0)
        return;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, clipId](int code) {
        p->deleteLater();
        const int j = indexOfId(clipId);
        if (j < 0)
            return;
        if (code == 0) {
            m_clips[j].info.keyframes = media::parseKeyframes(p->readAllStandardOutput());
            m_clips[j].info.keyframesReady = true;
        } else {
            log(tr("Could not read keyframes of %1; it will be re-encoded.").arg(m_clips[j].info.path));
        }
        if (clipId == m_currentId) {
            m_timeline->setKeyframes(m_clips[j].info.keyframes);
            loadClip(m_list->currentRow()); // refresh the info line
        }
        refreshList();
        updatePlanSummary();
    });
    p->start(m_ffprobe, media::keyframeProbeArgs(m_clips[i].info.path));
}

void MainWindow::refreshList()
{
    const QSignalBlocker block(m_list);
    const int row = m_list->currentRow();
    m_list->clear();
    for (int i = 0; i < m_clips.size(); ++i) {
        const Clip &c = m_clips[i];
        const double kept = seg::outputTotal(c.keep);
        QString text = QStringLiteral("%1. %2\n     %3 long, keeps %4 (%5 part(s))")
                           .arg(i + 1)
                           .arg(QFileInfo(c.info.path).fileName(), media::formatTime(c.info.duration, false),
                                media::formatTime(kept))
                           .arg(c.keep.size());
        if (seg::hasSpeedChange(c.keep))
            text += tr(", speed changed");
        if (!c.info.keyframesReady)
            text += tr("  (reading keyframes…)");
        auto *item = new QListWidgetItem(text, m_list);
        item->setData(Qt::UserRole, c.id);
        item->setToolTip(c.info.path + "\n" + c.info.summary());
    }
    m_list->setCurrentRow(std::min(row, int(m_list->count()) - 1));
}

void MainWindow::syncOrderFromList()
{
    QVector<Clip> ordered;
    for (int r = 0; r < m_list->count(); ++r) {
        const int i = indexOfId(m_list->item(r)->data(Qt::UserRole).toInt());
        if (i >= 0)
            ordered.append(m_clips[i]);
    }
    if (ordered.size() == m_clips.size())
        m_clips = ordered;
    refreshList();
    const int i = indexOfId(m_currentId);
    {
        const QSignalBlocker block(m_list);
        m_list->setCurrentRow(i);
    }
    m_unsaved = true;
    updatePlanSummary();
}

void MainWindow::removeCurrent()
{
    const int i = indexOfId(m_currentId);
    if (i < 0)
        return;
    m_clips.removeAt(i);
    m_player->setSource(QUrl());
    m_currentId = -1;
    refreshList();
    m_list->setCurrentRow(std::min(i, int(m_clips.size()) - 1));
    if (m_clips.isEmpty())
        loadClip(-1);
    m_unsaved = true;
    updatePlanSummary();
}

void MainWindow::moveCurrent(int delta)
{
    const int i = indexOfId(m_currentId);
    const int j = i + delta;
    if (i < 0 || j < 0 || j >= m_clips.size())
        return;
    m_clips.swapItemsAt(i, j);
    refreshList();
    {
        const QSignalBlocker block(m_list);
        m_list->setCurrentRow(j);
    }
    m_unsaved = true;
    updatePlanSummary();
}

void MainWindow::loadClip(int row)
{
    const int id = (row >= 0 && row < m_list->count()) ? m_list->item(row)->data(Qt::UserRole).toInt() : -1;
    if (id != m_currentId) {
        m_currentId = id;
        m_in = m_out = -1;
        Clip *c = current();
        m_player->stop();
        m_player->setSource(c ? QUrl::fromLocalFile(c->info.path) : QUrl());
        if (c)
            m_player->pause(); // show the first frame
    }
    Clip *c = current();
    m_timeline->setDuration(c ? c->info.duration : 0);
    m_timeline->setKeep(c ? c->keep : Segments{});
    m_timeline->setKeyframes(c ? c->info.keyframes : QVector<double>{});
    m_timeline->setInOut(m_in, m_out);
    if (c) {
        m_clipInfo->setText(tr("%1  —  %2, %3  —  %4")
                                .arg(QFileInfo(c->info.path).fileName(), media::formatTime(c->info.duration),
                                     c->info.summary(),
                                     c->info.keyframesReady ? tr("%n keyframe(s)", nullptr, int(c->info.keyframes.size()))
                                                            : tr("reading keyframes…")));
    } else {
        m_clipInfo->setText(tr("Add a video with “Add clips…” or drop files here."));
    }
    updatePositionUi();
}

// ---------------------------------------------------------------- playback

double MainWindow::posSeconds() const
{
    return m_player->position() / 1000.0;
}

int MainWindow::currentFrame() const
{
    const MediaInfo *m = nullptr;
    const int i = indexOfId(m_currentId);
    if (i >= 0)
        m = &m_clips[i].info;
    const double fps = m && m->fps > 0 ? m->fps : 30.0;
    return int(std::floor(posSeconds() * fps + 1e-3));
}

void MainWindow::seekSeconds(double s)
{
    Clip *c = current();
    if (!c)
        return;
    s = std::clamp(s, 0.0, c->info.duration);
    m_player->setPosition(qint64(std::llround(s * 1000.0)));
    updatePositionUi();
}

void MainWindow::seekFrame(int frame)
{
    Clip *c = current();
    if (!c)
        return;
    const double fps = c->info.fps > 0 ? c->info.fps : 30.0;
    const int last = std::max(0, int(std::ceil(c->info.duration * fps)) - 1);
    frame = std::clamp(frame, 0, last);
    // Round up to the millisecond so the player lands on this frame, not the one before.
    m_player->setPosition(qint64(std::ceil(frame * 1000.0 / fps)));
    updatePositionUi();
}

void MainWindow::stepFrames(int n)
{
    if (m_player->playbackState() == QMediaPlayer::PlayingState)
        m_player->pause();
    seekFrame(currentFrame() + n);
}

void MainWindow::togglePlay()
{
    if (!current())
        return;
    if (m_player->playbackState() == QMediaPlayer::PlayingState)
        m_player->pause();
    else
        m_player->play();
}

void MainWindow::updatePositionUi()
{
    Clip *c = current();
    if (!c) {
        m_posLabel->setText(QStringLiteral("--:--:--.---  frame - / -"));
        m_inOutLabel->setText(QString());
        return;
    }
    const double fps = c->info.fps > 0 ? c->info.fps : 30.0;
    const int total = int(std::llround(c->info.duration * fps));
    const double t = posSeconds();
    const bool kept = seg::contains(c->keep, t);
    m_posLabel->setText(tr("%1 / %2   frame %3 / %4 @ %5 fps   %6")
                            .arg(media::formatTime(t), media::formatTime(c->info.duration))
                            .arg(currentFrame())
                            .arg(total)
                            .arg(fps, 0, 'g', 5)
                            .arg(!kept ? tr("[cut]")
                                 : seg::speedAt(c->keep, t) == 1.0 ? tr("[kept]")
                                                                   : tr("[kept, %1]").arg(seg::speedLabel(seg::speedAt(c->keep, t)))));
    m_timeline->setPosition(t);

    auto frameOf = [fps](double s) { return int(std::llround(s * fps)); };
    QString io;
    io += m_in >= 0 ? tr("In: %1 (frame %2)").arg(media::formatTime(m_in)).arg(frameOf(m_in)) : tr("In: not set");
    io += QStringLiteral("    ");
    io += m_out >= 0 ? tr("Out: %1 (last frame %2)").arg(media::formatTime(m_out)).arg(frameOf(m_out) - 1)
                     : tr("Out: not set");
    if (m_in >= 0 && m_out > m_in)
        io += tr("    Section length %1").arg(media::formatTime(m_out - m_in));
    if (c->info.keyframesReady && (m_in >= 0 || m_out >= 0)) {
        const double tol = c->info.frameDuration() * 0.5;
        auto onKf = [&](double s) { return s <= tol || c->info.duration - s <= tol || seg::onKeyframe(c->info.keyframes, s, tol); };
        if ((m_in >= 0 && !onKf(m_in)) || (m_out >= 0 && !onKf(m_out)))
            io += tr("    (not on a keyframe: cutting here needs a re-encode)");
        else
            io += tr("    (on keyframes: can be cut losslessly)");
    }
    m_inOutLabel->setText(io);
}

// ---------------------------------------------------------------- editing

void MainWindow::setIn()
{
    Clip *c = current();
    if (!c)
        return;
    m_in = currentFrame() * c->info.frameDuration();
    if (m_out >= 0 && m_out <= m_in)
        m_out = -1;
    m_timeline->setInOut(m_in, m_out);
    updatePositionUi();
}

void MainWindow::setOut()
{
    Clip *c = current();
    if (!c)
        return;
    // The frame under the playhead is part of the section.
    m_out = std::min(c->info.duration, (currentFrame() + 1) * c->info.frameDuration());
    if (m_in >= 0 && m_in >= m_out)
        m_in = -1;
    m_timeline->setInOut(m_in, m_out);
    updatePositionUi();
}

void MainWindow::clearInOut()
{
    m_in = m_out = -1;
    m_timeline->setInOut(m_in, m_out);
    updatePositionUi();
}

void MainWindow::pushUndo(const Clip &c)
{
    m_undo.append({c.id, c.keep});
    if (m_undo.size() > 200)
        m_undo.removeFirst();
}

void MainWindow::applyEdit(bool cutOut)
{
    Clip *c = current();
    if (!c || m_exporter->isRunning())
        return;
    const double in = m_in >= 0 ? m_in : 0;
    const double out = m_out >= 0 ? m_out : c->info.duration;
    if (m_in < 0 && m_out < 0) {
        statusBar()->showMessage(tr("Set In and/or Out first (keys I and O)."), 5000);
        return;
    }
    if (out <= in) {
        statusBar()->showMessage(tr("Out must be after In."), 5000);
        return;
    }
    pushUndo(*c);
    c->keep = cutOut ? seg::removeRange(c->keep, in, out) : seg::keepOnly(c->keep, in, out);
    statusBar()->showMessage(cutOut ? tr("Cut out %1 – %2").arg(media::formatTime(in), media::formatTime(out))
                                    : tr("Kept only %1 – %2").arg(media::formatTime(in), media::formatTime(out)),
                             5000);
    clearInOut();
    clipChanged();
}

void MainWindow::buildSpeedMenu()
{
    QAction *head = m_speedMenu->addAction(tr("Play the In–Out section at:"));
    head->setEnabled(false);
    for (double s : {0.25, 0.5, 0.75, 1.0, 1.5, 2.0, 4.0}) {
        const QString text = s == 1.0 ? tr("1× (normal speed)")
                             : s < 1.0 ? tr("%1 (slower)").arg(seg::speedLabel(s))
                                       : tr("%1 (faster)").arg(seg::speedLabel(s));
        QAction *a = m_speedMenu->addAction(text, this, [this, s] { applySpeed(s); });
        m_editActions << a;
    }
    m_editActions << m_speedMenu->addAction(tr("Custom speed…"), this, [this] {
        bool ok = false;
        const double s = QInputDialog::getDouble(this, tr("Custom speed"),
                                                 tr("Speed for the In–Out section (0.1 to 16; 2 = twice as fast, 0.5 = half speed):"),
                                                 m_lastCustomSpeed, 0.1, 16.0, 2, &ok);
        if (ok) {
            m_lastCustomSpeed = s;
            applySpeed(s);
        }
    });
    m_speedMenu->addSeparator();
    m_editActions << m_speedMenu->addAction(tr("Reset speed of this clip"), this, [this] {
        Clip *c = current();
        if (!c || !seg::hasSpeedChange(c->keep))
            return;
        pushUndo(*c);
        c->keep = seg::setSpeed(c->keep, 0, c->info.duration, 1.0);
        statusBar()->showMessage(tr("The whole clip plays at normal speed again."), 5000);
        clipChanged();
    });
}

void MainWindow::applySpeed(double speed)
{
    Clip *c = current();
    if (!c || m_exporter->isRunning())
        return;
    const double in = m_in >= 0 ? m_in : 0;
    const double out = m_out >= 0 ? m_out : c->info.duration;
    if (m_in < 0 && m_out < 0) {
        statusBar()->showMessage(tr("Set In and/or Out first (keys I and O), then choose a speed."), 5000);
        return;
    }
    if (out <= in) {
        statusBar()->showMessage(tr("Out must be after In."), 5000);
        return;
    }
    pushUndo(*c);
    c->keep = seg::setSpeed(c->keep, in, out, speed);
    const double outLen = (out - in) / speed;
    statusBar()->showMessage(tr("%1 – %2 now plays at %3 (%4 becomes %5). Speed changes are re-encoded on export.")
                                 .arg(media::formatTime(in), media::formatTime(out), seg::speedLabel(speed),
                                      media::formatTime(out - in), media::formatTime(outLen)),
                             8000);
    clearInOut();
    clipChanged();
}

void MainWindow::snapAll()
{
    int changed = 0;
    double added = 0;
    for (Clip &c : m_clips) {
        if (!c.info.keyframesReady)
            continue;
        const Segments s = seg::snapToKeyframes(c.keep, c.info.keyframes, c.info.duration, c.info.frameDuration() * 0.5);
        const double diff = seg::total(s) - seg::total(c.keep);
        bool same = s.size() == c.keep.size();
        for (int i = 0; same && i < s.size(); ++i)
            same = std::fabs(s[i].start - c.keep[i].start) < 1e-6 && std::fabs(s[i].end - c.keep[i].end) < 1e-6;
        if (!same) {
            pushUndo(c);
            c.keep = s;
            ++changed;
            added += diff;
        }
    }
    statusBar()->showMessage(changed ? tr("Snapped cuts in %n clip(s) to keyframes; %1 more is kept. Undo with Ctrl+Z.", nullptr, changed)
                                           .arg(media::formatTime(added))
                                     : tr("All cuts are already on keyframes."),
                             8000);
    clipChanged();
}

void MainWindow::resetClip()
{
    Clip *c = current();
    if (!c)
        return;
    pushUndo(*c);
    c->keep = {{0, c->info.duration}};
    clipChanged();
}

void MainWindow::undo()
{
    while (!m_undo.isEmpty()) {
        const auto [id, keep] = m_undo.takeLast();
        const int i = indexOfId(id);
        if (i < 0)
            continue; // the clip was removed
        m_clips[i].keep = keep;
        if (id != m_currentId)
            m_list->setCurrentRow(i);
        clipChanged();
        statusBar()->showMessage(tr("Undone."), 3000);
        return;
    }
}

void MainWindow::clipChanged()
{
    m_unsaved = true;
    refreshList();
    if (Clip *c = current())
        m_timeline->setKeep(c->keep);
    updatePositionUi();
    updatePlanSummary();
}

// ---------------------------------------------------------------- export

QVector<PlanItem> MainWindow::planItems() const
{
    QVector<PlanItem> items;
    for (const Clip &c : m_clips)
        for (const Segment &s : c.keep)
            items.append({c.info, s});
    return items;
}

void MainWindow::updatePlanSummary()
{
    const QVector<PlanItem> items = planItems();
    double total = 0;
    for (const PlanItem &it : items)
        total += it.seg.outputLength();
    if (m_ffmpeg.isEmpty()) {
        m_planLabel->setText(tr("<span style='color:#c33'>ffmpeg was not found, so nothing can be exported.</span>"));
        m_exportBtn->setEnabled(false);
        return;
    }
    if (items.isEmpty()) {
        m_planLabel->setText(m_clips.isEmpty() ? tr("Add clips to export.") : tr("Everything is cut out; nothing to export."));
        m_exportBtn->setEnabled(false);
        return;
    }
    m_exportBtn->setEnabled(!m_exporter->isRunning());
    const QString what = tr("Output: %1 from %n part(s)", nullptr, int(items.size())).arg(media::formatTime(total));
    if (m_mode->currentIndex() == 1) {
        m_planLabel->setText(tr("<b style='color:#c80'>Will RE-ENCODE</b> (H.264 CRF 18 + AAC 192k, frame-exact cuts; "
                                "slower, tiny quality loss) because you chose it. %1").arg(what));
        return;
    }
    const LosslessCheck c = checkLossless(items);
    if (c.ok)
        m_planLabel->setText(tr("<b style='color:#2a2'>Will be LOSSLESS</b> (stream copy: no quality loss, fast) — %1. %2")
                                 .arg(c.reason.toHtmlEscaped(), what));
    else
        m_planLabel->setText(tr("<b style='color:#c80'>Will RE-ENCODE</b> (H.264 CRF 18 + AAC 192k) because %1. %2"
                                "<br>To keep it lossless, use clips of one format and press <i>Snap cuts to keyframes</i>.")
                                 .arg(c.reason.toHtmlEscaped(), what));
}

void MainWindow::suggestOutput()
{
    if (!m_outEdit->text().isEmpty() || m_clips.isEmpty())
        return;
    const QFileInfo fi(m_clips.first().info.path);
    QString path = fi.absoluteDir().filePath(fi.completeBaseName() + "_edited.mp4");
    for (int n = 2; QFileInfo::exists(path); ++n)
        path = fi.absoluteDir().filePath(QStringLiteral("%1_edited_%2.mp4").arg(fi.completeBaseName()).arg(n));
    m_outEdit->setText(QDir::toNativeSeparators(path));
}

void MainWindow::browseOutput()
{
    const QString f = QFileDialog::getSaveFileName(this, tr("Export as"), m_outEdit->text(), tr("MP4 video (*.mp4)"));
    if (!f.isEmpty())
        m_outEdit->setText(QDir::toNativeSeparators(f.endsWith(".mp4", Qt::CaseInsensitive) ? f : f + ".mp4"));
}

void MainWindow::startExport()
{
    if (m_exporter->isRunning() || !m_exportBtn->isEnabled())
        return;
    QString out = m_outEdit->text().trimmed();
    if (out.isEmpty()) {
        browseOutput();
        out = m_outEdit->text().trimmed();
        if (out.isEmpty())
            return;
    }
    if (!out.endsWith(".mp4", Qt::CaseInsensitive))
        out += ".mp4";
    out = QFileInfo(out).absoluteFilePath();
    m_outEdit->setText(QDir::toNativeSeparators(out));
    if (QFileInfo::exists(out)
        && QMessageBox::question(this, tr("Replace file?"), tr("%1 already exists. Replace it?").arg(out)) != QMessageBox::Yes)
        return;

    m_player->pause();
    m_tmp = std::make_unique<QTemporaryDir>(QFileInfo(out).absolutePath() + "/.reelcut-XXXXXX");
    if (!m_tmp->isValid()) {
        QMessageBox::warning(this, tr("Export"), tr("Could not create a temporary folder next to %1.").arg(out));
        return;
    }
    const ExportMode mode = m_mode->currentIndex() == 1 ? ExportMode::Reencode : ExportMode::Auto;
    const ExportPlan plan = buildPlan(planItems(), mode, out, m_tmp->path());
    if (!plan.error.isEmpty()) {
        QMessageBox::warning(this, tr("Export"), plan.error);
        return;
    }
    log(plan.lossless ? tr("=== Export (LOSSLESS, stream copy): %1").arg(plan.why)
                      : tr("=== Export (RE-ENCODE): %1").arg(plan.why));
    m_exportOut = out;
    setExporting(true);
    m_exporter->start(m_ffmpeg, plan, out);
}

void MainWindow::setExporting(bool on)
{
    for (QWidget *w : m_editWidgets)
        w->setEnabled(!on);
    for (QAction *a : m_editActions)
        a->setEnabled(!on);
    m_cancelBtn->setEnabled(on);
    if (on) {
        m_exportBtn->setEnabled(false);
        m_progress->setValue(0);
    } else {
        updatePlanSummary(); // also enables Export again if there is something to export
    }
}

void MainWindow::onExportFinished(bool ok, const QString &msg)
{
    m_tmp.reset();
    setExporting(false);
    log(msg);
    if (!ok) {
        m_progress->setFormat(tr("Failed"));
        statusBar()->showMessage(msg);
        QMessageBox::warning(this, tr("Export"), msg);
        return;
    }
    const MediaInfo r = media::probe(m_ffprobe, m_exportOut);
    m_unsaved = false; // everything so far is in the exported file
    const QString detail = r.ok ? tr("%1, %2").arg(media::formatTime(r.duration), r.summary()) : r.error;
    log(tr("Result: %1").arg(detail));
    m_progress->setFormat(tr("Done — %1").arg(detail));
    statusBar()->showMessage(tr("Saved %1").arg(m_exportOut));
    QMessageBox box(QMessageBox::Information, tr("Export finished"), tr("Saved %1\n\n%2").arg(m_exportOut, detail),
                    QMessageBox::Ok, this);
    QPushButton *show = box.addButton(tr("Show in folder"), QMessageBox::ActionRole);
    box.exec();
    if (box.clickedButton() == show)
        QProcess::startDetached("explorer.exe", {"/select,", QDir::toNativeSeparators(m_exportOut)});
}

// ---------------------------------------------------------------- convert WebM to MP4

void MainWindow::convertWebm()
{
    if (m_converting || m_exporter->isRunning() || m_ffmpeg.isEmpty() || m_ffprobe.isEmpty())
        return;
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Convert WebM to MP4"), QString(),
                                                            tr("WebM videos (*.webm)"));
    if (files.isEmpty())
        return;
    m_player->pause();
    m_converting = true;
    m_convertCancelled = false;
    m_convertQueue = files;
    m_converted.clear();
    m_convertErrors.clear();
    setExporting(true);
    convertNext();
}

void MainWindow::convertNext()
{
    while (!m_convertQueue.isEmpty()) {
        m_convertSource = m_convertQueue.takeFirst();
        const MediaInfo info = media::probe(m_ffprobe, m_convertSource);
        const QString out = convertOutputPath(m_convertSource);
        const ExportPlan plan = buildConvertPlan(info, out);
        if (!plan.error.isEmpty()) {
            log(tr("%1: %2").arg(m_convertSource, plan.error));
            m_convertErrors << tr("%1: %2").arg(QFileInfo(m_convertSource).fileName(), plan.error);
            continue;
        }
        log(tr("=== Convert %1 to %2").arg(m_convertSource, out));
        m_exportOut = out;
        m_progress->setRange(0, info.duration > 0 ? 1000 : 0); // 0..0 shows a busy bar: length unknown
        m_progress->setValue(0);
        m_exporter->start(m_ffmpeg, plan, out);
        return;
    }
    finishConvert();
}

void MainWindow::onConvertFinished(bool ok, const QString &msg)
{
    log(msg);
    if (ok)
        m_converted << m_exportOut;
    else if (m_exporter->wasCancelled()) {
        m_convertCancelled = true;
        m_convertQueue.clear();
    } else
        m_convertErrors << tr("%1: %2").arg(QFileInfo(m_convertSource).fileName(), msg);
    convertNext();
}

void MainWindow::finishConvert()
{
    m_converting = false;
    setExporting(false);
    m_progress->setRange(0, 1000);
    m_progress->setValue(m_converted.isEmpty() ? 0 : 1000);
    const QString summary = tr("%1 file(s) converted to MP4").arg(m_converted.size());
    m_progress->setFormat(m_convertCancelled ? tr("Cancelled — %1").arg(summary) : summary);
    statusBar()->showMessage(m_progress->format());
    if (m_convertCancelled)
        return;

    QStringList text{summary + (m_converted.isEmpty() ? QStringLiteral(".") : QStringLiteral(":"))};
    for (const QString &f : m_converted.mid(0, 10))
        text << QDir::toNativeSeparators(f);
    if (m_converted.size() > 10)
        text << tr("… and %1 more").arg(m_converted.size() - 10);
    if (!m_convertErrors.isEmpty())
        text << QString() << tr("Not converted:") << m_convertErrors.mid(0, 10);
    QMessageBox box(m_convertErrors.isEmpty() ? QMessageBox::Information : QMessageBox::Warning,
                    tr("Convert WebM to MP4"), text.join('\n'), QMessageBox::Ok, this);
    box.setTextFormat(Qt::PlainText);
    QPushButton *show = m_converted.isEmpty() ? nullptr : box.addButton(tr("Show in folder"), QMessageBox::ActionRole);
    box.exec();
    if (show && box.clickedButton() == show)
        QProcess::startDetached("explorer.exe", {"/select,", QDir::toNativeSeparators(m_converted.last())});
}

// ---------------------------------------------------------------- window

void MainWindow::dragEnterEvent(QDragEnterEvent *e)
{
    if (e->mimeData()->hasUrls())
        e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *e)
{
    QStringList files;
    for (const QUrl &u : e->mimeData()->urls())
        if (u.isLocalFile())
            files << u.toLocalFile();
    addFiles(files);
}

void MainWindow::closeEvent(QCloseEvent *e)
{
    if (m_exporter->isRunning()) {
        if (QMessageBox::question(this, tr("Export running"), tr("An export is running. Cancel it and quit?")) != QMessageBox::Yes) {
            e->ignore();
            return;
        }
        m_exporter->cancel();
    }
    e->accept();
}
