#pragma once

#include <QDialog>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QVector>

#include "core/models.hpp"

namespace olivetools {

class BiliApiClient;
class CoverCropWidget;
class LiveService;

class CoverManagerDialog : public QDialog {
    Q_OBJECT

public:
    CoverManagerDialog(LiveService *liveService, BiliApiClient *apiClient, bool isLive, QWidget *parent = nullptr);

signals:
    void coverUpdated();

private slots:
    void loadHistory();
    void onChooseLocalImageClicked();
    void onUploadSubmitClicked();
    void onHistoryCoverClicked(const QString &coverUrl);

private:
    void buildUi();
    void renderHistoryGrid();
    void setBusy(bool busy);
    void setStatus(const QString &text, bool isError = false);

    LiveService *liveService_ = nullptr;
    BiliApiClient *apiClient_ = nullptr;
    bool isLive_ = false;
    bool busy_ = false;
    CoverInfo currentCover_;
    QVector<CoverHistoryItem> historyItems_;

    QLabel *historyHintLabel_ = nullptr;
    QWidget *historyContainer_ = nullptr;
    QGridLayout *historyGrid_ = nullptr;

    CoverCropWidget *cropWidget_ = nullptr;
    QSlider *zoomSlider_ = nullptr;
    QLabel *zoomValueLabel_ = nullptr;
    QPushButton *chooseImageBtn_ = nullptr;
    QPushButton *uploadSubmitBtn_ = nullptr;
    QLabel *statusLabel_ = nullptr;
};

} // namespace olivetools
