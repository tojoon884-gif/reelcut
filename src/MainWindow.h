#pragma once
#include "ExportPlan.h"
#include "MediaInfo.h"
#include "Segments.h"

#include <QMainWindow>
#include <QTemporaryDir>

#include <memory>

class QAudioOutput;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QMenu;
class QMediaPlayer;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QVideoWidget;
class Exporter;
class TimelineWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    void addFiles(const QStringList &paths);

protected:
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    void closeEvent(QCloseEvent *e) override;

private:
    struct Clip {
        int id = 0;
        MediaInfo info;
        Segments keep;
    };

    void buildUi();
    void buildShortcuts();
    void newSession();
    void showManual();
    Clip *current();
    int indexOfId(int id) const;
    void readKeyframes(int clipId);

    void onAddClicked();
    void removeCurrent();
    void moveCurrent(int delta);
    void syncOrderFromList();
    void refreshList();
    void loadClip(int row);

    double posSeconds() const;
    int currentFrame() const;
    void seekSeconds(double s);
    void seekFrame(int frame);
    void stepFrames(int n);
    void togglePlay();
    void updatePositionUi();

    void setIn();
    void setOut();
    void clearInOut();
    void applyEdit(bool cutOut);
    void buildSpeedMenu();
    void applySpeed(double speed);
    void snapAll();
    void resetClip();
    void undo();
    void pushUndo(const Clip &c);
    void clipChanged();

    QVector<PlanItem> planItems() const;
    void updatePlanSummary();
    void browseOutput();
    void suggestOutput();
    void startExport();
    void setExporting(bool on);
    void convertWebm();
    void convertNext();
    void onConvertFinished(bool ok, const QString &msg);
    void finishConvert();
    void onExportFinished(bool ok, const QString &msg);
    void log(const QString &line);

    QString m_ffmpeg, m_ffprobe;
    QVector<Clip> m_clips;
    int m_nextId = 1;
    int m_currentId = -1;
    double m_in = -1, m_out = -1;
    QVector<QPair<int, Segments>> m_undo;

    QListWidget *m_list = nullptr;
    QMediaPlayer *m_player = nullptr;
    QAudioOutput *m_audio = nullptr;
    QVideoWidget *m_video = nullptr;
    TimelineWidget *m_timeline = nullptr;
    QLabel *m_posLabel = nullptr, *m_inOutLabel = nullptr, *m_clipInfo = nullptr, *m_planLabel = nullptr;
    QPushButton *m_playBtn = nullptr, *m_exportBtn = nullptr, *m_cancelBtn = nullptr;
    QCheckBox *m_skipCut = nullptr;
    QComboBox *m_mode = nullptr;
    QLineEdit *m_outEdit = nullptr;
    QProgressBar *m_progress = nullptr;
    QPlainTextEdit *m_log = nullptr;
    QList<QWidget *> m_editWidgets; // disabled while exporting
    QList<QAction *> m_editActions;
    QAction *m_playAction = nullptr;
    QMenu *m_speedMenu = nullptr;
    double m_lastCustomSpeed = 3.0;
    bool m_unsaved = false; // edits not yet exported

    Exporter *m_exporter = nullptr;
    std::unique_ptr<QTemporaryDir> m_tmp;
    QString m_exportOut;

    // WebM to MP4 conversion: files still to do, and what happened to the others.
    bool m_converting = false, m_convertCancelled = false;
    QStringList m_convertQueue, m_converted, m_convertErrors;
    QString m_convertSource;
};
