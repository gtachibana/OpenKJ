/*
 * Copyright (c) 2013-2021 Thomas Isaac Lightburn
 *
 *
 * This file is part of OpenKJ.
 *
 * OpenKJ is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#include <qglobal.h>
#include <cmath>
#include <limits>
#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <QMessageBox>
#include <QMenu>
#include <QInputDialog>
#include <QFileDialog>
#include <QImageReader>
#include <QDesktopServices>
#include "mzarchive.h"
#include "tagreader.h"
#include "dlgeditsong.h"
#include "librarymerger.h"
#include "soundfxbutton.h"
#include "src/models/tableviewtooltipfilter.h"
#include "dbupdater.h"
#include "okjutil.h"
#include "searchfold.h"
#include <algorithm>
#include <memory>
#include "dlgaddsong.h"
#include <spdlog/version.h>
#include <taglib.h>
#include <miniz/miniz.h>
#include "okjtypes.h"

#ifdef _MSC_VER
#define NOMINMAX
#include <Windows.h>
#include <timeapi.h>
#endif


#pragma clang diagnostic push
#pragma ide diagnostic ignored "OCDFAInspection"
void MainWindow::addSfxButton(const QString &filename, const QString &label, bool reset) {
    static int numButtons = 0;
    if (reset)
        numButtons = 0;
    int col{0};
    if (numButtons % 2)
        col = 1;
    int row = numButtons / 2;
    auto button = new SoundFxButton(filename, label);
    ui->sfxButtonGrid->addWidget(button, row, col);
    connect(button, &SoundFxButton::clicked, this, &MainWindow::sfxButtonPressed);
    connect(button, &SoundFxButton::customContextMenuRequested, this,
            &MainWindow::sfxButtonContextMenuRequested);
    numButtons++;
}
#pragma clang diagnostic pop

void MainWindow::refreshSfxButtons() {
    QLayoutItem *item;
    while ((item = ui->sfxButtonGrid->takeAt(0)) != nullptr) {
        delete item->widget();
        delete item;
    }
    SfxEntryList list = m_settings.getSfxEntries();
    bool first = true;
    for (const auto &entry : list) {
        if (first) {
            first = false;
            addSfxButton(entry.path, entry.name, true);
            continue;
        }
        addSfxButton(entry.path, entry.name);
    }
}

void MainWindow::updateIcons() {
    QString thm = (m_settings.theme() == 1) ? ":/theme/Icons/okjbreeze-dark/" : ":/theme/Icons/okjbreeze/";
    ui->buttonClearRotation->setIcon(QIcon(thm + "actions/22/edit-clear-all.svg"));
    ui->buttonAddSinger->setIcon(QIcon(thm + "actions/22/list-add-user.svg"));
    ui->buttonRegulars->setIcon(QIcon(thm + "actions/22/user-others.svg"));
    ui->btnRotTop->setIcon(QIcon(thm + "actions/22/go-top.svg"));
    ui->btnRotUp->setIcon(QIcon(thm + "actions/22/go-up.svg"));
    ui->btnRotBottom->setIcon(QIcon(thm + "actions/22/go-bottom.svg"));
    ui->btnRotDown->setIcon(QIcon(thm + "actions/22/go-down.svg"));
    ui->pushButton->setIcon(QIcon(thm + "actions/22/edit-find.svg"));
    ui->buttonClearQueue->setIcon(QIcon(thm + "actions/22/edit-clear-all.svg"));
    ui->btnQTop->setIcon(QIcon(thm + "actions/22/go-top.svg"));
    ui->btnQUp->setIcon(QIcon(thm + "actions/22/go-up.svg"));
    ui->btnQBottom->setIcon(QIcon(thm + "actions/22/go-bottom.svg"));
    ui->btnQDown->setIcon(QIcon(thm + "actions/22/go-down.svg"));
    ui->buttonPause->setIcon(QIcon(thm + "actions/22/media-playback-pause.svg"));
    ui->buttonStop->setIcon(QIcon(thm + "actions/22/media-playback-stop.svg"));
    ui->labelVolume->setPixmap(QPixmap(thm + "actions/16/player-volume.svg"));
    ui->pushButtonTempoDn->setIcon(QIcon(thm + "actions/22/downindicator.svg"));
    ui->pushButtonTempoUp->setIcon(QIcon(thm + "actions/22/upindicator.svg"));
    ui->pushButtonKeyDn->setIcon(QIcon(thm + "actions/22/downindicator.svg"));
    ui->pushButtonKeyUp->setIcon(QIcon(thm + "actions/22/upindicator.svg"));
    ui->btnSfxStop->setIcon(QIcon(thm + "actions/22/media-playback-stop.svg"));
    ui->buttonBmPause->setIcon(QIcon(thm + "actions/22/media-playback-pause.svg"));
    ui->buttonBmStop->setIcon(QIcon(thm + "actions/22/media-playback-stop.svg"));
    ui->btnPlTop->setIcon(QIcon(thm + "actions/22/go-top.svg"));
    ui->btnPlUp->setIcon(QIcon(thm + "actions/22/go-up.svg"));
    ui->btnPlBottom->setIcon(QIcon(thm + "actions/22/go-bottom.svg"));
    ui->btnPlDown->setIcon(QIcon(thm + "actions/22/go-down.svg"));
    ui->labelVolumeBm->setPixmap(QPixmap(thm + "actions/16/player-volume.svg"));
    ui->buttonBmSearch->setIcon(QIcon(thm + "actions/22/edit-find.svg"));

    requestsDialog->updateIcons();
    treatAllSingersAsRegsChanged(m_settings.treatAllSingersAsRegs());
}

void MainWindow::applyModernWidgetStyle()
{
    setStyleSheet(R"(
        QMainWindow, QDialog {
            background: palette(window);
        }
        QTabWidget::pane {
            border: 1px solid rgba(127,127,127,0.28);
            border-radius: 8px;
            top: -1px;
        }
        QTabBar::tab {
            padding: 8px 14px;
            margin: 2px;
            border-radius: 6px;
            min-height: 22px;
        }
        QGroupBox {
            font-weight: 600;
            border: 1px solid rgba(127,127,127,0.24);
            border-radius: 8px;
            margin-top: 12px;
            padding-top: 10px;
        }
        QGroupBox::title {
            left: 10px;
            padding: 0 4px;
        }
        QPushButton {
            min-height: 28px;
            padding: 4px 10px;
            border-radius: 6px;
        }
        QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QFontComboBox {
            min-height: 28px;
            padding: 3px 8px;
            border-radius: 6px;
        }
        QTableView, QTreeView {
            alternate-background-color: rgba(127,127,127,0.05);
            gridline-color: rgba(127,127,127,0.10);
            border: 1px solid rgba(127,127,127,0.18);
            border-radius: 8px;
        }
        QHeaderView::section {
            padding: 6px 8px;
            border: 0;
            border-bottom: 1px solid rgba(127,127,127,0.18);
            background: rgba(127,127,127,0.08);
            font-weight: 600;
        }
        QLabel {
            padding: 1px 0;
        }
    )");
}

void MainWindow::refreshModeAwareLabels()
{
    const bool classicMode = m_settings.appMode() == Settings::ClassicMode;
    ui->menuKaraoke->setTitle(classicMode ? "Classic Karaoke" : "Karaoke");
    ui->actionIncoming_Requests->setText(classicMode ? "Classic Requests" : "Requests");
    ui->pushButtonIncomingRequests->setText(classicMode ? "Classic Requests" : "Requests");
    ui->pushButtonIncomingRequests->setToolTip(classicMode
        ? "Open the Classic requests window"
        : "Requests are handled through Local Mode mobile and admin surfaces");
    ui->gbxQueue->setTitle("Queue");
    ui->groupBox_3->setTitle(classicMode ? "Song Library" : "Library");
    ui->rotgroupBox_2->setTitle("Singers");
    ui->labelNoSinger->setText(classicMode
        ? "Select a singer to view their queue."
        : "Select a singer to review and adjust their queue.");
    ui->labelSingerHeader->setText("Singer");
    ui->labelArtistHeader->setText("Artist");
    ui->labelTitleHeader->setText("Title");
    m_labelAppMode.setText(QString("Mode: %1").arg(m_settings.appModeName()));
    ui->actionIncoming_Requests->setVisible(classicMode);
}

void MainWindow::setupShortcuts() {

    m_scutKSelectNextSinger.setKey(m_settings.loadShortcutKeySequence("kSelectNextSinger"));
    m_scutKSelectNextSinger.setContext(Qt::ApplicationShortcut);
    connect(&m_scutKSelectNextSinger, &QShortcut::activated, [&]() {
        okj::RotationSinger nextSinger;
        QString nextSongPath;
        int curSingerId{m_rotModel.currentSinger()};
        int curPos{m_rotModel.getSinger(curSingerId).position};
        if (curSingerId == -1)
            curPos = static_cast<int>(m_rotModel.singerCount() - 1);
        if (!findNextPlayableSinger(curPos, false, nextSinger, nextSongPath)) {
            QMessageBox::information(this, "Unable to select next", noSongsToPlayMessage());
            return;
        }
        ui->tableViewRotation->clearSelection();
        ui->tableViewRotation->selectRow(nextSinger.position);
    });

    m_scutKPlayNextUnsung.setKey(m_settings.loadShortcutKeySequence("kPlayNextUnsung"));
    m_scutKPlayNextUnsung.setContext(Qt::ApplicationShortcut);
    connect(&m_scutKPlayNextUnsung, &QShortcut::activated, [&]() {
        if (auto state = m_mediaBackendKar.state(); state == MediaBackend::PlayingState ||
                                                    state == MediaBackend::PausedState) {
            if (m_settings.showSongInterruptionWarning()) {
                QMessageBox msgBox(this);
                auto *cb = new QCheckBox("Show this warning in the future");
                cb->setChecked(m_settings.showSongInterruptionWarning());
                msgBox.setIcon(QMessageBox::Warning);
                msgBox.setText("Interrupt currently playing karaoke song?");
                msgBox.setInformativeText(
                        "There is currently a karaoke song playing.  If you continue, the current song will be stopped.  Are you sure?");
                QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
                msgBox.addButton(QMessageBox::Cancel);
                msgBox.setCheckBox(cb);
                connect(cb, &QCheckBox::toggled, &m_settings, &Settings::setShowSongInterruptionWarning);
                msgBox.exec();
                if (msgBox.clickedButton() != yesButton) {
                    return;
                }
            }
            m_mediaBackendKar.stop();
        }
        okj::RotationSinger nextSinger;
        QString nextSongPath;
        int curSingerId{m_rotModel.currentSinger()};
        int curPos{m_rotModel.getSinger(curSingerId).position};
        if (curSingerId == -1)
            curPos = static_cast<int>(m_rotModel.singerCount() - 1);
        if (!findNextPlayableSinger(curPos, false, nextSinger, nextSongPath)) {
            QMessageBox::information(this, "Unable to play next", noSongsToPlayMessage());
            return;
        }
        m_curSinger = nextSinger.name;
        m_curArtist = nextSinger.nextSongArtist();
        m_curTitle = nextSinger.nextSongTitle();

        if (!play(nextSongPath))
            return;
        if (m_settings.treatAllSingersAsRegs() || nextSinger.regular) {
            m_historySongsModel.saveSong(
                    nextSinger.name,
                    nextSongPath,
                    m_curArtist,
                    m_curTitle,
                    nextSinger.nextSongSongId(),
                    nextSinger.nextSongKeyChg()
            );
        }
        m_karaokeSongsModel.updateSongHistory(m_karaokeSongsModel.getIdForPath(nextSongPath));
        m_mediaBackendKar.setPitchShift(nextSinger.nextSongKeyChg());
        m_qModel.setPlayed(nextSinger.nextSongQueueId());
        m_rotModel.setCurrentSinger(nextSinger.id);
        m_rotDelegate.setCurrentSinger(nextSinger.id);
        if (m_settings.rotationAltSortOrder()) {
            auto curSingerPos = nextSinger.position;
            m_curSingerOriginalPosition = curSingerPos;
            if (curSingerPos != 0)
                m_rotModel.singerMove(curSingerPos, 0);
        }
        ui->labelArtist->setText(m_curArtist);
        ui->labelTitle->setText(m_curTitle);
        ui->labelSinger->setText(nextSinger.name);
        ui->tableViewRotation->clearSelection();
        ui->tableViewRotation->selectRow(m_rotModel.getSinger(m_rotModel.currentSinger()).position);
    });

    m_scutAddSinger.setKey(m_settings.loadShortcutKeySequence("addSinger"));
    m_scutAddSinger.setContext(Qt::ApplicationShortcut);
    connect(&m_scutAddSinger, &QShortcut::activated, this, &MainWindow::showAddSingerDialog);

    m_scutBFfwd.setKey(m_settings.loadShortcutKeySequence("bFfwd"));
    m_scutBFfwd.setContext(Qt::ApplicationShortcut);
    connect(&m_scutBFfwd, &QShortcut::activated, [&]() {
        auto mediaState = m_mediaBackendBm.state();
        if (mediaState == MediaBackend::PlayingState || mediaState == MediaBackend::PausedState) {
            auto curPos = m_mediaBackendBm.position();
            auto duration = m_mediaBackendBm.duration();
            if (curPos + 5000 < duration)
                m_mediaBackendBm.setPosition(curPos + 5000);
        }
    });

    m_scutBPause.setKey(m_settings.loadShortcutKeySequence("bPause"));
    m_scutBPause.setContext(Qt::ApplicationShortcut);
    connect(&m_scutBPause, &QShortcut::activated, [&]() {
        auto mediaState = m_mediaBackendBm.state();
        if (mediaState == MediaBackend::PlayingState) {
            m_mediaBackendBm.pause();
            ui->buttonBmPause->setChecked(true);
        } else if (mediaState == MediaBackend::PausedState) {
            m_mediaBackendBm.play();
            ui->buttonBmPause->setChecked(false);
        }
    });

    m_scutBRestartSong.setKey(m_settings.loadShortcutKeySequence("bRestartSong"));
    m_scutBRestartSong.setContext(Qt::ApplicationShortcut);
    connect(&m_scutBRestartSong, &QShortcut::activated, [&]() {
        auto mediaState = m_mediaBackendBm.state();
        if (mediaState == MediaBackend::PlayingState || mediaState == MediaBackend::PausedState) {
            m_mediaBackendBm.setPosition(0);
        }
    });
    m_scutBRwnd.setKey(m_settings.loadShortcutKeySequence("bRwnd"));
    m_scutBRwnd.setContext(Qt::ApplicationShortcut);
    connect(&m_scutBRwnd, &QShortcut::activated, [&]() {
        auto mediaState = m_mediaBackendBm.state();
        if (mediaState == MediaBackend::PlayingState || mediaState == MediaBackend::PausedState) {
            auto curPos = m_mediaBackendBm.position();
            if (curPos - 5000 > 0)
                m_mediaBackendBm.setPosition(curPos - 5000);
            else
                m_mediaBackendBm.setPosition(0);
        }
    });

    m_scutBStop.setKey(m_settings.loadShortcutKeySequence("bStop"));
    m_scutBStop.setContext(Qt::ApplicationShortcut);
    connect(&m_scutBStop, &QShortcut::activated, [&]() {
        m_mediaBackendBm.stop();
    });

    m_scutBVolDn.setKey(m_settings.loadShortcutKeySequence("bVolDn"));
    m_scutBVolDn.setContext(Qt::ApplicationShortcut);
    connect(&m_scutBVolDn, &QShortcut::activated, [&]() {
        if (int curVol = m_mediaBackendBm.getVolume(); curVol > 0)
            m_mediaBackendBm.setVolume(curVol - 1);
    });

    m_scutBVolMute.setKey(m_settings.loadShortcutKeySequence("bVolMute"));
    m_scutBVolMute.setContext(Qt::ApplicationShortcut);
    connect(&m_scutBVolMute, &QShortcut::activated, [&]() {
        m_mediaBackendBm.setMuted(!m_mediaBackendBm.isMuted());
    });

    m_scutBVolUp.setKey(m_settings.loadShortcutKeySequence("bVolUp"));
    m_scutBVolUp.setContext(Qt::ApplicationShortcut);
    connect(&m_scutBVolUp, &QShortcut::activated, [&]() {
        if (int curVol = m_mediaBackendBm.getVolume(); curVol < 100)
            m_mediaBackendBm.setVolume(curVol + 1);
    });

    m_scutJumpToSearch.setKey(m_settings.loadShortcutKeySequence("jumpToSearch"));
    m_scutJumpToSearch.setContext(Qt::ApplicationShortcut);
    connect(&m_scutJumpToSearch, &QShortcut::activated, [&]() {
        activateWindow();
        if (!hasFocus() && !ui->lineEdit->hasFocus())
            setFocus();
        if (ui->lineEdit->hasFocus())
            ui->lineEdit->clear();
        else
            ui->lineEdit->setFocus();
    });

    m_scutKFfwd.setKey(m_settings.loadShortcutKeySequence("kFfwd"));
    m_scutKFfwd.setContext(Qt::ApplicationShortcut);
    connect(&m_scutKFfwd, &QShortcut::activated, [&]() {
        if (auto state = m_mediaBackendKar.state(); state == MediaBackend::PlayingState ||
                                                    state == MediaBackend::PausedState) {
            if (auto curPos = m_mediaBackendKar.position(); curPos + 5000 < m_mediaBackendKar.duration())
                m_mediaBackendKar.setPosition(curPos + 5000);
        }
    });

    m_scutKPause.setKey(m_settings.loadShortcutKeySequence("kPause"));
    m_scutKPause.setContext(Qt::ApplicationShortcut);
    connect(&m_scutKPause, &QShortcut::activated, this, &MainWindow::buttonPauseClicked);

    m_scutKRestartSong.setKey(m_settings.loadShortcutKeySequence("kRestartSong"));
    m_scutKRestartSong.setContext(Qt::ApplicationShortcut);
    connect(&m_scutKRestartSong, &QShortcut::activated, [&]() {
        if (auto state = m_mediaBackendKar.state(); state == MediaBackend::PlayingState ||
                                                    state == MediaBackend::PausedState)
            m_mediaBackendKar.setPosition(0);
    });

    m_scutKRwnd.setKey(m_settings.loadShortcutKeySequence("kRwnd"));
    m_scutKRwnd.setContext(Qt::ApplicationShortcut);
    connect(&m_scutKRwnd, &QShortcut::activated, [&]() {
        if (auto state = m_mediaBackendKar.state(); state == MediaBackend::PlayingState ||
                                                    state == MediaBackend::PausedState) {

            if (auto curPos = m_mediaBackendKar.position(); curPos - 5000 > 0)
                m_mediaBackendKar.setPosition(curPos - 5000);
            else
                m_mediaBackendKar.setPosition(0);
        }
    });

    m_scutKStop.setKey(m_settings.loadShortcutKeySequence("kStop"));
    m_scutKStop.setContext(Qt::ApplicationShortcut);
    connect(&m_scutKStop, &QShortcut::activated, [&]() {
        m_mediaBackendKar.stop();
    });

    m_scutKVolDn.setKey(m_settings.loadShortcutKeySequence("kVolDn"));
    m_scutKVolDn.setContext(Qt::ApplicationShortcut);
    connect(&m_scutKVolDn, &QShortcut::activated, [&]() {
        int curVol = m_mediaBackendKar.getVolume();
        if (curVol > 0)
            m_mediaBackendKar.setVolume(curVol - 1);
    });

    m_scutKVolMute.setKey(m_settings.loadShortcutKeySequence("kVolMute"));
    m_scutKVolMute.setContext(Qt::ApplicationShortcut);
    connect(&m_scutKVolMute, &QShortcut::activated, [&]() {
        m_mediaBackendKar.setMuted(!m_mediaBackendKar.isMuted());
    });

    m_scutKVolUp.setKey(m_settings.loadShortcutKeySequence("kVolUp"));
    m_scutKVolUp.setContext(Qt::ApplicationShortcut);
    connect(&m_scutKVolUp, &QShortcut::activated, [&]() {
        if (int curVol = m_mediaBackendKar.getVolume(); curVol < 100)
            m_mediaBackendKar.setVolume(curVol + 1);
    });

    m_scutLoadRegularSinger.setKey(m_settings.loadShortcutKeySequence("loadRegularSinger"));
    m_scutLoadRegularSinger.setContext(Qt::ApplicationShortcut);
    connect(&m_scutLoadRegularSinger, &QShortcut::activated, &m_dlgRegularSingers,
            &DlgRegularSingers::toggleVisibility);

    m_scutToggleSingerWindow.setKey(m_settings.loadShortcutKeySequence("toggleSingerWindow"));
    m_scutToggleSingerWindow.setContext(Qt::ApplicationShortcut);
    connect(&m_scutToggleSingerWindow, &QShortcut::activated, [&]() {
        cdgWindow->setVisible(!cdgWindow->isVisible());
    });

    m_scutRequests.setKey(m_settings.loadShortcutKeySequence("showIncomingRequests"));
    m_scutRequests.setContext(Qt::ApplicationShortcut);
    connect(&m_scutRequests, &QShortcut::activated, requestsDialog.get(), &DlgRequests::show);

    m_scutDeleteSinger.setParent(ui->tableViewRotation);
    m_scutDeleteSinger.setKey(QKeySequence::Delete);
    m_scutDeleteSinger.setContext(Qt::WidgetShortcut);
    connect(&m_scutDeleteSinger, &QShortcut::activated, [&]() {
        auto indexes = ui->tableViewRotation->selectionModel()->selectedRows(0);
        std::vector<int> singerIds;
        std::for_each(indexes.begin(), indexes.end(), [&](auto index) {
            singerIds.emplace_back(index.data(Qt::UserRole).toInt());
        });
        if (singerIds.empty())
            return;
        if (m_settings.showSingerRemovalWarning()) {
            QMessageBox msgBox(this);
            auto *cb = new QCheckBox("Show this warning in the future");
            cb->setChecked(m_settings.showSingerRemovalWarning());
            msgBox.setIcon(QMessageBox::Warning);
            if (singerIds.size() == 1) {
                msgBox.setText("Are you sure you want to remove this singer?");
                msgBox.setInformativeText(
                        "Unless this singer is a tracked regular, you will be unable retrieve any queue data for this singer once they are deleted.");
            } else {
                msgBox.setText("Are you sure you want to remove these singers?");
                msgBox.setInformativeText(
                        "Unless these singers are tracked regulars, you will be unable retrieve any queue data for them once they are deleted.");
            }
            QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
            msgBox.addButton(QMessageBox::Cancel);
            msgBox.setCheckBox(cb);
            connect(cb, &QCheckBox::toggled, &m_settings, &Settings::setShowSingerRemovalWarning);
            msgBox.exec();
            if (msgBox.clickedButton() != yesButton) {
                return;
            }
        }

        m_qModel.loadSinger(-1);
        std::for_each(singerIds.begin(), singerIds.end(), [&](auto singerId) {
            if (m_rotModel.currentSinger() == singerId) {
                m_rotModel.setCurrentSinger(-1);
                m_rotDelegate.setCurrentSinger(-1);
            }
            m_rotModel.singerDelete(singerId);
        });
        ui->tableViewRotation->clearSelection();
        ui->tableViewQueue->clearSelection();
    });

    m_scutDeleteSong.setParent(ui->tableViewQueue);
    m_scutDeleteSong.setKey(QKeySequence::Delete);
    m_scutDeleteSong.setContext(Qt::WidgetShortcut);
    connect(&m_scutDeleteSong, &QShortcut::activated, [&]() {
        auto indexes = ui->tableViewQueue->selectionModel()->selectedRows(0);
        bool containsUnplayed{false};
        std::vector<int> songIds;
        std::for_each(indexes.begin(), indexes.end(), [&](auto index) {
            songIds.emplace_back(index.data().toInt());
            if (!m_qModel.getPlayed(index.data().toInt()))
                containsUnplayed = true;
        });
        if ((m_settings.showQueueRemovalWarning()) && containsUnplayed) {
            QMessageBox msgBox(this);
            auto *cb = new QCheckBox("Show this warning in the future");
            cb->setChecked(m_settings.showQueueRemovalWarning());
            msgBox.setIcon(QMessageBox::Warning);
            msgBox.setText("Removing un-played song from queue");
            msgBox.setInformativeText("This song has not been played yet, are you sure you want to remove it?");
            QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
            msgBox.addButton(QMessageBox::Cancel);
            msgBox.setCheckBox(cb);
            connect(cb, &QCheckBox::toggled, &m_settings, &Settings::setShowQueueRemovalWarning);
            msgBox.exec();
            if (msgBox.clickedButton() != yesButton)
                return;
        }
        std::for_each(songIds.begin(), songIds.end(), [&](auto songId) {
            m_qModel.remove(songId);
        });
    });

    m_scutDeletePlSong.setParent(ui->tableViewBmPlaylist);
    m_scutDeleteSong.setKey(QKeySequence::Delete);
    m_scutDeleteSong.setContext(Qt::WidgetShortcut);
    connect(&m_scutDeletePlSong, &QShortcut::activated, [&]() {
        auto rows = ui->tableViewBmPlaylist->selectionModel()->selectedRows(0);
        std::vector<int> positions;
        bool curPlayingSelected{false};
        std::for_each(rows.begin(), rows.end(), [&](auto index) {
            positions.emplace_back(index.row());
            if (m_tableModelPlaylistSongs.isCurrentlyPlayingSong(index.data(Qt::UserRole).toInt()))
                curPlayingSelected = true;
        });
        auto state = m_mediaBackendBm.state();
        if (curPlayingSelected && (state == MediaBackend::PlayingState || state == MediaBackend::PausedState)) {
            QMessageBox msgBox;
            msgBox.setWindowTitle("Unable to remove");
            msgBox.setText("The playlist song you are trying to remove is currently playing and can not be removed.");
            msgBox.exec();
            return;
        }
        std::sort(positions.begin(), positions.end());
        std::reverse(positions.begin(), positions.end());
        std::for_each(positions.begin(), positions.end(), [&](auto position) {
            m_tableModelPlaylistSongs.deleteSong(position);
        });
        if (curPlayingSelected) {
            m_tableModelPlaylistSongs.setCurrentPosition(-1);
        }
        m_tableModelPlaylistSongs.savePlaylistChanges();
        if (state != MediaBackend::PlayingState && state != MediaBackend::PausedState)
            return;
        if (ui->checkBoxBmBreak->isChecked())
            ui->labelBmNext->setText("None - Breaking after current song");
        else {
            auto nextSong = m_tableModelPlaylistSongs.getNextPlSong();
            if (nextSong.has_value())
                ui->labelBmNext->setText(nextSong->get().artist + " - " + nextSong->get().title);
            else
                ui->labelBmNext->setText("None - Breaking after current song");
        }
    });

}

void MainWindow::shortcutsUpdated() {
    m_scutKSelectNextSinger.setKey(m_settings.loadShortcutKeySequence("kSelectNextSinger"));
    m_scutKPlayNextUnsung.setKey(m_settings.loadShortcutKeySequence("kPlayNextUnsung"));
    m_scutAddSinger.setKey(m_settings.loadShortcutKeySequence("addSinger"));
    m_scutBFfwd.setKey(m_settings.loadShortcutKeySequence("bFfwd"));
    m_scutBPause.setKey(m_settings.loadShortcutKeySequence("bPause"));
    m_scutBRestartSong.setKey(m_settings.loadShortcutKeySequence("bRestartSong"));
    m_scutBRwnd.setKey(m_settings.loadShortcutKeySequence("bRwnd"));
    m_scutBStop.setKey(m_settings.loadShortcutKeySequence("bStop"));
    m_scutBVolDn.setKey(m_settings.loadShortcutKeySequence("bVolDn"));
    m_scutBVolMute.setKey(m_settings.loadShortcutKeySequence("bVolMute"));
    m_scutBVolUp.setKey(m_settings.loadShortcutKeySequence("bVolUp"));
    m_scutJumpToSearch.setKey(m_settings.loadShortcutKeySequence("jumpToSearch"));
    m_scutKFfwd.setKey(m_settings.loadShortcutKeySequence("kFfwd"));
    m_scutKPause.setKey(m_settings.loadShortcutKeySequence("kPause"));
    m_scutKRestartSong.setKey(m_settings.loadShortcutKeySequence("kRestartSong"));
    m_scutKRwnd.setKey(m_settings.loadShortcutKeySequence("kRwnd"));
    m_scutKStop.setKey(m_settings.loadShortcutKeySequence("kStop"));
    m_scutKVolDn.setKey(m_settings.loadShortcutKeySequence("kVolDn"));
    m_scutKVolMute.setKey(m_settings.loadShortcutKeySequence("kVolMute"));
    m_scutKVolUp.setKey(m_settings.loadShortcutKeySequence("kVolUp"));
    m_scutLoadRegularSinger.setKey(m_settings.loadShortcutKeySequence("loadRegularSinger"));
    m_scutRequests.setKey(m_settings.loadShortcutKeySequence("showIncomingRequests"));
    m_scutToggleSingerWindow.setKey(m_settings.loadShortcutKeySequence("toggleSingerWindow"));
}

void MainWindow::treatAllSingersAsRegsChanged(bool enabled) {
    if (enabled) {
        ui->tableViewRotation->hideColumn(TableModelRotation::COL_REGULAR);
        if (ui->tabWidgetQueue->count() == 1)
            ui->tabWidgetQueue->addTab(m_historyTabWidget, "History");
    } else {
        ui->tableViewRotation->showColumn(TableModelRotation::COL_REGULAR);
        int curSelSingerId{-1};
        if (ui->tableViewRotation->selectionModel()->selectedRows().count() > 1) {
            curSelSingerId = ui->tableViewRotation->selectionModel()->selectedRows(0).at(
                    TableModelRotation::COL_ID).data(Qt::UserRole).toInt();
        }
        if (!m_rotModel.getSinger(curSelSingerId).regular && ui->tabWidgetQueue->count() == 2)
            ui->tabWidgetQueue->removeTab(1);
    }
    autosizeRotationCols();
}

MainWindow::MainWindow(QWidget *parent) :
        QMainWindow(parent),
        ui(new Ui::MainWindow),
        rng(std::mt19937_64(std::chrono::system_clock::now().time_since_epoch().count())){
    m_logger = spdlog::get("logger");
#ifdef _MSC_VER
    timeBeginPeriod(1);
#endif
    QCoreApplication::setOrganizationName("OpenKJ");
    QCoreApplication::setOrganizationDomain("OpenKJ.org");
    QCoreApplication::setApplicationName("OpenKJ");
    ui->setupUi(this);
    applyModernWidgetStyle();
    refreshModeAwareLabels();
    setMouseTracking(true);
    m_songShop = std::make_unique<SongShop>(this);
    m_lazyDurationUpdater = std::make_unique<LazyDurationUpdateController>(this);
    m_lazyGainUpdater = std::make_unique<LazyGainUpdateController>(this);
    // Wired here rather than in setupConnections(), which runs after the first
    // getGains() call and would miss its initial progress report.
    connectGainUpdater();
    ui->tableViewBmPlaylist->setMouseTracking(true);
    m_historyTabWidget = ui->tabWidgetQueue->widget(1);
    ui->actionShow_Debug_Log->setChecked(m_settings.logShow());
#ifdef Q_OS_WIN
    ui->sliderBmPosition->setMaximumHeight(12);
    ui->sliderBmVolume->setMaximumWidth(12);
    ui->sliderProgress->setMaximumHeight(12);
#endif
    QDir okjDataDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
    if (!okjDataDir.exists()) {
        okjDataDir.mkpath(okjDataDir.absolutePath());
    }
    dbInit(okjDataDir);
    ui->videoPreviewBm->hide();
    ui->pushButtonKeyDn->setEnabled(false);
    ui->pushButtonKeyUp->setEnabled(false);
    ui->pushButtonTempoDn->setEnabled(false);
    ui->pushButtonTempoUp->setEnabled(false);
    m_karaokeSongsModel.loadData();
    m_rotModel.loadData();
    ui->comboBoxHistoryDblClick->addItems(QStringList{"Adds to queue", "Plays song"});
    ui->tabWidgetQueue->setCurrentIndex(0);
    ui->tableViewHistory->setModel(&m_historySongsModel);
    ui->tableViewHistory->hideColumn(0);
    ui->tableViewHistory->hideColumn(1);
    ui->tableViewHistory->hideColumn(2);
    ui->tableViewHistory->sortByColumn(3, Qt::AscendingOrder);
    ui->tableViewHistory->resizeColumnsToContents();
    ui->comboBoxSearchType->addItems({QString("All"), QString("Artist"), QString("Title")});
    ui->tableViewDB->hideColumn(TableModelKaraokeSongs::COL_ID);
    ui->tableViewDB->hideColumn(TableModelKaraokeSongs::COL_FILENAME);
    ui->tableViewRotation->setModel(&m_rotModel);
    ui->tableViewRotation->setItemDelegate(&m_rotDelegate);
    ui->tableViewRotation->hideColumn(TableModelRotation::COL_ADDTS);
    ui->tableViewRotation->hideColumn(TableModelRotation::COL_POSITION);
    if (m_settings.treatAllSingersAsRegs())
        ui->tableViewRotation->hideColumn(TableModelRotation::COL_REGULAR);
    if (m_settings.rotationShowNextSong()) {
        ui->tableViewRotation->horizontalHeader()->setSectionResizeMode(TableModelRotation::COL_NAME,
                                                                        QHeaderView::Interactive);
        ui->tableViewRotation->horizontalHeader()->setSectionResizeMode(TableModelRotation::COL_NEXT_SONG,
                                                                        QHeaderView::Stretch);
    } else {
        ui->tableViewRotation->horizontalHeader()->setSectionResizeMode(TableModelRotation::COL_NAME,
                                                                        QHeaderView::Stretch);
        ui->tableViewRotation->hideColumn(TableModelRotation::COL_NEXT_SONG);
    }
    ui->tableViewRotation->horizontalHeader()->setSectionResizeMode(TableModelRotation::COL_ID,
                                                                    QHeaderView::ResizeToContents);
    ui->tableViewRotation->horizontalHeader()->setSectionResizeMode(TableModelRotation::COL_DELETE,
                                                                    QHeaderView::ResizeToContents);
    ui->tableViewRotation->horizontalHeader()->setSectionResizeMode(TableModelRotation::COL_REGULAR,
                                                                    QHeaderView::ResizeToContents);
    ui->tableViewQueue->setModel(&m_qModel);
    ui->tableViewQueue->setItemDelegate(&m_qDelegate);
    ui->tableViewQueue->viewport()->installEventFilter(new TableViewToolTipFilter(ui->tableViewQueue));
    ui->labelNoSinger->setVisible(true);
    ui->tabWidgetQueue->setVisible(false);
    m_mediaTempDir = std::make_unique<QTemporaryDir>();
    dbDialog = std::make_unique<DlgDatabase>(m_karaokeSongsModel, this);
    dlgKeyChange = std::make_unique<DlgKeyChange>(&m_qModel, this);
    requestsDialog = std::make_unique<DlgRequests>(m_rotModel, m_songbookApi, m_karaokeSongsModel);
    requestsDialog->setModal(false);
    dlgSongShop = std::make_unique<DlgSongShop>(m_songShop);
    dlgSongShop->setModal(false);
    ui->tableViewDB->setModel(&m_karaokeSongsModel);
    ui->tableViewDB->viewport()->installEventFilter(new TableViewToolTipFilter(ui->tableViewDB));
    if (!MediaBackend::canPitchShift()) {
        ui->spinBoxKey->hide();
        ui->lblKey->hide();
        ui->tableViewQueue->hideColumn(7);
    }
    if (!MediaBackend::canChangeTempo()) {
        ui->spinBoxTempo->hide();
        ui->lblTempo->hide();
    }
    ui->videoPreview->setFillOnPaint(true);
    cdgWindow = std::make_unique<DlgCdg>(m_mediaBackendKar, m_mediaBackendBm, nullptr, Qt::Window);
    // Parented to nothing, like the CDG window: it belongs on a different screen and
    // must not be dragged around by, or stacked on top of, the main window.
    m_dlgQueueDisplay = std::make_unique<DlgQueueDisplay>(m_rotModel, nullptr);
    ui->tableViewDB->hideColumn(TableModelKaraokeSongs::COL_ID);
    ui->tableViewDB->hideColumn(TableModelKaraokeSongs::COL_FILENAME);
    // Only worth screen space when loudness leveling is actually on.
    ui->tableViewDB->setColumnHidden(TableModelKaraokeSongs::COL_GAIN, !m_settings.karaokeNormalizeLoudness());
    ui->tableViewQueue->hideColumn(TableModelQueueSongs::COL_ID);
    ui->tableViewQueue->hideColumn(TableModelQueueSongs::COL_DBSONGID);
    if (!MediaBackend::canPitchShift()) {
        ui->tableViewQueue->hideColumn(TableModelQueueSongs::COL_KEY);
    }
    m_rotModel.setHeaderData(0, Qt::Horizontal, "");
    m_rotModel.setHeaderData(1, Qt::Horizontal, "Singer");
    m_rotModel.setHeaderData(3, Qt::Horizontal, "");
    m_rotModel.setHeaderData(4, Qt::Horizontal, "");
    m_logger->info("{} Adding singer count to status bar", m_loggingPrefix);
    m_labelAppMode.setContentsMargins(4, 4, 4, 4);
    m_labelSingerCount.setContentsMargins(4, 4, 4, 4);
    m_labelRotationDuration.setContentsMargins(4, 4, 4, 4);
    m_labelGainProgress.setContentsMargins(4, 4, 4, 4);
    m_labelGainProgress.setToolTip("Progress of background loudness analysis. Only songs that have been\n"
                                   "analyzed get leveled against the rest of the library.");
    ui->statusBar->addPermanentWidget(&m_labelAppMode);
    ui->statusBar->addWidget(&m_labelSingerCount);
    ui->statusBar->addWidget(&m_labelRotationDuration);
    ui->statusBar->addWidget(&m_labelGainProgress);
    // After addWidget(), which shows what it is given. Nothing to report until the
    // first progress update arrives.
    m_labelGainProgress.hide();
    m_tableModelPlaylists = std::make_unique<QSqlTableModel>(this, m_database);
    m_tableModelPlaylists->setTable("bmplaylists");
    m_tableModelPlaylists->sort(2, Qt::AscendingOrder);
    bmDbDialog = std::make_unique<BmDbDialog>(this);
    ui->comboBoxBmPlaylists->setModel(m_tableModelPlaylists.get());
    ui->comboBoxBmPlaylists->setModelColumn(1);
    if (m_tableModelPlaylists->rowCount() == 0) {
        bmAddPlaylist("Default");
        ui->comboBoxBmPlaylists->setCurrentIndex(0);
    }
    ui->tableViewBmDb->setModel(&m_tableModelBreakSongs);
    m_tableModelBreakSongs.loadDatabase();
    ui->tableViewBmDb->viewport()->installEventFilter(new TableViewToolTipFilter(ui->tableViewBmDb));
    ui->tableViewBmPlaylist->setModel(&m_tableModelPlaylistSongs);
    ui->tableViewBmPlaylist->viewport()->installEventFilter(new TableViewToolTipFilter(ui->tableViewBmPlaylist));
    ui->tableViewBmPlaylist->setItemDelegate(&m_itemDelegatePlSongs);
    ui->tableViewBmDb->setColumnHidden(TableModelBreakSongs::COL_ID, true);
    ui->tableViewBmPlaylist->setColumnHidden(TableModelPlaylistSongs::COL_POSITION, true);
    m_updateChecker = std::make_unique<UpdateChecker>(this);
    m_updateChecker->checkForUpdates();
    m_timerButtonFlash.start(1000);
    m_logger->info("{} Initial UI setup complete", m_loggingPrefix);
    QApplication::processEvents();
    appFontChanged(m_settings.applicationFont());
    QTimer::singleShot(500, this, [this]() {
        autosizeViews();
        autosizeBmViews();
    });
    m_dlgRegularSingers.regularsChanged();
    m_dlgRegularSingers.setModal(false);
    m_dlgRegularSingers.setEmbeddedApi(&m_embeddedApi);
    updateRotationDuration();
    if (m_settings.dbLazyLoadDurations())
        m_lazyDurationUpdater->getDurations();
    if (m_settings.karaokeNormalizeLoudness())
        m_lazyGainUpdater->getGains();
    ui->labelVolume->setPixmap(QIcon::fromTheme("player-volume").pixmap(QSize(22, 22)));
    ui->labelVolumeBm->setPixmap(QIcon::fromTheme("player-volume").pixmap(QSize(22, 22)));
    updateIcons();

    std::vector<QWidget *> videoWidgets{cdgWindow->getVideoDisplay(), ui->videoPreview};
    m_mediaBackendBm.setVideoOutputWidgets({cdgWindow->getVideoDisplayBm(), ui->videoPreviewBm});
    m_mediaBackendKar.setVideoOutputWidgets(videoWidgets);
    m_settings.setStartupOk(true);
    m_mediaBackendBm.stop(true);

    loadSettings();
    setupShortcuts();
    setupConnections();

    connect(&m_embeddedApi, &OpenKJEmbeddedApi::songSubmitted, this, &MainWindow::startAutoPlayIfIdle);
    // A download finishing can make a singer playable who was passed over a moment ago.
    // If every singer was skipped for that reason the rotation has already given up, so
    // without this the show would sit idle until the KJ noticed and started it by hand.
    connect(&m_youtubeFetcher, &YoutubeFetcher::fetchFinished, this,
            [this](const QString &, int, bool ok, const QString &) {
                if (!ok)
                    return;
                // The fetcher has just cleared this song's stored gain, so put it back
                // in front of the loudness analyzer now that there is a file to read.
                // Downloads vary wildly in level and are the songs most in need of it.
                prioritizeGainAnalysisForQueue();
                startAutoPlayIfIdle();
            });
    connect(&m_embeddedApi, &OpenKJEmbeddedApi::pitchChangeRequested, this, &MainWindow::applyApiPitchChange);
    // Queued so the stop - which fades, and pumps the event loop while it does - runs
    // after the HTTP response has gone back out, rather than re-entering the socket
    // handler that is still on the stack.
    connect(&m_embeddedApi, &OpenKJEmbeddedApi::songSkipRequested, this, &MainWindow::skipCurrentSongViaApi,
            Qt::QueuedConnection);
    connect(&m_embeddedApi, &OpenKJEmbeddedApi::cheerReceived, this,
            [this](const QString &reaction, const int count, const int songTotal) {
                cdgWindow->showCheers(reaction, count, songTotal);
            });
    connect(&m_mediaBackendKar, &MediaBackend::stateChanged, &m_embeddedApi,
            [this](const MediaBackend::State state) {
                m_embeddedApi.setKaraokePlaying(state == MediaBackend::PlayingState ||
                                                state == MediaBackend::PausedState);
            });
    connect(&m_mediaBackendKar, &MediaBackend::pitchChanged, &m_embeddedApi, &OpenKJEmbeddedApi::setLivePitch);
    connect(&m_mediaBackendKar, &MediaBackend::pitchChanged, this, &MainWindow::karaokeMediaBackend_pitchChanged);

    if (m_settings.appMode() == Settings::LocalMode && m_settings.embeddedApiEnabled()) {
        const QHostAddress bindAddress(m_settings.embeddedApiBindAddress());
        if (!m_embeddedApi.start(static_cast<quint16>(m_settings.embeddedApiPort()), bindAddress)) {
            m_logger->error("{} Failed to start embedded API server on {}:{}",
                            m_loggingPrefix,
                            m_settings.embeddedApiBindAddress().toStdString(),
                            m_settings.embeddedApiPort());
        } else {
            m_logger->info("{} Embedded API server listening on {}:{}",
                           m_loggingPrefix,
                           m_settings.embeddedApiBindAddress().toStdString(),
                           m_settings.embeddedApiPort());
        }
        // Probes yt-dlp and picks up anything a previous run left unfinished. Both are
        // asynchronous - nothing here delays getting the window on screen.
        m_youtubeFetcher.start();
    }

    m_timerSlowUiUpdate.start(10000);
}

void MainWindow::loadSettings() {
    refreshModeAwareLabels();
    if (m_settings.theme() != 0) {
        ui->pushButtonIncomingRequests->setStyleSheet("");
        update();
    }
    ui->sliderBmVolume->setValue(m_settings.bmVolume());
    m_mediaBackendBm.setVolume(m_settings.bmVolume());
    ui->sliderVolume->setValue(m_settings.audioVolume());
    m_mediaBackendKar.setVolume(m_settings.audioVolume());
    m_logger->debug("{} Initial volumes - K: {} - BM {}", m_loggingPrefix, m_settings.audioVolume(), m_settings.bmVolume());
    ui->comboBoxHistoryDblClick->setCurrentIndex(m_settings.historyDblClickAction());
    if (m_settings.rotationShowNextSong())
        m_settings.restoreColumnWidths(ui->tableViewRotation);
    // CDG window geometry is restored in DlgCdg::showEvent() — once for windowed mode,
    // and skipped for fullscreen mode to avoid a visible windowed flash before going fullscreen.
    m_mediaBackendKar.setUseFader(m_settings.audioUseFader());
    m_mediaBackendKar.setUseSilenceDetection(m_settings.audioDetectSilence());
    m_mediaBackendBm.setUseFader(m_settings.audioUseFaderBm());
    m_mediaBackendBm.setUseSilenceDetection(m_settings.audioDetectSilenceBm());
    m_mediaBackendKar.setDownmix(m_settings.audioDownmix());
    m_mediaBackendBm.setDownmix(m_settings.audioDownmixBm());
    m_settings.restoreWindowState(requestsDialog.get());
    m_settings.restoreWindowState(dbDialog.get());
    m_settings.restoreSplitterState(ui->splitter);
    m_settings.restoreSplitterState(ui->splitter_2);
    m_settings.restoreSplitterState(ui->splitterBm);
    m_settings.restoreWindowState(dlgSongShop.get());
    m_bmCurrentPlaylist = m_settings.bmPlaylistIndex();
    ui->comboBoxBmPlaylists->setCurrentIndex(m_settings.bmPlaylistIndex());
    ui->actionDisplay_Filenames->setChecked(m_settings.bmShowFilenames());
    ui->actionDisplay_Metadata->setChecked(m_settings.bmShowMetadata());
    actionDisplayFilenamesToggled(m_settings.bmShowFilenames());
    actionDisplayMetadataToggled(m_settings.bmShowMetadata());
    m_settings.restoreSplitterState(ui->splitterBm);
    m_settings.restoreSplitterState(ui->splitter_3);
    if (m_settings.mplxMode() == Multiplex_Normal)
        pushButtonMplxBothToggled(true);
    else if (m_settings.mplxMode() == Multiplex_LeftChannel)
        pushButtonMplxLeftToggled(true);
    else if (m_settings.mplxMode() == Multiplex_RightChannel)
        pushButtonMplxRightToggled(true);
    ui->actionAutoplay_mode->setChecked(m_settings.karaokeAutoAdvance());
    m_mediaBackendKar.setEnforceAspectRatio(m_settings.enforceAspectRatio());
    m_mediaBackendBm.setEnforceAspectRatio(m_settings.enforceAspectRatio());
    m_mediaBackendKar.setEqBypass(m_settings.eqKBypass());
    m_mediaBackendBm.setEqBypass(m_settings.eqBBypass());
    for (int band = 0; band < 10; band++) {
        m_mediaBackendKar.setEqLevel(band, m_settings.getEqKLevel(band));
        m_mediaBackendBm.setEqLevel(band, m_settings.getEqBLevel(band));
    }
    ui->pushButtonIncomingRequests->setVisible(m_settings.appMode() == Settings::ClassicMode && m_settings.requestServerEnabled());
    ui->btnToggleCdgWindow->setChecked(m_settings.showCdgWindow());
    ui->groupBoxNowPlaying->setVisible(m_settings.showMainWindowNowPlaying());
    ui->groupBoxSoundClips->setVisible(m_settings.showMainWindowSoundClips());
    if (m_settings.showMainWindowSoundClips()) {
        ui->groupBoxSoundClips->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui->scrollAreaSoundClips->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui->scrollAreaWidgetContents->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui->verticalSpacerRtPanel->changeSize(0, 20, QSizePolicy::Ignored, QSizePolicy::Ignored);
        ui->groupBoxSoundClips->setVisible(true);
    } else {
        ui->groupBoxSoundClips->setVisible(false);
        ui->groupBoxSoundClips->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
        ui->verticalSpacerRtPanel->changeSize(0, 20, QSizePolicy::Ignored, QSizePolicy::Expanding);
    }
    SfxEntryList list = m_settings.getSfxEntries();
    foreach (SfxEntry entry, list) {
        addSfxButton(entry.path, entry.name);
    }
    m_rotModel.setCurrentSinger(m_settings.currentRotationPosition());
    m_rotDelegate.setCurrentSinger(m_settings.currentRotationPosition());
    ui->videoPreview->setVisible(m_settings.showMainWindowVideo());
    ui->actionNow_Playing->setChecked(m_settings.showMainWindowNowPlaying());
    ui->actionSound_Clips->setChecked(m_settings.showMainWindowSoundClips());
    ui->actionVideo_Output_2->setChecked(m_settings.showMainWindowVideo());
    ui->actionMultiplex_Controls->setChecked(m_settings.showMplxControls());
    ui->widgetMplxControls->setVisible(m_settings.showMplxControls());
    ui->menuTesting->menuAction()->setVisible(m_settings.testingEnabled());
    switch (m_settings.mainWindowVideoSize()) {
        case Settings::Small:
            actionVideoSmallTriggered();
            break;
        case Settings::Medium:
            actionVideoMediumTriggered();
            break;
        case Settings::Large:
            actionVideoLargeTriggered();
            break;
    }
    comboBoxBmPlaylistsIndexChanged(m_settings.bmPlaylistIndex());
    QTimer::singleShot(250, this, [this]() {
        m_settings.restoreWindowState(this);
        m_initialUiSetupDone = true;
        rotationDataChanged();
    });
    if (m_settings.bmAutoStart()) {
        QTimer::singleShot(1000, this, [this]() {
            if (m_tableModelPlaylistSongs.rowCount() > 0)
            {
                m_tableModelPlaylistSongs.setCurrentPosition(0);
                auto plSong = m_tableModelPlaylistSongs.getCurrentSong();
                if (plSong.has_value()) {
                    if (QFile::exists(plSong->get().path)) {
                        m_mediaBackendBm.setMedia(plSong->get().path);
                        m_mediaBackendBm.play();
                        m_mediaBackendBm.setVolume(ui->sliderBmVolume->value());
                    } else {
                        QMessageBox::warning(this, tr("Break music autostart failure"),
                                             tr("Break music is set to autostart but the first song in the current playlist was not found.\n\nAborting playback."),
                                             QMessageBox::Ok);
                    }
                }
            }
        });
    }
    // Without this, QAction items aren't getting set properly on program startup.  Not sure why, but it must be
    // something to do with it needing to be set after the window is finished building.
    QTimer::singleShot(250, this, [this]() {
        appFontChanged(m_settings.applicationFont());
        m_settings.restoreColumnWidths(ui->tableViewDB);
        m_settings.restoreColumnWidths(ui->tableViewQueue);
    });
}

void MainWindow::setupConnections() {
    connect(ui->tabWidgetQueue, &QTabWidget::currentChanged, [&] (auto tab) {
       if (tab == 1) {
           QApplication::processEvents();
           ui->tableViewHistory->resizeColumnsToContents();
       }
    });
    connect(cdgWindow.get(), &DlgCdg::visibilityChanged, ui->btnToggleCdgWindow, &QPushButton::setChecked);
    connect(ui->comboBoxHistoryDblClick, QOverload<int>::of(&QComboBox::currentIndexChanged), &m_settings,
            &Settings::setHistoryDblClickAction);
    connect(&m_rotModel, &TableModelRotation::songDroppedOnSinger, this, &MainWindow::songDroppedOnSinger);
    connect(dbDialog.get(), &DlgDatabase::databaseUpdateComplete, this, &MainWindow::databaseUpdated);
    connect(dbDialog.get(), &DlgDatabase::databaseSongAdded, &m_karaokeSongsModel, &TableModelKaraokeSongs::loadData);
    connect(dbDialog.get(), &DlgDatabase::databaseSongAdded, requestsDialog.get(), &DlgRequests::databaseSongAdded);
    connect(dbDialog.get(), &DlgDatabase::databaseCleared, this, &MainWindow::databaseCleared);
    connect(&m_mediaBackendKar, &MediaBackend::volumeChanged, ui->sliderVolume, &QSlider::setValue);
    connect(&m_mediaBackendKar, &MediaBackend::positionChanged, this, &MainWindow::karaokeMediaBackend_positionChanged);
    connect(&m_mediaBackendKar, &MediaBackend::durationChanged, this, &MainWindow::karaokeMediaBackend_durationChanged);
    // Its own connection rather than a branch inside karaokeMediaBackend_stateChanged,
    // which returns early in several places before it would be reached. Connected
    // ahead of that handler so it runs first: that one advances the rotation, and if
    // the next singer had queued the very same video, the file would be in use by the
    // time this got to it.
    connect(&m_mediaBackendKar, &MediaBackend::stateChanged, this, [this](const MediaBackend::State state) {
        if (state == MediaBackend::StoppedState)
            evictEarlySkippedVideo();
    });
    connect(&m_mediaBackendKar, &MediaBackend::stateChanged, this, &MainWindow::karaokeMediaBackend_stateChanged);
    connect(&m_mediaBackendKar, &MediaBackend::hasActiveVideoChanged, [&](const bool &isActive) {
        m_kHasActiveVideo = isActive;
        hasActiveVideoChanged();
    });
    connect(&m_mediaBackendKar, &MediaBackend::pitchChanged, ui->spinBoxKey, &QSpinBox::setValue);
    connect(&m_mediaBackendKar, &MediaBackend::audioError, this, &MainWindow::audioError);
    connect(&m_mediaBackendKar, &MediaBackend::silenceDetected, this, &MainWindow::silenceDetectedKar);
    connect(&m_mediaBackendBm, &MediaBackend::audioError, this, &MainWindow::audioError);
    connect(&m_mediaBackendBm, &MediaBackend::silenceDetected, this, &MainWindow::silenceDetectedBm);
    connect(&m_mediaBackendBm, &MediaBackend::hasActiveVideoChanged, [&](const bool &isActive) {
        m_bmHasActiveVideo = isActive;
        hasActiveVideoChanged();
    });
    connect(&m_mediaBackendSfx, &MediaBackend::positionChanged, this, &MainWindow::sfxAudioBackend_positionChanged);
    connect(&m_mediaBackendSfx, &MediaBackend::durationChanged, this, &MainWindow::sfxAudioBackend_durationChanged);
    connect(&m_mediaBackendSfx, &MediaBackend::stateChanged, this, &MainWindow::sfxAudioBackend_stateChanged);
    connect(&m_rotModel, &TableModelRotation::rotationModified, this, &MainWindow::rotationDataChanged, Qt::QueuedConnection);
    connect(m_songShop.get(), &SongShop::karaokeSongDownloaded, dbDialog.get(), &DlgDatabase::singleSongAdd);
    connect(ui->pushButtonTempoDn, &QPushButton::clicked, ui->spinBoxTempo, &QSpinBox::stepDown);
    connect(ui->pushButtonTempoUp, &QPushButton::clicked, ui->spinBoxTempo, &QSpinBox::stepUp);
    connect(ui->pushButtonKeyDn, &QPushButton::clicked, ui->spinBoxKey, &QSpinBox::stepDown);
    connect(ui->pushButtonKeyUp, &QPushButton::clicked, ui->spinBoxKey, &QSpinBox::stepUp);
    connect(requestsDialog.get(), &DlgRequests::addRequestSong, &m_qModel, &TableModelQueueSongs::songAddSlot);
    connect(&m_mediaBackendBm, &MediaBackend::stateChanged, this, &MainWindow::bmMediaStateChanged);
    connect(&m_mediaBackendBm, &MediaBackend::positionChanged, this, &MainWindow::bmMediaPositionChanged);
    connect(&m_mediaBackendBm, &MediaBackend::durationChanged, this, &MainWindow::bmMediaDurationChanged);
    connect(&m_mediaBackendBm, &MediaBackend::volumeChanged, ui->sliderBmVolume, &QSlider::setValue);
    connect(bmDbDialog.get(), &BmDbDialog::bmDbUpdated, this, &MainWindow::bmDbUpdated);
    connect(bmDbDialog.get(), &BmDbDialog::bmDbCleared, this, &MainWindow::bmDbCleared);
    connect(bmDbDialog.get(), &BmDbDialog::bmDbAboutToUpdate, this, &MainWindow::bmDatabaseAboutToUpdate);
    connect(&m_timerKaraokeAA, &QTimer::timeout, this, &MainWindow::karaokeAATimerTimeout);
    connect(ui->actionQueue_Display, &QAction::triggered, this, [&]() {
        m_dlgQueueDisplay->show();
        m_dlgQueueDisplay->raise();
        m_dlgQueueDisplay->activateWindow();
    });
    connect(ui->actionAutoplay_mode, &QAction::toggled, &m_settings, &Settings::setKaraokeAutoAdvance);

    connect(ui->lineEdit, &CustomLineEdit::escapePressed, ui->lineEdit, &CustomLineEdit::clear);
    connect(ui->lineEditBmSearch, &CustomLineEdit::escapePressed, ui->lineEditBmSearch, &CustomLineEdit::clear);
    connect(&m_qModel, &TableModelQueueSongs::songDroppedWithoutSinger, this, &MainWindow::songDropNoSingerSel);
    connect(ui->splitter_3, &QSplitter::splitterMoved, [&]() { autosizeViews(); });
    connect(ui->splitterBm, &QSplitter::splitterMoved, [&]() { autosizeBmViews(); });
    connect(m_updateChecker.get(), &UpdateChecker::newVersionAvailable, this, &MainWindow::newVersionAvailable);
    connect(&m_timerButtonFlash, &QTimer::timeout, this, &MainWindow::timerButtonFlashTimeout);

    connect(ui->actionSong_Shop, &QAction::triggered, [&]() { show(); });
    connect(&m_qModel, &TableModelQueueSongs::filesDroppedOnSinger, this, &MainWindow::filesDroppedOnQueue);
    connect(ui->tableViewRotation->selectionModel(), &QItemSelectionModel::currentChanged, this,
            &MainWindow::tableViewRotationCurrentChanged);
    connect(&m_tableModelPlaylistSongs, &TableModelPlaylistSongs::bmSongMoved, this, &MainWindow::bmSongMoved);
    connect(&m_songbookApi, &OKJSongbookAPI::alertRecieved, this, &MainWindow::showAlert);
    connect(&m_dlgRegularSingers.historySingersModel(), &TableModelHistorySingers::historySingersModified, [&]() {
        m_historySongsModel.refresh();
    });
    connect(&m_qModel, &TableModelQueueSongs::queueModified, &m_dlgRegularSingers, &DlgRegularSingers::regularsChanged);
    connect(&m_timerSlowUiUpdate, &QTimer::timeout, this, &MainWindow::updateRotationDuration);
    connect(&m_qModel, &TableModelQueueSongs::queueModified, [&]() {
        updateRotationDuration();
        m_rotModel.layoutChanged();
        prioritizeGainAnalysisForQueue();
    });
    // When a song is added to any queue, bump that singer ahead of singers with empty
    // queues, and optionally kick off autoplay if karaoke is idle. Queued so that the
    // rotation reposition doesn't happen mid drag-and-drop while the drop handler is
    // still working with pre-move row positions.
    connect(&m_qModel, &TableModelQueueSongs::songAdded, this, [&](int singerId) {
        m_rotModel.singerMoveAheadOfEmptySingers(singerId);
        if (m_settings.karaokeAutoPlayFirstSong())
            startAutoPlayIfIdle();
    }, Qt::QueuedConnection);
    connect(m_lazyDurationUpdater.get(), &LazyDurationUpdateController::gotDurations, &m_karaokeSongsModel,
            &TableModelKaraokeSongs::setSongDurations);
    connect(ui->tableViewRotation->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            &MainWindow::rotationSelectionChanged);
    connect(ui->tableViewQueue->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MainWindow::tableViewQueueSelChanged);
    connect(ui->tableViewBmPlaylist->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MainWindow::tableViewPlaylistSelectionChanged);
    connect(ui->tableViewRotation->selectionModel(), &QItemSelectionModel::selectionChanged, this, &MainWindow::tableViewRotationSelChanged);
    connect(&m_tableModelPlaylistSongs, &TableModelPlaylistSongs::bmPlSongsMoved,
            [&](auto startRow, auto startCol, auto endRow, auto endCol) {
        auto topLeft = ui->tableViewBmPlaylist->model()->index(startRow, startCol);
        auto bottomRight = ui->tableViewBmPlaylist->model()->index(endRow, endCol);
        ui->tableViewBmPlaylist->clearSelection();
        ui->tableViewBmPlaylist->selectionModel()->select(QItemSelection(topLeft, bottomRight),
                                                          QItemSelectionModel::Select);
        auto nextPlSong = m_tableModelPlaylistSongs.getNextPlSong();
        if (nextPlSong.has_value() && !ui->checkBoxBmBreak->isChecked()) {
            ui->labelBmNext->setText(nextPlSong->get().artist + " - " + nextPlSong->get().title);
        } else {
            ui->labelBmNext->setText("Breaking after current song");
        }

    });
    connect(&m_tableModelPlaylistSongs, &TableModelPlaylistSongs::playingPlSongIdChanged, &m_itemDelegatePlSongs,
            &ItemDelegatePlaylistSongs::setPlayingPlSongId);
    connect(&m_qModel, &TableModelQueueSongs::qSongsMoved, [&](auto startRow, auto startCol, auto endRow, auto endCol) {
        auto topLeft = ui->tableViewQueue->model()->index(startRow, startCol);
        auto bottomRight = ui->tableViewQueue->model()->index(endRow, endCol);
        ui->tableViewQueue->clearSelection();
        ui->tableViewQueue->selectionModel()->select(QItemSelection(topLeft, bottomRight), QItemSelectionModel::Select);
    });
    connect(&m_rotModel, &TableModelRotation::singersMoved,
            [&](auto startRow, auto startCol, auto endRow, auto endCol) {
        if (startRow == endRow) {
            ui->tableViewRotation->clearSelection();
            ui->tableViewRotation->selectRow(startRow);
            return;
        }
        auto topLeft = ui->tableViewRotation->model()->index(startRow, startCol);
        auto bottomRight = ui->tableViewRotation->model()->index(endRow, endCol);
        ui->tableViewRotation->clearSelection();
        ui->tableViewRotation->selectionModel()->select(QItemSelection(topLeft, bottomRight),
                                                        QItemSelectionModel::Select);
    });
    connect(ui->buttonStop, &QPushButton::clicked, this, &MainWindow::buttonStopClicked);
    connect(ui->buttonPause, &QPushButton::clicked, this, &MainWindow::buttonPauseClicked);
    connect(ui->lineEdit, &QLineEdit::returnPressed, this, &MainWindow::search);
    connect(ui->lineEditBmSearch, &QLineEdit::returnPressed, this, &MainWindow::searchBreakMusic);
    connect(ui->tableViewDB, &QTableView::doubleClicked, this, &MainWindow::tableViewDbDoubleClicked);
    connect(ui->buttonAddSinger, &QPushButton::clicked, this, &MainWindow::showAddSingerDialog);
    connect(ui->tableViewRotation, &QTableView::doubleClicked, this, &MainWindow::tableViewRotationDoubleClicked);
    connect(ui->tableViewRotation, &QTableView::clicked, this, &MainWindow::tableViewRotationClicked);
    connect(ui->tableViewQueue, &QTableView::doubleClicked, this, &MainWindow::tableViewQueueDoubleClicked);
    connect(ui->tableViewQueue, &QTableView::clicked, this, &MainWindow::tableViewQueueClicked);
    connect(ui->tableViewBmPlaylist, &QTableView::clicked, this, &MainWindow::tableViewBmPlaylistClicked);
    connect(ui->tableViewBmPlaylist, &QTableView::doubleClicked, this, &MainWindow::tableViewBmPlaylistDoubleClicked);
    connect(ui->tableViewBmDb, &QTableView::doubleClicked, this, &MainWindow::tableViewBmDbDoubleClicked);
    connect(ui->tableViewBmDb, &QTableView::clicked, this, &MainWindow::tableViewBmDbClicked);
    connect(ui->actionManage_DB, &QAction::triggered, dbDialog.get(), &DlgDatabase::showNormal);
    connect(ui->actionManage_Karaoke_DB, &QAction::triggered, dbDialog.get(), &DlgDatabase::showNormal);
    connect(ui->actionExport_Regulars, &QAction::triggered, this, &MainWindow::actionExportRegularsTriggered);
    connect(ui->actionImport_Regulars, &QAction::triggered, this, &MainWindow::actionImportRegularsTriggered);
    connect(ui->actionSettings, &QAction::triggered, this, &MainWindow::actionSettingsTriggered);
    connect(ui->actionRegulars, &QAction::triggered, &m_dlgRegularSingers, &DlgRegularSingers::showNormal);
    connect(ui->actionIncoming_Requests, &QAction::triggered, requestsDialog.get(), &DlgRequests::show);
    connect(ui->pushButton, &QPushButton::clicked, this, &MainWindow::search);
    connect(ui->buttonClearRotation, &QPushButton::clicked, this, &MainWindow::clearRotation);
    connect(ui->buttonClearQueue, &QPushButton::clicked, this, &MainWindow::clearSingerQueue);
    connect(ui->spinBoxKey, qOverload<int>(&QSpinBox::valueChanged), this, &MainWindow::spinBoxKeyValueChanged);
    connect(ui->buttonRegulars, &QPushButton::clicked, &m_dlgRegularSingers, &DlgRegularSingers::toggleVisibility);
    connect(ui->tableViewDB, &QTableView::customContextMenuRequested, this,
            &MainWindow::tableViewDBContextMenuRequested);
    connect(ui->tableViewQueue, &QTableView::customContextMenuRequested, this,
            &MainWindow::tableViewQueueContextMenuRequested);
    connect(ui->tableViewRotation, &QTableView::customContextMenuRequested, this,
            &MainWindow::tableViewRotationContextMenuRequested);
    connect(ui->sliderProgress, &QSlider::sliderPressed, this, &MainWindow::sliderProgressPressed);
    connect(ui->sliderProgress, &QSlider::sliderReleased, this, &MainWindow::sliderProgressReleased);
    connect(ui->actionManage_Break_DB, &QAction::triggered, bmDbDialog.get(), &BmDbDialog::show);
    connect(ui->comboBoxBmPlaylists, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &MainWindow::comboBoxBmPlaylistsIndexChanged);
    connect(ui->checkBoxBmBreak, &QCheckBox::toggled, this, &MainWindow::checkBoxBmBreakToggled);
    connect(ui->buttonBmStop, &QPushButton::clicked, this, &MainWindow::buttonBmStopClicked);
    connect(ui->buttonBmPause, &QPushButton::clicked, this, &MainWindow::buttonBmPauseClicked);
    connect(ui->actionDisplay_Filenames, &QAction::toggled, this, &MainWindow::actionDisplayFilenamesToggled);
    connect(ui->actionDisplay_Metadata, &QAction::toggled, this, &MainWindow::actionDisplayMetadataToggled);
    connect(ui->actionPlaylistNew, &QAction::triggered, this, &MainWindow::actionPlaylistNewTriggered);
    connect(ui->actionPlaylistImport, &QAction::triggered, this, &MainWindow::actionPlaylistImportTriggered);
    connect(ui->actionPlaylistExport, &QAction::triggered, this, &MainWindow::actionPlaylistExportTriggered);
    connect(ui->actionPlaylistDelete, &QAction::triggered, this, &MainWindow::actionPlaylistDeleteTriggered);
    connect(ui->buttonBmSearch, &QPushButton::clicked, this, &MainWindow::searchBreakMusic);
    connect(ui->actionAbout, &QAction::triggered, this, &MainWindow::actionAboutTriggered);
    connect(ui->pushButtonMplxBoth, &QPushButton::toggled, this, &MainWindow::pushButtonMplxBothToggled);
    connect(ui->pushButtonMplxLeft, &QPushButton::toggled, this, &MainWindow::pushButtonMplxLeftToggled);
    connect(ui->pushButtonMplxRight, &QPushButton::toggled, this, &MainWindow::pushButtonMplxRightToggled);
    connect(ui->lineEdit, &QLineEdit::textChanged, this, &MainWindow::lineEditSearchTextChanged);
    connect(ui->spinBoxTempo, qOverload<int>(&QSpinBox::valueChanged), this, &MainWindow::spinBoxTempoValueChanged);
    connect(ui->actionSongbook_Generator, &QAction::triggered, [&] () {
        auto dlgBookCreator = findChild<DlgBookCreator *>(QString(), Qt::FindDirectChildrenOnly);
        if (dlgBookCreator == nullptr) {
            dlgBookCreator = new DlgBookCreator(this);
            connect(dlgBookCreator, &DlgBookCreator::finished, dlgBookCreator, &DlgBookCreator::deleteLater);
            dlgBookCreator->show();
        }
        else
            dlgBookCreator->raise();
    });
    connect(ui->actionEqualizer, &QAction::triggered, [&] () {
        auto dlgEq = findChild<DlgEq *>(QString(), Qt::FindDirectChildrenOnly);
        if (dlgEq == nullptr) {
            dlgEq = new DlgEq(this);
            connect(dlgEq, &DlgEq::finished, dlgEq, &DlgEq::deleteLater);
            connect(dlgEq, &DlgEq::bmEqBypassChanged, &m_mediaBackendBm, &MediaBackend::setEqBypass);
            connect(dlgEq, &DlgEq::karEqBypassChanged, &m_mediaBackendKar, &MediaBackend::setEqBypass);
            connect(dlgEq, &DlgEq::bmEqLevelChanged, &m_mediaBackendBm, &MediaBackend::setEqLevel);
            connect(dlgEq, &DlgEq::karEqLevelChanged, &m_mediaBackendKar, &MediaBackend::setEqLevel);
            dlgEq->show();
        } else
            dlgEq->raise();
    });
    connect(ui->pushButtonIncomingRequests, &QPushButton::clicked, requestsDialog.get(), &DlgRequests::show);
    connect(ui->pushButtonShop, &QPushButton::clicked, dlgSongShop.get(), &DlgSongShop::show);
    connect(ui->actionSong_Shop, &QAction::triggered, dlgSongShop.get(), &DlgSongShop::show);
    connect(ui->tabWidget, &QTabWidget::currentChanged, this, &MainWindow::tabWidgetCurrentChanged);
    connect(ui->sliderBmPosition, &QSlider::sliderPressed, this, &MainWindow::sliderBmPositionPressed);
    connect(ui->sliderBmPosition, &QSlider::sliderReleased, this, &MainWindow::sliderBmPositionReleased);
    connect(ui->btnAddSfx, &QPushButton::clicked, this, &MainWindow::addSfxButtonPressed);
    connect(ui->btnSfxStop, &QPushButton::clicked, this, &MainWindow::stopSfxPlayback);
    connect(ui->lineEditBmSearch, &QLineEdit::textChanged, this, &MainWindow::lineEditBmSearchChanged);
    connect(ui->btnRotUp, &QPushButton::clicked, this, &MainWindow::btnRotUpClicked);
    connect(ui->btnRotTop, &QPushButton::clicked, this, &MainWindow::btnRotTopClicked);
    connect(ui->btnRotDown, &QPushButton::clicked, this, &MainWindow::btnRotDownClicked);
    connect(ui->btnRotBottom, &QPushButton::clicked, this, &MainWindow::btnRotBottomClicked);
    connect(ui->btnQUp, &QPushButton::clicked, this, &MainWindow::btnQUpClicked);
    connect(ui->btnQTop, &QPushButton::clicked, this, &MainWindow::btnQTopClicked);
    connect(ui->btnQDown, &QPushButton::clicked, this, &MainWindow::btnQDownClicked);
    connect(ui->btnQBottom, &QPushButton::clicked, this, &MainWindow::btnQBottomClicked);
    connect(ui->btnPlUp, &QPushButton::clicked, this, &MainWindow::btnPlUpClicked);
    connect(ui->btnPlTop, &QPushButton::clicked, this, &MainWindow::btnPlTopClicked);
    connect(ui->btnPlDown, &QPushButton::clicked, this, &MainWindow::btnPlDownClicked);
    connect(ui->btnPlBottom, &QPushButton::clicked, this, &MainWindow::btnPlBottomClicked);
    connect(ui->btnBmPlRandomize, &QPushButton::clicked, this, &MainWindow::btnBmPlRandomizeClicked);
    connect(ui->actionSound_Clips, &QAction::triggered, this, &MainWindow::actionSoundClipsTriggered);
    connect(ui->actionNow_Playing, &QAction::triggered, this, &MainWindow::actionNowPlayingTriggered);
    connect(ui->actionVideoLarge, &QAction::triggered, this, &MainWindow::actionVideoLargeTriggered);
    connect(ui->actionVideoSmall, &QAction::triggered, this, &MainWindow::actionVideoSmallTriggered);
    connect(ui->actionVideoMedium, &QAction::triggered, this, &MainWindow::actionVideoMediumTriggered);
    connect(ui->actionVideo_Output_2, &QAction::toggled, ui->videoPreview, &VideoDisplay::setVisible);
    connect(ui->actionVideo_Output_2, &QAction::toggled, &m_settings, &Settings::setShowMainWindowVideo);
    connect(ui->actionKaraoke_torture, &QAction::triggered, this, &MainWindow::actionKaraokeTorture);
    connect(ui->actionK_B_torture, &QAction::triggered, this, &MainWindow::actionKAndBTorture);
    connect(ui->actionBurn_in, &QAction::triggered, this, &MainWindow::actionBurnIn);
    connect(ui->actionPreview_burn_in, &QAction::triggered, this, &MainWindow::actionPreviewBurnIn);
    connect(ui->actionMultiplex_Controls, &QAction::toggled, ui->widgetMplxControls, &QWidget::setVisible);
    connect(ui->actionMultiplex_Controls, &QAction::toggled, &m_settings, &Settings::setShowMplxControls);
    connect(ui->actionCDG_Decode_Torture, &QAction::triggered, this, &MainWindow::actionCdgDecodeTorture);
    connect(ui->actionWrite_Gstreamer_pipeline_dot_files, &QAction::triggered, this,
            &MainWindow::writeGstPipelineDiagramToDisk);
    connect(ui->comboBoxSearchType, qOverload<int>(&QComboBox::currentIndexChanged), this,
            &MainWindow::comboBoxSearchTypeIndexChanged);
    connect(ui->cbxShowBadSongs, &QCheckBox::toggled, this, [this](const bool checked) {
        m_karaokeSongsModel.setShowBadOnly(checked);
        ui->tableViewDB->scrollToTop();
    });
    connect(ui->actionDocumentation, &QAction::triggered, this, &MainWindow::actionDocumentation);
    connect(ui->btnToggleCdgWindow, &QPushButton::toggled, cdgWindow.get(), &DlgCdg::setVisible);
    connect(ui->tableViewBmPlaylist, &QTableView::customContextMenuRequested, this,
            &MainWindow::tableViewBmPlaylistContextMenu);
    connect(ui->pushButtonHistoryPlay, &QPushButton::clicked, this, &MainWindow::buttonHistoryPlayClicked);
    connect(ui->pushButtonHistoryToQueue, &QPushButton::clicked, this, &MainWindow::buttonHistoryToQueueClicked);
    connect(ui->tableViewHistory, &QTableView::doubleClicked, this, &MainWindow::tableViewHistoryDoubleClicked);
    connect(ui->tableViewHistory, &QTableView::customContextMenuRequested, this,
            &MainWindow::tableViewHistoryContextMenu);
    connect(ui->actionBreak_music_torture, &QAction::triggered, this, &MainWindow::actionBreakMusicTorture);
    connect(ui->actionBurn_in_EOS_Jump, &QAction::triggered, this, &MainWindow::actionBurnInEosJump);
    connect(ui->sliderVolume, &QSlider::valueChanged, this, &MainWindow::sliderVolumeChanged);
    connect(ui->sliderBmVolume, &QSlider::valueChanged, this, &MainWindow::sliderBmVolumeChanged);
    connect(ui->tabWidgetQueue, &QTabWidget::currentChanged, [&] (auto current) {
        if (current == 1) {
            m_settings.saveColumnWidths(ui->tableViewQueue);
            if (!m_settings.restoreColumnWidths(ui->tableViewHistory))
                autosizeHistoryCols();
        } else {
            m_settings.saveColumnWidths(ui->tableViewHistory);
            if (!m_settings.restoreColumnWidths(ui->tableViewQueue))
                autosizeQueueCols();
        }
    });
}

void MainWindow::tableViewRotationSelChanged() {
    if (ui->tableViewRotation->selectionModel()->selectedRows().empty()) {
        ui->btnRotBottom->setEnabled(false);
        ui->btnRotDown->setEnabled(false);
        ui->btnRotTop->setEnabled(false);
        ui->btnRotUp->setEnabled(false);
        ui->tabWidgetQueue->hide();
        ui->labelNoSinger->show();
    } else if (ui->tableViewRotation->selectionModel()->selectedRows().size() == 1) {
        ui->btnRotBottom->setEnabled(true);
        ui->btnRotDown->setEnabled(true);
        ui->btnRotTop->setEnabled(true);
        ui->btnRotUp->setEnabled(true);
    } else {
        ui->btnRotBottom->setEnabled(true);
        ui->btnRotDown->setEnabled(false);
        ui->btnRotTop->setEnabled(true);
        ui->btnRotUp->setEnabled(false);
    }
}

void MainWindow::tableViewPlaylistSelectionChanged() {
    if (ui->tableViewBmPlaylist->selectionModel()->selectedRows().empty()) {
        ui->btnPlBottom->setEnabled(false);
        ui->btnPlDown->setEnabled(false);
        ui->btnPlTop->setEnabled(false);
        ui->btnPlUp->setEnabled(false);
    } else if (ui->tableViewBmPlaylist->selectionModel()->selectedRows().size() == 1) {
        ui->btnPlBottom->setEnabled(true);
        ui->btnPlDown->setEnabled(true);
        ui->btnPlTop->setEnabled(true);
        ui->btnPlUp->setEnabled(true);
    } else {
        ui->btnPlBottom->setEnabled(true);
        ui->btnPlDown->setEnabled(false);
        ui->btnPlTop->setEnabled(true);
        ui->btnPlUp->setEnabled(false);
    }
}

void MainWindow::tableViewQueueSelChanged() {
    if (ui->tableViewQueue->selectionModel()->selectedRows().empty()) {
        ui->btnQBottom->setEnabled(false);
        ui->btnQDown->setEnabled(false);
        ui->btnQTop->setEnabled(false);
        ui->btnQUp->setEnabled(false);
    } else if (ui->tableViewQueue->selectionModel()->selectedRows().size() == 1) {
        ui->btnQBottom->setEnabled(true);
        ui->btnQDown->setEnabled(true);
        ui->btnQTop->setEnabled(true);
        ui->btnQUp->setEnabled(true);
    } else {
        ui->btnQBottom->setEnabled(true);
        ui->btnQDown->setEnabled(false);
        ui->btnQTop->setEnabled(true);
        ui->btnQUp->setEnabled(false);
    }
}

void MainWindow::dbInit(const QDir &okjDataDir) {
    m_database = QSqlDatabase(QSqlDatabase::addDatabase("QSQLITE"));
    m_database.setDatabaseName(okjDataDir.absolutePath() + QDir::separator() + "openkj.sqlite");
    m_database.open();
    QSqlQuery query(
            "CREATE TABLE IF NOT EXISTS dbSongs ( songid INTEGER PRIMARY KEY AUTOINCREMENT, Artist COLLATE NOCASE, Title COLLATE NOCASE, DiscId COLLATE NOCASE, 'Duration' INTEGER, path VARCHAR(700) NOT NULL UNIQUE, filename COLLATE NOCASE, searchstring TEXT)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS rotationSingers ( singerid INTEGER PRIMARY KEY AUTOINCREMENT, name COLLATE NOCASE UNIQUE, 'position' INTEGER NOT NULL, 'regular' LOGICAL DEFAULT(0), 'regularid' INTEGER)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS queueSongs ( qsongid INTEGER PRIMARY KEY AUTOINCREMENT, singer INT, song INTEGER NOT NULL, artist INT, title INT, discid INT, path INT, keychg INT, played LOGICAL DEFAULT(0), 'position' INT)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS regularSingers ( regsingerid INTEGER PRIMARY KEY AUTOINCREMENT, Name COLLATE NOCASE UNIQUE, ph1 INT, ph2 INT, ph3 INT)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS regularSongs ( regsongid INTEGER PRIMARY KEY AUTOINCREMENT, regsingerid INTEGER NOT NULL, songid INTEGER NOT NULL, 'keychg' INTEGER, 'position' INTEGER)");
    query.exec("CREATE TABLE IF NOT EXISTS sourceDirs ( path VARCHAR(255) UNIQUE, pattern INTEGER)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS bmsongs ( songid INTEGER PRIMARY KEY AUTOINCREMENT, Artist COLLATE NOCASE, Title COLLATE NOCASE, path VARCHAR(700) NOT NULL UNIQUE, Filename COLLATE NOCASE, Duration TEXT, searchstring TEXT)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS bmplaylists ( playlistid INTEGER PRIMARY KEY AUTOINCREMENT, title COLLATE NOCASE NOT NULL UNIQUE)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS bmplsongs ( plsongid INTEGER PRIMARY KEY AUTOINCREMENT, playlist INT, position INT, Artist INT, Title INT, Filename INT, Duration INT, path INT)");
    query.exec("CREATE TABLE IF NOT EXISTS bmsrcdirs ( path NOT NULL)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS local_users ( username_normalized TEXT PRIMARY KEY, username TEXT NOT NULL, password_hash BLOB NOT NULL, created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS local_user_sessions ( token TEXT PRIMARY KEY, username_normalized TEXT NOT NULL, expires_at INTEGER NOT NULL)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS local_admin_sessions ( token TEXT PRIMARY KEY, expires_at INTEGER NOT NULL)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS local_request_owners ( request_id INTEGER PRIMARY KEY, username_normalized TEXT NOT NULL)");
    query.exec(
            "CREATE TABLE IF NOT EXISTS local_event_settings ( settings_id INTEGER PRIMARY KEY CHECK(settings_id = 1), app_name TEXT NOT NULL DEFAULT 'OpenKJ', tagline TEXT NOT NULL DEFAULT '')");
    query.exec(
            "CREATE TABLE IF NOT EXISTS local_user_favorites ( username_normalized TEXT NOT NULL, song_id INTEGER NOT NULL, created_at INTEGER NOT NULL, PRIMARY KEY (username_normalized, song_id))");
    // Fetch state for songs requested off YouTube. One row per video, keyed on the
    // video id rather than songid because the dbsongs row is created first and the
    // cache path is derived from the video id. state is pending|fetching|ready|failed.
    query.exec(
            "CREATE TABLE IF NOT EXISTS local_youtube_fetches ( video_id TEXT PRIMARY KEY, songid INTEGER NOT NULL, state TEXT NOT NULL DEFAULT 'pending', progress INTEGER NOT NULL DEFAULT 0, error TEXT, attempts INTEGER NOT NULL DEFAULT 0, requested_by TEXT, updated_at INTEGER NOT NULL DEFAULT 0)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_yt_fetches_songid ON local_youtube_fetches(songid)");
    // Nothing is downloading at startup, so any row still marked fetching belongs to a
    // run that died mid-download. Put it back in the queue rather than leaving a request
    // that the rotation will skip forever.
    query.exec("UPDATE local_youtube_fetches SET state = 'pending', progress = 0 WHERE state = 'fetching'");
    query.exec("INSERT OR IGNORE INTO local_event_settings (settings_id, app_name, tagline) VALUES (1, 'OpenKJ', '')");
    query.exec("PRAGMA synchronous=OFF");
    query.exec("PRAGMA cache_size=300000");
    query.exec("PRAGMA temp_store=2");

    int schemaVersion = 0;
    query.exec("PRAGMA user_version");
    if (query.first())
        schemaVersion = query.value(0).toInt();
    m_logger->info("{} Database schema version: {}", m_loggingPrefix, schemaVersion);

    if (schemaVersion < 100) {
        m_logger->info("{} Updating database schema to version 101", m_loggingPrefix);
        query.exec("ALTER TABLE sourceDirs ADD COLUMN custompattern INTEGER");
        query.exec("PRAGMA user_version = 100");
        m_logger->info("{} DB Schema update to v100 completed", m_loggingPrefix);
    }
    if (schemaVersion < 101) {
        m_logger->info("{} Updating database schema to version 101", m_loggingPrefix);
        query.exec(
                "CREATE TABLE custompatterns ( patternid INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT, artistregex TEXT, artistcapturegrp INT, titleregex TEXT, titlecapturegrp INT, discidregex TEXT, discidcapturegrp INT)");
        query.exec("PRAGMA user_version = 101");
        m_logger->info("{} DB Schema update to v101 completed", m_loggingPrefix);
    }
    if (schemaVersion < 102) {
        m_logger->info("{} Updating database schema to version 102", m_loggingPrefix);
        query.exec("CREATE UNIQUE INDEX idx_path ON dbsongs(path)");
        query.exec("PRAGMA user_version = 102");
        m_logger->info("{} DB Schema update to v102 completed", m_loggingPrefix);
    }
    if (schemaVersion < 103) {
        m_logger->info("{} Updating database schema to version 103", m_loggingPrefix);
        query.exec("ALTER TABLE dbsongs ADD COLUMN searchstring TEXT");
        query.exec("UPDATE dbsongs SET searchstring = filename || ' ' || artist || ' ' || title || ' ' || discid");
        query.exec("PRAGMA user_version = 103");
        m_logger->info("{} DB Schema update to v103 completed", m_loggingPrefix);

    }
    if (schemaVersion < 105) {
        m_logger->info("{} Updating database schema to version 105", m_loggingPrefix);
        query.exec("ALTER TABLE rotationSingers ADD COLUMN addts TIMESTAMP");
        query.exec("PRAGMA user_version = 105");
        m_logger->info("{} DB Schema update to v105 completed", m_loggingPrefix);
    }
    if (schemaVersion < 106) {
        m_logger->info("{} Updating database schema to version 106", m_loggingPrefix);
        query.exec(
                "CREATE TABLE dbSongHistory ( id INTEGER PRIMARY KEY AUTOINCREMENT, filepath TEXT, artist TEXT, title TEXT, songid TEXT, timestamp TIMESTAMP)");
        query.exec("CREATE INDEX idx_filepath ON dbSongHistory(filepath)");
        query.exec("ALTER TABLE dbsongs ADD COLUMN plays INT DEFAULT(0)");
        query.exec("ALTER TABLE dbsongs ADD COLUMN lastplay TIMESTAMP");
        query.exec("CREATE TABLE historySingers(id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL UNIQUE)");
        query.exec(
                "CREATE TABLE historySongs(id INTEGER PRIMARY KEY AUTOINCREMENT, historySinger INT NOT NULL, filepath TEXT NOT NULL, artist TEXT, title TEXT, songid TEXT, keychange INT DEFAULT(0), plays INT DEFAULT(0), lastplay TIMESTAMP)");
        query.exec("CREATE INDEX idx_historySinger on historySongs(historySinger)");
        query.exec("PRAGMA user_version = 106");
        m_logger->info("{} DB Schema update to v106 completed", m_loggingPrefix);
        m_logger->info("{} Importing old regular singers data into singer history", m_loggingPrefix);
        QSqlQuery songImportQuery;
        songImportQuery.prepare(
                "INSERT INTO historySongs (historySinger, filepath, artist, title, songid, keychange) values(:historySinger, :filepath, :artist, :title, :songid, :keychange)");
        QSqlQuery singersQuery;
        singersQuery.exec("SELECT regsingerid,name FROM regularSingers");
        while (singersQuery.next()) {
            m_logger->info("{} Running import for singer: {}", m_loggingPrefix,
                           singersQuery.value("name").toString().toStdString());
            QSqlQuery songsQuery;
            songsQuery.exec(
                    "SELECT dbsongs.artist,dbsongs.title,dbsongs.discid,regularsongs.keychg,dbsongs.path FROM regularsongs,dbsongs WHERE dbsongs.songid == regularsongs.songid AND regularsongs.regsingerid == " +
                    singersQuery.value("regsingerid").toString() + " ORDER BY regularsongs.position");
            while (songsQuery.next()) {
                m_logger->info("{} Importing song: {}", m_loggingPrefix, songsQuery.value(4).toString().toStdString());
                m_historySongsModel.saveSong(
                        singersQuery.value("name").toString(),
                        songsQuery.value(4).toString(),
                        songsQuery.value(0).toString(),
                        songsQuery.value(1).toString(),
                        songsQuery.value(2).toString(),
                        songsQuery.value(3).toInt()
                );
            }
            m_logger->info("{} Import complete for singer: {}", m_loggingPrefix,
                           singersQuery.value("name").toString().toStdString());
        }
    }
    if (schemaVersion < 107) {
        m_logger->info("{} Updating database schema to version 107", m_loggingPrefix);
        query.exec("ALTER TABLE rotationSingers ADD COLUMN paused LOGICAL DEFAULT(0)");
        query.exec("PRAGMA user_version = 107");
        m_logger->info("{} DB Schema update to v107 completed", m_loggingPrefix);
    }
    if (schemaVersion < 108) {
        m_logger->info("{} Updating database schema to version 108", m_loggingPrefix);
        // ReplayGain track gain in dB. NULL means never analyzed, which is also what
        // newly scanned songs get, so the lazy gain updater picks them up on its own.
        query.exec("ALTER TABLE dbsongs ADD COLUMN gain REAL");
        query.exec("PRAGMA user_version = 108");
        m_logger->info("{} DB Schema update to v108 completed", m_loggingPrefix);
    }
    if (schemaVersion < 109) {
        m_logger->info("{} Updating database schema to version 109", m_loggingPrefix);
        // The embedded API sorts every song list by artist then title. artist and title
        // are already declared COLLATE NOCASE, so this index satisfies those ORDER BYs
        // directly and SQLite no longer has to sort every match into a temp B-tree.
        // Requires the queries to drop the upper() wrappers, which made the sort key an
        // expression no index could match.
        query.exec("CREATE INDEX IF NOT EXISTS idx_dbsongs_artist_title ON dbsongs(artist, title)");
        // Browse-by-letter used to compensate for untrimmed values with upper(trim(col)),
        // which also defeated the index. Normalizing the stored values instead lets the
        // predicate be a plain prefix LIKE, which SQLite turns into a range seek.
        query.exec("UPDATE dbsongs SET artist = trim(artist), title = trim(title) "
                   "WHERE artist <> trim(artist) OR title <> trim(title)");
        query.exec("PRAGMA user_version = 109");
        m_logger->info("{} DB Schema update to v109 completed", m_loggingPrefix);
    }
    if (schemaVersion < 110) {
        m_logger->info("{} Updating database schema to version 110", m_loggingPrefix);
        // "Bad" used to be recorded by overwriting discid with a sentinel, which cost the
        // song its real disc id and left no way back: every query in the app filtered the
        // sentinel out, including the KJ's own library view, so a marked song could not be
        // listed, inspected or unmarked from anywhere. A column carries the state without
        // consuming a field that means something else, and the importer's ON CONFLICT
        // update - which rewrites discid - leaves it alone.
        query.exec("ALTER TABLE dbsongs ADD COLUMN bad INTEGER NOT NULL DEFAULT 0");
        // The old disc ids are already gone - the sentinel overwrote them - so the best
        // that can be done is to stop the sentinel from being displayed as one.
        query.exec("UPDATE dbsongs SET bad = 1, discid = '' WHERE discid = '!!BAD!!'");
        query.exec("PRAGMA user_version = 110");
        m_logger->info("{} DB Schema update to v110 completed", m_loggingPrefix);
    }
    if (schemaVersion < 111) {
        m_logger->info("{} Updating database schema to version 111", m_loggingPrefix);
        // Accent-folded, lowercased copies of artist and title for the embedded API's
        // search and browse. SQLite's LIKE and NOCASE only fold ASCII, so "beyonce"
        // never found "Beyoncé" and "Édith Piaf" sat under no letter at all. The
        // folding needs Unicode tables SQLite doesn't have, so it is done in C++ by
        // okj::refreshSearchFolds() and stored here.
        query.exec("ALTER TABLE dbsongs ADD COLUMN artistfold TEXT COLLATE NOCASE");
        query.exec("ALTER TABLE dbsongs ADD COLUMN titlefold TEXT COLLATE NOCASE");
        // Serves the API's sort and browse, and also the refresh's artistfold IS NULL
        // lookup, so finding the rows still to fill never scans the library.
        query.exec("CREATE INDEX IF NOT EXISTS idx_dbsongs_fold ON dbsongs(artistfold, titlefold)");
        // Every write path that renames a song - rescans, the edit dialog, the name
        // cleaner, whatever is added later - lands here without having to know the
        // fold columns exist. Clearing rather than recomputing because SQLite can't
        // fold; the next refresh fills the row back in.
        query.exec("CREATE TRIGGER IF NOT EXISTS dbsongs_fold_reset AFTER UPDATE OF artist, title ON dbsongs "
                   "WHEN NEW.artist IS NOT OLD.artist OR NEW.title IS NOT OLD.title "
                   "BEGIN UPDATE dbsongs SET artistfold = NULL, titlefold = NULL WHERE songid = NEW.songid; END");
        query.exec("PRAGMA user_version = 111");
        m_logger->info("{} DB Schema update to v111 completed", m_loggingPrefix);
    }
    if (schemaVersion < 112) {
        m_logger->info("{} Updating database schema to version 112", m_loggingPrefix);
        // foldForSearch() now turns apostrophe look-alikes (’ ‘ ʼ ′ ´ `) into a plain
        // '. Rows folded before that still hold the old form, so clear them and let the
        // refresh below fold them again. Only the rows that have one are touched.
        query.exec("UPDATE dbsongs SET artistfold = NULL, titlefold = NULL WHERE "
                   "artist || title GLOB '*[' || char(8217, 8216, 700, 8242, 180, 96) || ']*'");
        query.exec("PRAGMA user_version = 112");
        m_logger->info("{} DB Schema update to v112 completed", m_loggingPrefix);
    }
    if (const int folded = okj::refreshSearchFolds(); folded > 0)
        m_logger->info("{} Built search folds for {} songs", m_loggingPrefix, folded);
}


bool MainWindow::play(const QString &karaokeFilePath, const bool &k2k) {
    // Covers every entry point at once, including the KJ double-clicking a singer,
    // which never goes through the rotation search. Without it the media backend
    // reports the missing file as end-of-media the instant it starts (see
    // MediaBackend::play), the singer's turn is marked played anyway, and they lose
    // their slot to a song that flashed past in a fraction of a second.
    if (!songPathIsPlayable(karaokeFilePath)) {
        m_logger->warn("{} Refusing to play a video that is not downloaded yet: {}", m_loggingPrefix,
                       karaokeFilePath.toStdString());
        QMessageBox::warning(this, tr("Song not ready yet"),
                             tr("This song was requested from YouTube and is still downloading.\n\n"
                                "It will play once the download finishes."), QMessageBox::Ok);
        return false;
    }
    // Whatever started this song, it supersedes a pending autoplay countdown. Left
    // running, the countdown would fire mid-song and replace this one with the singer
    // it had picked before the KJ stepped in.
    if (m_timerKaraokeAA.isActive()) {
        m_timerKaraokeAA.stop();
        cdgWindow->showAlert(false);
    }
    m_mediaTempDir = std::make_unique<QTemporaryDir>();
    // Levels this track against the rest of the library. Songs the gain updater hasn't
    // reached yet read back as 0 dB and play at their recorded level, same as before.
    m_mediaBackendKar.setReplayGainFallback(
            m_settings.karaokeNormalizeLoudness() ? storedGainDb(karaokeFilePath) : 0.0);
    if (m_mediaBackendKar.state() != MediaBackend::PausedState) {
        m_logger->info("{} Playing file: {}", m_loggingPrefix, karaokeFilePath.toStdString());
        if (m_mediaBackendKar.state() == MediaBackend::PlayingState) {
            if (m_settings.karaokeAutoAdvance()) {
                m_kAASkip = true;
                cdgWindow->showAlert(false);
            }
            m_mediaBackendKar.stop();
            if (m_k2kTransition && m_settings.rotationAltSortOrder())
                m_rotModel.singerMove(0, static_cast<int>(m_rotModel.singerCount() - 1));
            ui->spinBoxTempo->setValue(100);
        }
        if (karaokeFilePath.endsWith(".zip", Qt::CaseInsensitive)) {
            MzArchive archive(karaokeFilePath);
            if ((archive.checkCDG()) && (archive.checkAudio())) {
                if (archive.checkAudio()) {
                    if (!archive.extractAudio(m_mediaTempDir->path(), "tmp" + archive.audioExtension())) {
                        m_timerTest.stop();
                        QMessageBox::warning(this, tr("Bad karaoke file"), tr("Failed to extract audio file."),
                                             QMessageBox::Ok);
                        return false;
                    }
                    if (!archive.extractCdg(m_mediaTempDir->path(), "tmp.cdg")) {
                        m_timerTest.stop();
                        QMessageBox::warning(this, tr("Bad karaoke file"), tr("Failed to extract CDG file."),
                                             QMessageBox::Ok);
                        return false;
                    }
                    QString audioFile = m_mediaTempDir->path() + QDir::separator() + "tmp" + archive.audioExtension();
                    QString cdgFile = m_mediaTempDir->path() + QDir::separator() + "tmp.cdg";
                    m_logger->info("{} Extracted audio file size: {}", m_loggingPrefix, QFileInfo(audioFile).size());
                    m_logger->info("{} Setting karaoke backend source file to: {}", m_loggingPrefix,
                                   audioFile.toStdString());
                    m_mediaBackendKar.setMediaCdg(cdgFile, audioFile);
                    if (!k2k)
                        m_mediaBackendBm.fadeOut(!m_settings.bmKCrossFade());
                    m_logger->info("{} Beginning playback of file: {}", m_loggingPrefix, audioFile.toStdString());
                    QApplication::setOverrideCursor(Qt::WaitCursor);
                    m_mediaBackendKar.play();
                    QApplication::restoreOverrideCursor();
                    m_mediaBackendKar.fadeInImmediate();
                }
            } else {
                QMessageBox::warning(this, tr("Bad karaoke file"),
                                     tr("Zip file does not contain a valid karaoke track.  CDG or audio file missing or corrupt."),
                                     QMessageBox::Ok);
                return false;
            }
        } else if (karaokeFilePath.endsWith(".cdg", Qt::CaseInsensitive)) {
            QFile cdgFile(karaokeFilePath);
            if (!cdgFile.exists()) {
                m_timerTest.stop();
                QMessageBox::warning(this, tr("Bad karaoke file"), tr("CDG file missing."), QMessageBox::Ok);
                return false;
            } else if (cdgFile.size() == 0) {
                m_timerTest.stop();
                QMessageBox::warning(this, tr("Bad karaoke file"), tr("CDG file contains no data"), QMessageBox::Ok);
                return false;
            }
            QString audioFilename = findMatchingAudioFile(karaokeFilePath);
            if (audioFilename == "") {
                m_timerTest.stop();
                QMessageBox::warning(this, tr("Bad karaoke file"), tr("Audio file missing."), QMessageBox::Ok);
                return false;
            }
            QFile audioFile(audioFilename);
            if (audioFile.size() == 0) {
                m_timerTest.stop();
                QMessageBox::warning(this, tr("Bad karaoke file"), tr("Audio file contains no data"), QMessageBox::Ok);
                return false;
            }
            // The CDG is read into memory by CdgFileReader via QFile, so it can always be played
            // from its original location. The audio path is handed to GStreamer, which can't
            // represent everything QString can - copy that to the temp dir only when the original
            // path wouldn't survive the trip.
            QString audioSource = audioFilename;
            if (!pathIsGstSafe(audioFilename)) {
                QString tmpAudio = m_mediaTempDir->path() + QDir::separator() + "tmp." +
                                   QFileInfo(audioFilename).suffix();
                m_logger->info("{} Audio path not representable for GStreamer, playing a temporary copy: {}",
                               m_loggingPrefix, tmpAudio.toStdString());
                if (!QFile::copy(audioFilename, tmpAudio)) {
                    m_timerTest.stop();
                    QMessageBox::warning(this, tr("Bad karaoke file"),
                                         tr("Failed to prepare the audio file for playback."), QMessageBox::Ok);
                    return false;
                }
                audioSource = tmpAudio;
            }
            m_mediaBackendKar.setMediaCdg(karaokeFilePath, audioSource);
            if (!k2k)
                m_mediaBackendBm.fadeOut(!m_settings.bmKCrossFade());
            QApplication::setOverrideCursor(Qt::WaitCursor);
            m_mediaBackendKar.play();
            QApplication::restoreOverrideCursor();
            m_mediaBackendKar.fadeInImmediate();
        } else {
            // Close CDG if open to avoid double video playback
            m_logger->info("{} Playing non-CDG video file: {}", m_loggingPrefix, karaokeFilePath.toStdString());
            QString videoSource = karaokeFilePath;
            if (!pathIsGstSafe(karaokeFilePath)) {
                QString tmpFilePath = m_mediaTempDir->path() + QDir::separator() + "tmpvid." +
                                      QFileInfo(karaokeFilePath).suffix();
                m_logger->info("{} Video path not representable for GStreamer, playing a temporary copy: {}",
                               m_loggingPrefix, tmpFilePath.toStdString());
                if (!QFile::copy(karaokeFilePath, tmpFilePath)) {
                    m_timerTest.stop();
                    QMessageBox::warning(this, tr("Bad karaoke file"),
                                         tr("Failed to prepare the video file for playback."), QMessageBox::Ok);
                    return false;
                }
                videoSource = tmpFilePath;
            }
            m_mediaBackendKar.setMedia(videoSource);
            if (!k2k)
                m_mediaBackendBm.fadeOut();
            m_mediaBackendKar.play();
            m_mediaBackendKar.fadeInImmediate();
        }
        m_mediaBackendKar.setTempo(ui->spinBoxTempo->value());
        if (m_settings.recordingEnabled()) {
            m_logger->info("{} Starting recording", m_loggingPrefix);
            QString timeStamp = QDateTime::currentDateTime().toString("yyyy-MM-dd-hhmm");
            audioRecorder.record(m_curSinger + " - " + m_curArtist + " - " + m_curTitle + " - " + timeStamp);
        }


    } else if (m_mediaBackendKar.state() == MediaBackend::PausedState) {
        if (m_settings.recordingEnabled())
            audioRecorder.unpause();
        m_mediaBackendKar.play();
        m_mediaBackendKar.fadeIn(false);
    }
    m_k2kTransition = false;
    if (m_settings.karaokeAutoAdvance())
        m_kAASkip = false;
    return true;
}

MainWindow::~MainWindow() {
    m_shuttingDown = true;
    m_embeddedApi.stop();
    cdgWindow->stopTicker();
#ifdef _MSC_VER
    timeEndPeriod(1);
#endif
    m_lazyDurationUpdater->stopWork();
    m_lazyGainUpdater->stopWork();
    m_settings.bmSetVolume(ui->sliderBmVolume->value());
    m_settings.setAudioVolume(ui->sliderVolume->value());
    m_logger->info("{} Saving volumes - K: {} BM {}", m_loggingPrefix, m_settings.audioVolume(), m_settings.bmVolume());
    m_logger->info("{} Saving window and widget sizing and positioning info", m_loggingPrefix);
    m_settings.saveSplitterState(ui->splitter);
    m_settings.saveSplitterState(ui->splitter_2);
    m_settings.saveSplitterState(ui->splitter_3);
    m_settings.saveColumnWidths(ui->tableViewDB);
    m_settings.saveColumnWidths(ui->tableViewRotation);
    m_settings.saveWindowState(requestsDialog.get());
    m_settings.saveWindowState(dlgSongShop.get());
    m_settings.saveWindowState(dbDialog.get());
    m_settings.saveWindowState(this);
    m_settings.saveSplitterState(ui->splitterBm);
    m_settings.saveColumnWidths(ui->tableViewBmDb);
    m_settings.saveColumnWidths(ui->tableViewBmPlaylist);
    m_settings.bmSetPlaylistIndex(ui->comboBoxBmPlaylists->currentIndex());
    m_settings.sync();
    m_logger->info("{} Program shutdown complete", m_loggingPrefix);
}

void MainWindow::search() {
    ui->tableViewDB->scrollToTop();
    m_karaokeSongsModel.search(ui->lineEdit->text());
}

// Moves songs waiting in singer queues to the front of the gain analysis work list.
// Without this, a song added minutes before it gets sung would sit behind the rest of the
// library and play unleveled.
void MainWindow::prioritizeGainAnalysisForQueue() {
    if (!m_settings.karaokeNormalizeLoudness())
        return;
    QStringList paths;
    QSqlQuery query;
    // Mirrors LazyGainUpdateController::seedQueue - a video still downloading has no
    // file to analyze, and a failed analysis is never retried.
    query.exec("SELECT DISTINCT dbsongs.path FROM queueSongs, dbsongs "
               "WHERE queueSongs.song = dbsongs.songid AND queueSongs.played = 0 AND dbsongs.gain IS NULL "
               "AND NOT EXISTS (SELECT 1 FROM local_youtube_fetches f "
               "WHERE f.songid = dbsongs.songid AND f.state != 'ready')");
    while (query.next())
        paths.append(query.value(0).toString());
    m_lazyGainUpdater->prioritize(paths);
}

void MainWindow::connectGainUpdater() {
    connect(m_lazyGainUpdater.get(), &LazyGainUpdateController::gotGains, &m_karaokeSongsModel,
            &TableModelKaraokeSongs::setSongGains);
    connect(m_lazyGainUpdater.get(), &LazyGainUpdateController::progressChanged, this,
            &MainWindow::updateGainProgress);
}

void MainWindow::updateGainProgress(const int analyzed, const int total) {
    if (m_shuttingDown)
        return;
    // A sweep of a large library takes many sessions, so the label stays up while
    // there is work left and disappears once everything has a value - at which point
    // it would only be reporting that nothing is happening.
    if (!m_settings.karaokeNormalizeLoudness() || total == 0 || analyzed >= total) {
        m_labelGainProgress.hide();
        return;
    }
    QLocale locale;
    m_labelGainProgress.setText(QString("Loudness: %1 / %2")
                                        .arg(locale.toString(analyzed), locale.toString(total)));
    m_labelGainProgress.show();
}

void MainWindow::databaseUpdated() {
    m_karaokeSongsModel.loadData();
    search();
    autosizeViews();
    m_settings.restoreColumnWidths(ui->tableViewDB);
    requestsDialog->databaseUpdateComplete();
    m_lazyDurationUpdater->stopWork();
    m_lazyDurationUpdater = std::make_unique<LazyDurationUpdateController>(this);
    connect(m_lazyDurationUpdater.get(), &LazyDurationUpdateController::gotDurations, &m_karaokeSongsModel,
            &TableModelKaraokeSongs::setSongDurations);
    m_lazyDurationUpdater->getDurations();
    // Songs added by the update come in with a null gain, so re-seed the queue to pick
    // them up rather than leaving them unanalyzed until the next launch.
    m_lazyGainUpdater->stopWork();
    m_lazyGainUpdater = std::make_unique<LazyGainUpdateController>(this);
    connectGainUpdater();
    m_lazyGainUpdater->setPlaybackActive(m_mediaBackendKar.state() == MediaBackend::PlayingState);
    if (m_settings.karaokeNormalizeLoudness())
        m_lazyGainUpdater->getGains();
}

void MainWindow::databaseCleared() {
    m_lazyDurationUpdater->stopWork();
    m_lazyGainUpdater->stopWork();
    m_karaokeSongsModel.loadData();
    m_rotModel.loadData();
    m_qModel.loadSinger(-1);
    ui->tableViewQueue->reset();
    autosizeViews();
    rotationDataChanged();


}

void MainWindow::buttonStopClicked() {
    // A second Stop during the countdown cancels the pending start.
    if (m_timerKaraokeAA.isActive()) {
        m_timerKaraokeAA.stop();
        cdgWindow->showAlert(false);
        return;
    }
    if (m_mediaBackendKar.state() == MediaBackend::PlayingState) {
        if (m_settings.showSongPauseStopWarning()) {
            QMessageBox msgBox(this);
            auto *cb = new QCheckBox("Show warning on pause/stop in the future");
            cb->setChecked(m_settings.showSongPauseStopWarning());
            msgBox.setIcon(QMessageBox::Warning);
            msgBox.setText("Stop currently playing karaoke song?");
            msgBox.setInformativeText(
                    "There is currently a karaoke song playing.  If you continue, the current song will be stopped.  Are you sure?");
            QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
            msgBox.addButton(QMessageBox::Cancel);
            msgBox.setCheckBox(cb);
            connect(cb, &QCheckBox::toggled, &m_settings, &Settings::setShowSongPauseStopWarning);
            msgBox.exec();
            if (msgBox.clickedButton() != yesButton) {
                return;
            }
        }
    }
    // Let the stopped-state handler honor the auto-advance setting.
    m_kAASkip = false;
    cdgWindow->showAlert(false);
    audioRecorder.stop();
    if (m_settings.bmKCrossFade()) {
        m_mediaBackendBm.fadeIn(false);
        m_mediaBackendKar.stop();
    } else {
        m_mediaBackendKar.stop();
        m_mediaBackendBm.fadeIn();
    }
}

void MainWindow::buttonPauseClicked() {
    if (m_mediaBackendKar.state() == MediaBackend::PausedState) {
        m_mediaBackendKar.play();
    } else if (m_mediaBackendKar.state() == MediaBackend::PlayingState) {
        if (m_settings.showSongPauseStopWarning()) {
            QMessageBox msgBox(this);
            auto *cb = new QCheckBox("Show warning on pause/stop in the future");
            cb->setChecked(m_settings.showSongPauseStopWarning());
            msgBox.setIcon(QMessageBox::Warning);
            msgBox.setText("Pause currently playing karaoke song?");
            msgBox.setInformativeText(
                    "There is currently a karaoke song playing.  If you continue, the current song will be paused.  Are you sure?");
            QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
            msgBox.addButton(QMessageBox::Cancel);
            msgBox.setCheckBox(cb);
            connect(cb, &QCheckBox::toggled, &m_settings, &Settings::setShowSongPauseStopWarning);
            msgBox.exec();
            if (msgBox.clickedButton() != yesButton) {
                return;
            }
        }
        m_mediaBackendKar.pause();
    }
}

void MainWindow::tableViewDbDoubleClicked(const QModelIndex &index) {
    if (!index.isValid())
        return;
    auto song = qvariant_cast<std::shared_ptr<okj::KaraokeSong>>(index.data(Qt::UserRole));
    if (m_settings.dbDoubleClickAddsSong()) {
        auto addSongDlg = new DlgAddSong(m_rotModel, m_qModel, song->id, this);
        connect(addSongDlg, &DlgAddSong::newSingerAdded, [&](auto pos) {
            ui->tableViewRotation->selectRow(pos);
            ui->lineEdit->setFocus();
        });
        addSongDlg->setModal(true);
        addSongDlg->show();
        return;
    }
    if (m_qModel.getSingerId() >= 0 && ui->tableViewRotation->selectionModel()->hasSelection()) {
        m_qModel.add(song->id);
        updateRotationDuration();
    } else {
        QMessageBox msgBox;
        msgBox.setText("No singer selected.  You must select a singer before you can double-click to add to a queue.");
        msgBox.exec();
    }
}

void MainWindow::tableViewRotationDoubleClicked(const QModelIndex &index) {
    if (index.column() <= 3) {
        m_k2kTransition = false;
        int singerId = index.data(Qt::UserRole).toInt();
        QString nextSongPath = m_rotModel.getSinger(singerId).nextSongPath();
        if (nextSongPath != "") {
            if ((m_mediaBackendKar.state() == MediaBackend::PlayingState) && (m_settings.showSongInterruptionWarning())) {
                QMessageBox msgBox(this);
                auto *cb = new QCheckBox("Show this warning in the future");
                cb->setChecked(m_settings.showSongInterruptionWarning());
                msgBox.setIcon(QMessageBox::Warning);
                msgBox.setText("Interrupt currently playing karaoke song?");
                msgBox.setInformativeText(
                        "There is currently a karaoke song playing.  If you continue, the current song will be stopped.  Are you sure?");
                QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
                msgBox.addButton(QMessageBox::Cancel);
                msgBox.setCheckBox(cb);
                connect(cb, &QCheckBox::toggled, &m_settings, &Settings::setShowSongInterruptionWarning);
                msgBox.exec();
                if (msgBox.clickedButton() != yesButton) {
                    return;
                }
                m_k2kTransition = true;
            }
            if (m_mediaBackendKar.state() == MediaBackend::PausedState) {
                if (m_settings.karaokeAutoAdvance()) {
                    m_kAASkip = true;
                    cdgWindow->showAlert(false);
                }
                audioRecorder.stop();
                m_mediaBackendKar.stop(true);
            }
            //           play(nextSongPath);
            //           kAudioBackend.setPitchShift(m_rotModel.nextSongKeyChg(singerId));
            auto &singer = m_rotModel.getSinger(singerId);
            m_curSinger = singer.name;
            m_curArtist = singer.nextSongArtist();
            m_curTitle = singer.nextSongTitle();
            QString curSongId = singer.nextSongSongId();
            int curKeyChange = singer.nextSongKeyChg();

            if (!play(nextSongPath, m_k2kTransition))
                return;
            m_karaokeSongsModel.updateSongHistory(m_karaokeSongsModel.getIdForPath(nextSongPath));
            ui->labelArtist->setText(m_curArtist);
            ui->labelTitle->setText(m_curTitle);
            ui->labelSinger->setText(m_curSinger);
            if (m_settings.treatAllSingersAsRegs() || m_rotModel.getSinger(singerId).regular)
                m_historySongsModel.saveSong(m_curSinger, nextSongPath, m_curArtist, m_curTitle, curSongId,
                                             curKeyChange);
            m_mediaBackendKar.setPitchShift(curKeyChange);
            m_qModel.setPlayed(singer.nextSongQueueId());
            m_rotDelegate.setCurrentSinger(singerId);
            m_rotModel.setCurrentSinger(singerId);
            if (m_settings.rotationAltSortOrder()) {
                auto curSingerPos = m_rotModel.getSinger(singerId).position;
                m_curSingerOriginalPosition = curSingerPos;
                if (curSingerPos != 0) {
                    m_rotModel.singerMove(curSingerPos, 0);
                    ui->tableViewRotation->clearSelection();
                    ui->tableViewRotation->selectRow(0);
                }
            }
        }
    }
}

void MainWindow::tableViewRotationClicked(const QModelIndex &index) {
    if (index.column() == TableModelRotation::COL_DELETE) {
        if (m_settings.showSingerRemovalWarning()) {
            QMessageBox msgBox(this);
            auto *cb = new QCheckBox("Show this warning in the future");
            cb->setChecked(m_settings.showSingerRemovalWarning());
            msgBox.setIcon(QMessageBox::Warning);
            msgBox.setText("Are you sure you want to remove this singer?");
            msgBox.setInformativeText(
                    "Unless this singer is a tracked regular, you will be unable retrieve any queue data for this singer once they are deleted.");
            QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
            msgBox.addButton(QMessageBox::Cancel);
            msgBox.setCheckBox(cb);
            connect(cb, &QCheckBox::toggled, &m_settings, &Settings::setShowSingerRemovalWarning);
            msgBox.exec();
            if (msgBox.clickedButton() != yesButton) {
                return;
            }
        }
        int singerId = index.data(Qt::UserRole).toInt();
        m_logger->info("{} Singer id selected: {}", m_loggingPrefix, singerId);
        m_qModel.loadSinger(-1);
        if (m_rotModel.currentSinger() == singerId) {
            m_rotModel.setCurrentSinger(-1);
            m_rotDelegate.setCurrentSinger(-1);
        }
        m_rotModel.singerDelete(singerId);
        ui->tableViewRotation->clearSelection();
        ui->tableViewQueue->clearSelection();
        return;

    }
    if (index.column() == TableModelRotation::COL_REGULAR) {
        if (!m_rotModel.getSinger(index.data(Qt::UserRole).toInt()).regular) {
            QString name = index.sibling(index.row(), TableModelRotation::COL_NAME).data().toString();
            if (m_rotModel.historySingerExists(name)) {
                auto answer = QMessageBox::question(this,
                                                    "A regular singer with this name already exists!",
                                                    "There is already a regular singer saved with this name. Would you like to load "
                                                    "the matching regular singer's history for this singer?",
                                                    QMessageBox::StandardButtons(
                                                            QMessageBox::Yes | QMessageBox::Cancel),
                                                    QMessageBox::Cancel
                );
                if (answer == QMessageBox::Yes)
                    m_rotModel.singerMakeRegular(m_rotModel.getSingerByName(name).id);
            } else
                m_rotModel.singerMakeRegular(index.data(Qt::UserRole).toInt());
        } else {
            QMessageBox msgBox(this);
            msgBox.setText("Are you sure you want to disable regular tracking for this singer?");
            msgBox.setInformativeText(
                    "Doing so will not remove the regular singer entry, but it will prevent any changes made to the singer's queue from being saved to the regular singer until the regular singer is either reloaded or the rotation singer is re-merged with the regular singer.");
            QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
            msgBox.addButton(QMessageBox::Cancel);
            msgBox.exec();
            if (msgBox.clickedButton() == yesButton) {
                m_rotModel.singerDisableRegularTracking(index.data(Qt::UserRole).toInt());
            }
        }
    }
}

void MainWindow::tableViewQueueDoubleClicked(const QModelIndex &index) {
    if (!index.isValid())
        return;
    auto song = qvariant_cast<okj::QueueSong>(index.data(Qt::UserRole));
    auto singer = m_rotModel.getSinger(song.singerId);
    m_k2kTransition = false;
    if (m_mediaBackendKar.state() == MediaBackend::PlayingState) {
        if (m_settings.showSongInterruptionWarning()) {
            QMessageBox msgBox(this);
            auto *cb = new QCheckBox("Show this warning in the future");
            cb->setChecked(m_settings.showSongInterruptionWarning());
            msgBox.setIcon(QMessageBox::Warning);
            msgBox.setText("Interrupt currently playing karaoke song?");
            msgBox.setInformativeText(
                    "There is currently a karaoke song playing.  If you continue, the current song will be stopped.  Are you sure?");
            QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
            msgBox.addButton(QMessageBox::Cancel);
            msgBox.setCheckBox(cb);
            connect(cb, &QCheckBox::toggled, &m_settings, &Settings::setShowSongInterruptionWarning);
            msgBox.exec();
            if (msgBox.clickedButton() != yesButton) {
                return;
            }
        }
        m_k2kTransition = true;
        m_mediaBackendKar.stop();
        while (m_mediaBackendKar.state() == MediaBackend::PlayingState)
            QApplication::processEvents();
        if (m_settings.rotationAltSortOrder())
            m_rotModel.singerMove(0, static_cast<int>(m_rotModel.singerCount() -1), true);
    }
    else if (m_mediaBackendKar.state() == MediaBackend::PausedState) {
        if (m_settings.karaokeAutoAdvance()) {
            m_kAASkip = true;
            cdgWindow->showAlert(false);
        }
        audioRecorder.stop();
        m_mediaBackendKar.stop(true);
    }
    m_curSinger = singer.name;
    m_curArtist = song.artist;
    m_curTitle = song.title;
    if (!play(song.path, m_k2kTransition))
        return;
    ui->labelSinger->setText(singer.name);
    ui->labelArtist->setText(song.artist);
    ui->labelTitle->setText(song.title);
    m_karaokeSongsModel.updateSongHistory(song.dbSongId);
    if (m_settings.treatAllSingersAsRegs() || singer.regular)
        m_historySongsModel.saveSong(singer.name, song.path, song.artist, song.title, song.songId, song.keyChange);
    m_mediaBackendKar.setPitchShift(song.keyChange);
    m_qModel.setPlayed(song.id);
    m_rotModel.setCurrentSinger(singer.id);
    m_rotDelegate.setCurrentSinger(singer.id);
    if (m_settings.rotationAltSortOrder()) {
        // Need a new copy of the singer since the rotation has changed since we last grabbed them
        singer = m_rotModel.getSinger(singer.id);
        m_curSingerOriginalPosition = singer.position;
        if (singer.position != 0) {
            m_rotModel.singerMove(singer.position, 0);
            ui->tableViewRotation->clearSelection();
            ui->tableViewRotation->selectRow(0);
        }
    }
}

void MainWindow::actionExportRegularsTriggered() {
    auto exportDlg = new DlgRegularExport(m_karaokeSongsModel, this);
    exportDlg->setModal(true);
    exportDlg->show();
}

void MainWindow::actionImportRegularsTriggered() {
    auto iDialog = new DlgRegularImport(m_karaokeSongsModel, this);
    iDialog->setModal(true);
    iDialog->show();
}

void MainWindow::actionSettingsTriggered() {
    auto settingsDialog = new DlgSettings(m_mediaBackendKar, m_mediaBackendBm, m_songbookApi, this);
    settingsDialog->setModal(true);
    settingsDialog->setYoutubeFetcher(&m_youtubeFetcher);

    connect(settingsDialog, &DlgSettings::videoOffsetChanged, [&](auto offsetMs) {
        m_mediaBackendKar.setVideoOffset(offsetMs);
        m_mediaBackendBm.setVideoOffset(offsetMs);
    });
    connect(settingsDialog, &DlgSettings::requestServerEnableChanged, this, [&]() {
        ui->pushButtonIncomingRequests->setVisible(
            m_settings.appMode() == Settings::ClassicMode && m_settings.requestServerEnabled());
        refreshModeAwareLabels();
    });
    connect(settingsDialog, &DlgSettings::appModeChanged, this, [&](auto mode) {
        ui->pushButtonIncomingRequests->setVisible(
            mode == Settings::ClassicMode && m_settings.requestServerEnabled());
        refreshModeAwareLabels();
        m_embeddedApi.stop();
        if (mode == Settings::LocalMode && m_settings.embeddedApiEnabled()) {
            m_embeddedApi.start(static_cast<quint16>(m_settings.embeddedApiPort()),
                                QHostAddress(m_settings.embeddedApiBindAddress()));
            m_youtubeFetcher.start();
        }
    });
    connect(settingsDialog, &DlgSettings::rotationShowNextSongChanged, [&]() { autosizeRotationCols(); });
    connect(settingsDialog, &DlgSettings::rotationDurationSettingsModified, this, &MainWindow::updateRotationDuration);
    connect(settingsDialog, &DlgSettings::requestServerIntervalChanged, &m_songbookApi, &OKJSongbookAPI::setInterval);
    connect(settingsDialog, &DlgSettings::shortcutsChanged, this, &MainWindow::shortcutsUpdated);
    connect(settingsDialog, &DlgSettings::treatAllSingersAsRegsChanged, this, &MainWindow::treatAllSingersAsRegsChanged);
    connect(settingsDialog, &DlgSettings::enforceAspectRatioChanged, &m_mediaBackendKar, &MediaBackend::setEnforceAspectRatio);
    connect(settingsDialog, &DlgSettings::enforceAspectRatioChanged, &m_mediaBackendBm, &MediaBackend::setEnforceAspectRatio);
    connect(settingsDialog, &DlgSettings::karaokeAutoAdvanceChanged, ui->actionAutoplay_mode, &QAction::setChecked);
    connect(settingsDialog, &DlgSettings::karaokeNormalizeLoudnessChanged, this, [this](bool enabled) {
        ui->tableViewDB->setColumnHidden(TableModelKaraokeSongs::COL_GAIN, !enabled);
        if (enabled) {
            m_lazyGainUpdater->getGains();
        } else {
            m_lazyGainUpdater->stopWork();
            m_labelGainProgress.hide();
        }
    });
    connect(settingsDialog, &DlgSettings::audioUseFaderChanged, &m_mediaBackendKar, &MediaBackend::setUseFader);
    connect(settingsDialog, &DlgSettings::audioSilenceDetectChanged, &m_mediaBackendKar,
            &MediaBackend::setUseSilenceDetection);
    connect(settingsDialog, &DlgSettings::audioUseFaderChangedBm, &m_mediaBackendBm, &MediaBackend::setUseFader);
    connect(settingsDialog, &DlgSettings::audioSilenceDetectChangedBm, &m_mediaBackendBm,
            &MediaBackend::setUseSilenceDetection);
    connect(settingsDialog, &DlgSettings::audioDownmixChanged, &m_mediaBackendKar, &MediaBackend::setDownmix);
    connect(settingsDialog, &DlgSettings::audioDownmixChangedBm, &m_mediaBackendBm, &MediaBackend::setDownmix);
    connect(settingsDialog, &DlgSettings::applicationFontChanged, &m_itemDelegatePlSongs, &ItemDelegatePlaylistSongs::resizeIconsForFont);
    connect(settingsDialog, &DlgSettings::applicationFontChanged, &m_qDelegate, &ItemDelegateQueueSongs::resizeIconsForFont);
    connect(settingsDialog, &DlgSettings::applicationFontChanged, &m_rotDelegate, &ItemDelegateRotation::resizeIconsForFont);
    connect(settingsDialog, &DlgSettings::applicationFontChanged, &m_karaokeSongsModel, &TableModelKaraokeSongs::resizeIconsForFont);
    connect(settingsDialog, &DlgSettings::applicationFontChanged, &m_qModel, &TableModelQueueSongs::setFont);
    connect(settingsDialog, &DlgSettings::applicationFontChanged, &m_historySongsModel, &TableModelHistorySongs::setFont);
    connect(settingsDialog, &DlgSettings::applicationFontChanged, this, &MainWindow::appFontChanged);
    connect(settingsDialog, &DlgSettings::alertBgColorChanged, cdgWindow.get(), &DlgCdg::alertBgColorChanged);
    connect(settingsDialog, &DlgSettings::alertTxtColorChanged, cdgWindow.get(), &DlgCdg::alertTxtColorChanged);
    connect(settingsDialog, &DlgSettings::bgModeChanged, cdgWindow.get(), &DlgCdg::applyBackgroundImageMode);
    connect(settingsDialog, &DlgSettings::bgSlideShowDirChanged, cdgWindow.get(), &DlgCdg::applyBackgroundImageMode);
    connect(settingsDialog, &DlgSettings::cdgBgImageChanged, cdgWindow.get(), &DlgCdg::applyBackgroundImageMode);
    connect(settingsDialog, &DlgSettings::requestQrChanged, cdgWindow.get(), &DlgCdg::applyRequestQr);
    connect(settingsDialog, &DlgSettings::cdgOffsetsChanged, cdgWindow.get(), &DlgCdg::cdgOffsetsChanged);
    connect(settingsDialog, &DlgSettings::cdgRemainBgColorChanged, cdgWindow->durationWidget(), &TransparentWidget::setBackgroundColor);
    connect(settingsDialog, &DlgSettings::cdgRemainEnabledChanged, cdgWindow->durationWidget(), &TransparentWidget::setVisible);
    connect(settingsDialog, &DlgSettings::cdgRemainFontChanged, cdgWindow->durationWidget(), &TransparentWidget::setTextFont);
    connect(settingsDialog, &DlgSettings::cdgRemainTextColorChanged, cdgWindow->durationWidget(), &TransparentWidget::setTextColor);
    connect(settingsDialog, &DlgSettings::durationPositionReset, cdgWindow->durationWidget(), &TransparentWidget::resetPosition);
    connect(settingsDialog, &DlgSettings::karaokeAAAlertFontChanged, cdgWindow.get(), &DlgCdg::alertFontChanged);
    connect(settingsDialog, &DlgSettings::slideShowIntervalChanged, cdgWindow.get(), &DlgCdg::setSlideshowInterval);
    connect(settingsDialog, &DlgSettings::tickerBgColorChanged, cdgWindow.get(), &DlgCdg::tickerBgColorChanged);
    connect(settingsDialog, &DlgSettings::tickerEnableChanged, cdgWindow.get(), &DlgCdg::tickerEnableChanged);
    connect(settingsDialog, &DlgSettings::tickerEnableChanged, this, &MainWindow::rotationDataChanged);
    connect(settingsDialog, &DlgSettings::tickerFontChanged, cdgWindow.get(), &DlgCdg::tickerFontChanged);
    connect(settingsDialog, &DlgSettings::tickerSpeedChanged, cdgWindow.get(), &DlgCdg::tickerSpeedChanged);
    connect(settingsDialog, &DlgSettings::tickerTextColorChanged, cdgWindow.get(), &DlgCdg::tickerTextColorChanged);
    connect(settingsDialog, &DlgSettings::tickerOutputModeChanged, this, &MainWindow::rotationDataChanged);
    connect(settingsDialog, &DlgSettings::tickerCustomStringChanged, this, &MainWindow::rotationDataChanged);
    connect(settingsDialog, &DlgSettings::shortcutsChanged, this, &MainWindow::shortcutsUpdated);

    settingsDialog->show();
}


void MainWindow::songDroppedOnSinger(const int &singerId, const int &songId, const int &dropRow) {
    m_qModel.loadSinger(singerId);
    m_qModel.add(songId);
    ui->tableViewRotation->clearSelection();
    auto selectionModel = ui->tableViewRotation->selectionModel();
    QModelIndex topLeft;
    QModelIndex bottomRight;
    topLeft = m_rotModel.index(dropRow, 0, QModelIndex());
    bottomRight = m_rotModel.index(dropRow, 4, QModelIndex());
    QItemSelection selection(topLeft, bottomRight);
    selectionModel->select(selection, QItemSelectionModel::Select);
}

void MainWindow::tableViewQueueClicked(const QModelIndex &index) {
    if (index.column() == TableModelQueueSongs::COL_PATH) {
        if ((m_settings.showQueueRemovalWarning()) &&
            (!m_qModel.getPlayed(index.sibling(index.row(), TableModelQueueSongs::COL_ID).data().toInt()))) {
            QMessageBox msgBox(this);
            auto *cb = new QCheckBox("Show this warning in the future");
            cb->setChecked(m_settings.showQueueRemovalWarning());
            msgBox.setIcon(QMessageBox::Warning);
            msgBox.setText("Removing un-played song from queue");
            msgBox.setInformativeText("This song has not been played yet, are you sure you want to remove it?");
            QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
            msgBox.addButton(QMessageBox::Cancel);
            msgBox.setCheckBox(cb);
            connect(cb, &QCheckBox::toggled, &m_settings, &Settings::setShowQueueRemovalWarning);
            msgBox.exec();
            if (msgBox.clickedButton() == yesButton) {
                m_qModel.remove(index.sibling(index.row(), TableModelQueueSongs::COL_ID).data().toInt());
            }
        } else {
            m_qModel.remove(index.sibling(index.row(), TableModelQueueSongs::COL_ID).data().toInt());
        }
    }
}

void MainWindow::clearRotation() {
    if (m_testMode) {
        m_settings.setCurrentRotationPosition(-1);
        m_rotModel.clearRotation();
        m_rotDelegate.setCurrentSinger(-1);
        m_qModel.loadSinger(-1);
        return;
    }
    QMessageBox msgBox;
    msgBox.setText("Are you sure?");
    msgBox.setInformativeText(
            "This action will clear all rotation singers and queues. This operation can not be undone.");
    msgBox.setIcon(QMessageBox::Warning);
    msgBox.addButton(QMessageBox::Cancel);
    QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
    msgBox.exec();
    if (msgBox.clickedButton() == yesButton) {
        m_settings.setCurrentRotationPosition(-1);
        m_rotModel.clearRotation();
        m_rotDelegate.setCurrentSinger(-1);
        m_qModel.loadSinger(-1);
    }
}

void MainWindow::clearSingerQueue() {
    if (m_testMode) {
        m_qModel.removeAll();
        return;
    }
    QMessageBox msgBox;
    msgBox.setText("Are you sure?");
    msgBox.setInformativeText(
            "This action will clear all queued songs for the selected singer.  If the singer is a regular singer, it will delete their saved regular songs as well! This operation can not be undone.");
    msgBox.setIcon(QMessageBox::Warning);
    msgBox.addButton(QMessageBox::Cancel);
    QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
    msgBox.exec();
    if (msgBox.clickedButton() == yesButton) {
        m_qModel.removeAll();
    }
}

void MainWindow::spinBoxKeyValueChanged(const int &arg1) {
    m_mediaBackendKar.setPitchShift(arg1);
    if (arg1 > 0)
        ui->spinBoxKey->setPrefix("+");
    else
        ui->spinBoxKey->setPrefix("");
    QTimer::singleShot(20, this, [this]() {
        ui->spinBoxKey->findChild<QLineEdit *>()->deselect();
    });
}

void MainWindow::applyApiPitchChange(const int semitones) {
    // Driven through the spinbox rather than straight to setPitchShift so the KJ's
    // display follows a key the singer changed from their phone.
    ui->spinBoxKey->setValue(std::clamp(semitones, -12, 12));
}

// Only the singer can flag a newly downloaded video for early eviction.
void MainWindow::skipCurrentSongViaApi() {
    if (m_mediaBackendKar.state() != MediaBackend::PlayingState &&
        m_mediaBackendKar.state() != MediaBackend::PausedState) {
        // The song ended between the tap and this call. Nothing to skip, and stopping
        // now would cut off whoever the KJ has just started.
        return;
    }
    m_logger->info("{} Current singer skipped the rest of their song from the remote", m_loggingPrefix);
    // Has to be read before the pipeline is torn down - position() means nothing once
    // it is. This is the only caller that can tell a singer bailing out from a song
    // running out, so it is the only place the judgement can be made.
    noteEarlySkipForEviction(m_mediaBackendKar.position());
    m_kAASkip = false;
    cdgWindow->showAlert(false);
    audioRecorder.stop();
    if (m_settings.bmKCrossFade()) {
        m_mediaBackendBm.fadeIn(false);
        m_mediaBackendKar.stop();
    } else {
        m_mediaBackendKar.stop();
        m_mediaBackendBm.fadeIn();
    }
}

// A singer bailing out of a freshly downloaded video within the first few seconds is
// the clearest signal OpenKJ ever gets that the video was the wrong one - a lyric
// video, a cover, or no karaoke track at all. The person who chose it is the person
// who stopped it, and nobody else has had a chance to want it: it was fetched for
// this request and this is the only play it has ever had. So it goes back off the
// disk, and if the singer meant to sing it after all, asking again fetches it back.
//
// Only ever a cached video. A library file the KJ scanned in is theirs, and an early
// skip is nowhere near enough to start deleting from a collection.
void MainWindow::noteEarlySkipForEviction(const qint64 positionMs) {
    m_videoToEvictAfterStop.clear();
    if (!m_settings.youtubeDropOnEarlySkip())
        return;
    if (positionMs < 0 || positionMs >= kEarlySkipCutoffMs)
        return;

    const QString path = m_mediaBackendKar.loadedFilename();
    const QString videoId = videoIdForCachePath(path);
    if (videoId.isEmpty())
        return;

    // Returns no row for anything that isn't a fetched video, so a library song that
    // happens to be named like a video id still falls out here. plays is incremented
    // when a song starts, not when it finishes, so the play in progress is already
    // counted: 1 means this is the first and only time it has been on screen.
    QSqlQuery query;
    query.prepare("SELECT plays FROM dbsongs WHERE path = :path AND discid = :discid");
    query.bindValue(":path", path);
    query.bindValue(":discid", QString(kYoutubeDiscId));
    if (!query.exec() || !query.next())
        return;
    if (query.value(0).toInt() > 1) {
        m_logger->info("{} Keeping {} after an early skip - it has been sung before", m_loggingPrefix,
                       videoId.toStdString());
        return;
    }

    // Deferred rather than done here: the pipeline still holds the file open, and on
    // Windows the delete would simply fail. evict() runs once the backend reports it
    // has stopped.
    m_videoToEvictAfterStop = videoId;
}

void MainWindow::evictEarlySkippedVideo() {
    if (m_videoToEvictAfterStop.isEmpty())
        return;
    const QString videoId = m_videoToEvictAfterStop;
    m_videoToEvictAfterStop.clear();

    QString error;
    if (m_youtubeFetcher.evict(videoId, &error)) {
        m_logger->info("{} Deleted {} - the singer who requested it skipped out in the first {} seconds",
                       m_loggingPrefix, videoId.toStdString(), kEarlySkipCutoffMs / 1000);
        return;
    }
    // Not a failure worth bothering the KJ with - the video is still queued for
    // somebody, or the file is held open - but silence here would make the whole
    // feature look like it does nothing.
    m_logger->info("{} Kept {} after an early skip: {}", m_loggingPrefix, videoId.toStdString(),
                   error.toStdString());
}

void MainWindow::karaokeMediaBackend_pitchChanged(const int semitones) {
    // setPitchShift() runs on every song load, so this fires with the new song's
    // stored key before anyone has touched anything. Only a change made into a song
    // already in progress is worth putting on the singer screen.
    if (m_mediaBackendKar.state() != MediaBackend::PlayingState || m_mediaBackendKar.position() < 2000) {
        m_lastCuedPitch = semitones;
        return;
    }
    if (semitones == m_lastCuedPitch)
        return;

    const bool up = semitones > m_lastCuedPitch;
    m_lastCuedPitch = semitones;
    // Past both guards this is a real adjustment into a song already in progress,
    // whether the KJ made it here or the singer made it from their phone. Either
    // way it is worth remembering for the next time they sing this song.
    m_embeddedApi.commitLivePitch(semitones);
    cdgWindow->showPitchCue(semitones, up);
}

void MainWindow::karaokeMediaBackend_positionChanged(const qint64 &position) {
    if (m_mediaBackendKar.state() == MediaBackend::PlayingState) {
        if (!m_sliderPositionPressed) {
            ui->sliderProgress->setMaximum((int) m_mediaBackendKar.duration());
            ui->sliderProgress->setValue((int) position);
        }
        ui->labelElapsedTime->setText(MediaBackend::msToMMSS(position));
        ui->labelRemainTime->setText(MediaBackend::msToMMSS(m_mediaBackendKar.duration() - position));
        m_rotModel.setCurRemainSecs((int) (m_mediaBackendKar.duration() - position) / 1000);
    }
}

void MainWindow::karaokeMediaBackend_durationChanged(const qint64 &duration) {
    ui->labelTotalTime->setText(MediaBackend::msToMMSS(duration));
}

void MainWindow::karaokeMediaBackend_stateChanged(const MediaBackend::State &state) {
    if (m_shuttingDown)
        return;
    // Gain analysis decodes at full speed, so keep it off the CPU while a song is on
    // screen. Set before the early returns below so it can't be skipped.
    m_lazyGainUpdater->setPlaybackActive(state == MediaBackend::PlayingState);
    if (state == MediaBackend::StoppedState) {
        m_logger->info("{} MainWindow - audio backend state is now STOPPED", m_loggingPrefix);
        // A video can be playing before the demuxer reports its duration.
        if (m_lastAudioState == MediaBackend::StoppedState)
            return;
        m_logger->info("{} KAudio entered StoppedState", m_loggingPrefix);
        audioRecorder.stop();
        ui->labelArtist->setText("None");
        ui->labelTitle->setText("None");
        ui->labelSinger->setText("None");
        ui->labelElapsedTime->setText("0:00");
        ui->labelRemainTime->setText("0:00");
        ui->labelTotalTime->setText("0:00");
        ui->sliderProgress->setValue(0);
        ui->spinBoxTempo->setValue(100);
        ui->spinBoxKey->setValue(0);
        ui->pushButtonKeyDn->setEnabled(false);
        ui->pushButtonKeyUp->setEnabled(false);
        ui->pushButtonTempoDn->setEnabled(false);
        ui->pushButtonTempoUp->setEnabled(false);
        if (m_k2kTransition)
            return;
        m_lastAudioState = state;
        m_mediaBackendBm.fadeIn(false);
        if (m_settings.karaokeAutoAdvance()) {
            m_logger->info("{}  - Karaoke Autoplay is enabled", m_loggingPrefix);
            if (m_kAASkip) {
                m_kAASkip = false;
                m_logger->info("{}  - Karaoke Autoplay set to skip, bailing out", m_loggingPrefix);
            } else {
                okj::RotationSinger nextSinger;
                QString nextSongPath;

                int curSingerId = m_rotModel.currentSinger();

                int curPos = m_rotModel.getSinger(curSingerId).position;
                if (m_settings.rotationAltSortOrder())
                    curPos = m_curSingerOriginalPosition;
                if (curSingerId == -1)
                    curPos = static_cast<int>(m_rotModel.singerCount()) - 1;
                if (!findNextPlayableSinger(curPos, true, nextSinger, nextSongPath))
                    m_logger->info("{} KaraokeAA - No more songs to play, giving up", m_loggingPrefix);
                else {
                    m_kAANextSinger = nextSinger.id;
                    m_kAANextSongPath = nextSongPath;
                    m_logger->info("{} KaraokeAA - Will play: {} - {}", m_loggingPrefix,
                                   nextSinger.name.toStdString(), nextSongPath.toStdString());
                    m_logger->info("{} KaraokeAA - Starting {} second timer", m_loggingPrefix,
                                   m_settings.karaokeAATimeout());
                    m_timerKaraokeAA.start(m_settings.karaokeAATimeout() * 1000);
                    cdgWindow->setNextSinger(nextSinger.name);
                    cdgWindow->setNextSong(nextSinger.nextSongArtistTitle());
                    cdgWindow->setCountdownSecs(m_settings.karaokeAATimeout());
                    cdgWindow->showAlert(true);
                }
            }
        }
        if (m_settings.rotationAltSortOrder()) {
            m_rotModel.singerMove(0, static_cast<int>(m_rotModel.singerCount()) - 1);
            m_rotModel.setCurrentSinger(-1);
            m_rotDelegate.setCurrentSinger(-1);
            ui->tableViewRotation->clearSelection();
            ui->tableViewRotation->selectRow(0);
            m_rotModel.setCurRemainSecs(0);
        }
    }
    if (state == MediaBackend::EndOfMediaState) {
        m_logger->info("{} KAudio entered EndOfMediaState", m_loggingPrefix);
        audioRecorder.stop();
//        ipcClient->send_MessageToServer(KhIPCClient::CMD_FADE_IN);
        //m_mediaBackendBm.setVideoEnabled(true);
        m_mediaBackendKar.stop(true);
        m_mediaBackendBm.fadeIn(false);
    }
    if (state == MediaBackend::PausedState) {
        m_logger->info("{} KAudio entered PausedState", m_loggingPrefix);
        audioRecorder.pause();
    }
    if (state == MediaBackend::PlayingState) {
        m_logger->info("{} KAudio entered PlayingState", m_loggingPrefix);
        m_lastAudioState = state;
        //m_mediaBackendBm.setVideoEnabled(false);
        ui->pushButtonKeyUp->setEnabled(true);
        ui->pushButtonKeyDn->setEnabled(true);
        ui->pushButtonTempoDn->setEnabled(true);
        ui->pushButtonTempoUp->setEnabled(true);
    }
    if (state == MediaBackend::UnknownState) {
        m_logger->info("{} KAudio entered UnknownState", m_loggingPrefix);
    }
    rotationDataChanged();
}

void MainWindow::sfxAudioBackend_positionChanged(const qint64 &position) {
    ui->sliderSfxPos->setValue((int) position);
}

void MainWindow::sfxAudioBackend_durationChanged(const qint64 &duration) {
    ui->sliderSfxPos->setMaximum((int) duration);
}

void MainWindow::sfxAudioBackend_stateChanged(const MediaBackend::State &state) {
    if (state == MediaBackend::EndOfMediaState) {
        ui->sliderSfxPos->setValue(0);
        m_mediaBackendSfx.stop();
    }
    if (state == MediaBackend::StoppedState || state == MediaBackend::UnknownState)
        ui->sliderSfxPos->setValue(0);
}

void MainWindow::hasActiveVideoChanged() {
    ui->videoPreview->setHasActiveVideo(m_kHasActiveVideo);
    ui->videoPreviewBm->setHasActiveVideo(m_bmHasActiveVideo);
    cdgWindow->getVideoDisplay()->setHasActiveVideo(m_kHasActiveVideo);
    cdgWindow->getVideoDisplayBm()->setHasActiveVideo(m_bmHasActiveVideo);
    if (m_timerKaraokeAA.isActive() && m_settings.karaokeAAAlertEnabled())
        return;
    if (m_bmHasActiveVideo && !m_kHasActiveVideo) {
        cdgWindow->getVideoDisplay()->hide();
        cdgWindow->getVideoDisplayBm()->show();
        ui->videoPreview->hide();
        ui->videoPreviewBm->show();
    } else {
        cdgWindow->getVideoDisplay()->show();
        cdgWindow->getVideoDisplayBm()->hide();
        ui->videoPreview->show();
        ui->videoPreviewBm->hide();
    }
}

void MainWindow::rotationDataChanged() {
    if (m_shuttingDown)
        return;
    m_logger->trace("{} [{}] Called", m_loggingPrefix, __func__);
    auto st = std::chrono::high_resolution_clock::now();
    // The model's current singer can be moved from the remote admin, which has no
    // handle on the delegate that draws the mic icon.
    m_rotDelegate.setCurrentSinger(m_rotModel.currentSinger());
    if (m_settings.rotationShowNextSong())
        autosizeRotationCols();
    updateRotationDuration();
    QString sep = "•";
    requestsDialog->rotationChanged();
    QString statusBarText = "Singers: ";
    statusBarText += QString::number(m_rotModel.singerCount());
    m_labelSingerCount.setText(statusBarText);
    QString tickerText;
    auto singerCount = static_cast<int>(m_rotModel.singerCount());
    int curSingerId = m_rotModel.currentSinger();
    int curSingerPos = (curSingerId >= 0) ? m_rotModel.getSinger(curSingerId).position : -1;
    // upcoming singers in rotation order, only those with unplayed songs in their queue
    QStringList upcomingSingers;
    for (int i = 1; singerCount > 0 && i <= singerCount; i++) {
        const auto &singer = m_rotModel.getSingerAtPosition((curSingerPos + i) % singerCount);
        if (singer.id == curSingerId)
            continue;
        if (singer.numSongsUnsung() > 0)
            upcomingSingers.append(singer.name);
    }
    if (m_settings.tickerCustomString() != "") {
        tickerText += m_settings.tickerCustomString() + " " + sep + " ";
        // Both lookups can miss - an empty rotation, or a current singer id left over in
        // settings from a singer who has since been deleted - and a miss hands back the
        // model's placeholder singer, whose name would otherwise land in the ticker.
        const auto &curSinger = m_rotModel.getSinger(curSingerId);
        const auto &topSinger = m_rotModel.getSingerAtPosition(0);
        QString cs;
        if (curSinger.isValid())
            cs = curSinger.name;
        else if (topSinger.isValid())
            cs = topSinger.name;
        if (cs == "")
            cs = "[nobody]";
        QString ns = upcomingSingers.isEmpty() ? "[nobody]" : upcomingSingers.first();
        QString curArtistText = stripBracketedText(ui->labelArtist->text());
        QString curTitleText = stripBracketedText(ui->labelTitle->text());
        tickerText.replace("%cs", cs);
        tickerText.replace("%ns", ns);
        tickerText.replace("%rc", QString::number(singerCount));
        if (ui->labelArtist->text() == "None" && ui->labelTitle->text() == "None")
            tickerText.replace("%curSong", "None");
        else
            tickerText.replace("%curSong", curArtistText + " - " + curTitleText);
        tickerText.replace("%m_curArtist", curArtistText);
        tickerText.replace("%m_curTitle", curTitleText);
        tickerText.replace("%m_curSinger", cs);
        tickerText.replace("%nextSinger", ns);

    }
    if (m_settings.tickerShowRotationInfo()) {
        tickerText += "Singers: ";
        tickerText += QString::number(singerCount);
        tickerText += " " + sep + " Current: ";
        QString curSingerName = m_rotModel.getSinger(curSingerId).name;
        if (curSingerId < 0 || curSingerName == "")
            tickerText += "None ";
        else
            tickerText += curSingerName;
        int listSize;
        if (m_settings.tickerFullRotation() || (upcomingSingers.size() < m_settings.tickerShowNumSingers())) {
            listSize = static_cast<int>(upcomingSingers.size());
            if (listSize > 0)
                tickerText += " " + sep + " Upcoming: ";
        } else {
            listSize = m_settings.tickerShowNumSingers();
            tickerText += " " + sep + " Next ";
            tickerText += QString::number(listSize);
            tickerText += " Singers: ";
        }
        for (int i = 0; i < listSize; i++) {
            tickerText += QString::number(i + 1);
            tickerText += ") ";
            tickerText += upcomingSingers.at(i);
            if (i < listSize - 1)
                tickerText += " ";
        }
    }
    cdgWindow->setTickerText(tickerText);

    m_logger->trace("{} [{}] finished in {}ms",
                    m_loggingPrefix,
                    __func__,
                    std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - st).count()
    );
}

void MainWindow::silenceDetectedKar() {
    m_logger->info("{} Karaoke music silence detected", m_loggingPrefix);
    m_mediaBackendKar.rawStop();
    if (m_settings.karaokeAutoAdvance())
        m_kAASkip = false;
    m_mediaBackendBm.fadeIn();
}

void MainWindow::silenceDetectedBm() {
    if (m_mediaBackendBm.position() > 10000 && m_mediaBackendBm.position() < (m_mediaBackendBm.duration() - 3)) {
        m_logger->info("{} Break music silence detected, reporting EndOfMediaState to trigger playlist advance",
                       m_loggingPrefix);
        bmMediaStateChanged(MediaBackend::EndOfMediaState);
    }
}

void MainWindow::tableViewDBContextMenuRequested(const QPoint &pos) {
    QModelIndex index = ui->tableViewDB->indexAt(pos);
    if (!index.isValid())
        return;
    auto song = qvariant_cast<std::shared_ptr<okj::KaraokeSong>>(index.data(Qt::UserRole));
    QMenu contextMenu(this);
    contextMenu.addAction("Preview", [&]() {
        previewKaraokeSong(song->path);
    });
    contextMenu.addSeparator();
    if (m_settings.karaokeNormalizeLoudness()) {
        // Shown as a menu entry rather than only as a column so the measured value is
        // visible even with the column hidden or scrolled off.
        const QString gainText = std::isnan(song->gain)
                                         ? QString("not analyzed yet")
                                         : (std::fabs(song->gain) >= kGainSentinelThreshold
                                                    ? QString("analysis failed")
                                                    : QString::number(song->gain, 'f', 1) + " dB");
        contextMenu.addAction("Loudness: " + gainText)->setEnabled(false);
        contextMenu.addAction("Re-analyze loudness", [&]() {
            m_karaokeSongsModel.setSongGains({{song->path, std::numeric_limits<double>::quiet_NaN()}});
            m_lazyGainUpdater->reanalyze(song->path);
        });
        contextMenu.addSeparator();
    }
    contextMenu.addAction("Edit", [&] () { editSong(song); });
    if (song->bad) {
        // Only reachable from the bad songs view - everywhere else these are filtered out.
        contextMenu.addAction("Unmark bad", [&]() { unmarkSongBad(song); });
        contextMenu.addAction("Delete file from disk", [&]() { deleteSongFile(song); });
    } else {
        contextMenu.addAction("Mark bad", [&] () { markSongBad(song); });
    }
    contextMenu.exec(QCursor::pos());
}

void MainWindow::tableViewRotationContextMenuRequested(const QPoint &pos) {
    QModelIndex index = ui->tableViewRotation->indexAt(pos);
    if (index.isValid()) {
        m_rtClickRotationSingerId = index.data(Qt::UserRole).toInt();
        QMenu contextMenu(this);
        if (ui->tableViewRotation->selectionModel()->selectedRows().size() > 1) {
            contextMenu.addAction("Delete", &m_scutDeleteSinger, &QShortcut::activated);
        } else {
            contextMenu.addAction("Rename", this, &MainWindow::renameSinger);
            contextMenu.addAction("Set as top of rotation", [&]() {
                m_rotModel.setRotationTopSingerId(m_rtClickRotationSingerId);
            });
            // Singers can set this from their phone, but the KJ needs to be able
            // to undo it when someone marks themselves away and then vanishes.
            const bool paused = m_rotModel.getSinger(m_rtClickRotationSingerId).paused;
            contextMenu.addAction(paused ? "Mark as back" : "Mark as stepped away", [&, paused]() {
                m_rotModel.singerSetPaused(m_rtClickRotationSingerId, !paused);
            });
            // Offered only to singers who actually have a phone account - for anyone
            // else there is no password to reset and the entry would just confuse.
            if (m_embeddedApi.localUserExists(m_rotModel.getSinger(m_rtClickRotationSingerId).name)) {
                contextMenu.addAction("Reset phone password", this, &MainWindow::resetSingerPassword);
            }
        }
        contextMenu.exec(QCursor::pos());
    }
}

void MainWindow::sfxButtonContextMenuRequested([[maybe_unused]]const QPoint &pos) {
    auto *btn = (SoundFxButton *) sender();
    m_lastRtClickedSfxBtn.path = btn->buttonData().toString();
    m_lastRtClickedSfxBtn.name = btn->text();
    QMenu contextMenu(this);
    contextMenu.addAction("Remove", this, &MainWindow::removeSfxButton);
    contextMenu.exec(QCursor::pos());
}

void MainWindow::renameSinger() {
    bool ok;
    QString currentName = m_rotModel.getSinger(m_rtClickRotationSingerId).name;
    QString name = QInputDialog::getText(this, "Rename singer", "New name:", QLineEdit::Normal, currentName, &ok);
    if (!ok || name.isEmpty() || name == currentName)
        return;
    // Changing only the case is still the same singer, so it can't collide with itself.
    if (name.toLower() != currentName.toLower() && m_rotModel.singerExists(name)) {
        QMessageBox::warning(this, "Singer exists!", "A singer named " + name +
                                                     " already exists. Please choose a unique name and try again. The operation has been cancelled.",
                             QMessageBox::Ok);
        return;
    }
    if (!renameLocalUserForSinger(currentName, name))
        return;
    m_rotModel.singerSetName(m_rtClickRotationSingerId, name);
}

void MainWindow::resetSingerPassword() {
    const QString name = m_rotModel.getSinger(m_rtClickRotationSingerId).name;
    bool ok;
    // Shown in the clear rather than masked: the KJ has to read this back to the
    // singer standing in front of them, and it is a throwaway they can change from
    // their phone once they are in.
    const QString password = QInputDialog::getText(this,
                                                   "Reset phone password",
                                                   "New password for " + name +
                                                           ":\n\nRead it out to them - they can change it on their phone once "
                                                           "they're signed back in. This also signs out any phone still logged "
                                                           "in as them.",
                                                   QLineEdit::Normal,
                                                   QString(),
                                                   &ok);
    if (!ok || password.isEmpty())
        return;

    QString error;
    if (!m_embeddedApi.resetLocalUserPassword(name, password, &error)) {
        QMessageBox::warning(this, "Unable to reset password", error + " Nothing has been changed.", QMessageBox::Ok);
        return;
    }
    QMessageBox::information(this,
                             "Password reset",
                             name + " can now sign in with that password.",
                             QMessageBox::Ok);
}

bool MainWindow::renameLocalUserForSinger(const QString &currentName, const QString &newName) {
    QString error;
    if (m_embeddedApi.renameLocalUser(currentName, newName, &error))
        return true;
    QMessageBox::warning(this, "Unable to rename singer",
                         error + " Renaming only the rotation would leave the singer's phone holding the old "
                                 "name, which is how it finds them - so nothing has been changed.",
                         QMessageBox::Ok);
    return false;
}

void MainWindow::tableViewBmPlaylistContextMenu([[maybe_unused]]const QPoint &pos) {
    QMenu contextMenu(this);
    contextMenu.addAction("Delete", &m_scutDeletePlSong, &QShortcut::activated);
    contextMenu.exec(QCursor::pos());
}

void MainWindow::tableViewQueueContextMenuRequested(const QPoint &pos) {
    int selCount = ui->tableViewQueue->selectionModel()->selectedRows().size();
    if (selCount == 1) {
        QModelIndex index = ui->tableViewQueue->indexAt(pos);
        if (index.isValid()) {
            m_dbRtClickFile = index.sibling(index.row(), TableModelQueueSongs::COL_PATH).data().toString();
            m_rtClickQueueSongId = index.sibling(index.row(), 0).data().toInt();
            dlgKeyChange->setActiveSong(m_rtClickQueueSongId);
            QMenu contextMenu(this);
            contextMenu.addAction("Preview", [&] () {
                previewKaraokeSong(index.sibling(index.row(), TableModelQueueSongs::COL_PATH).data().toString());
            });
            contextMenu.addSeparator();
            contextMenu.addAction("Set Key Change", this, &MainWindow::setKeyChange);
            contextMenu.addAction("Toggle played", this, &MainWindow::toggleQueuePlayed);
            contextMenu.addSeparator();
            contextMenu.addAction("Delete", &m_scutDeleteSong, &QShortcut::activated);
            contextMenu.exec(QCursor::pos());
        }
    } else if (selCount > 1) {
        QMenu contextMenu(this);
        contextMenu.addAction("Set Played", this, &MainWindow::setMultiPlayed);
        contextMenu.addAction("Set Unplayed", this, &MainWindow::setMultiUnplayed);
        contextMenu.addSeparator();
        contextMenu.addAction("Delete", &m_scutDeleteSong, &QShortcut::activated);

        contextMenu.exec(QCursor::pos());
    }
}

void MainWindow::sliderProgressPressed() {
    m_sliderPositionPressed = true;
}

void MainWindow::sliderProgressReleased() {
    m_mediaBackendKar.setPosition(ui->sliderProgress->value());
    m_sliderPositionPressed = false;
}

void MainWindow::setKeyChange() {
    dlgKeyChange->show();
}

void MainWindow::toggleQueuePlayed() {
    m_qModel.setPlayed(m_rtClickQueueSongId, !m_qModel.getPlayed(m_rtClickQueueSongId));
    updateRotationDuration();
}

void MainWindow::previewKaraokeSong(const QString &path) {
    if (path.isEmpty())
        return;
    if (!QFile::exists(path)) {
        QMessageBox::warning(this, tr("Missing File!"),
                             "Specified karaoke file missing, preview aborted!\n\n" + path, QMessageBox::Ok);
        return;
    }
    auto *videoPreview = new DlgVideoPreview(path, this);
    if (m_testMode)
        videoPreview->setPlaybackTimeLimit(3);
    videoPreview->setAttribute(Qt::WA_DeleteOnClose);
    videoPreview->show();
}

MainWindow::ConflictOutcome MainWindow::resolveRenameConflict(const std::shared_ptr<okj::KaraokeSong> &song,
                                                              const QString &occupiedPath) {
    const QString occupantName = QFileInfo(occupiedPath).fileName();
    LibraryMerger merger(m_logger);
    LibraryMerger::Conflict conflict;
    QString error;
    if (!merger.inspect(song->id, song->path, occupiedPath, conflict, error)) {
        QMessageBox::warning(this, "Unable to rename file",
                             "A file called \"" + occupantName + "\" is already in that folder, and the two "
                             "could not be compared (" + error + "). Operation cancelled.");
        return ConflictOutcome::Cancelled;
    }

    const QString reviewDir = LibraryMerger::resolveReviewDir(conflict.loserMain);
    QMessageBox confirm(this);
    confirm.setIcon(QMessageBox::Question);
    confirm.setText("\"" + occupantName + "\" is already in that folder.");

    QString detail;
    if (conflict.disposal == LibraryMerger::Disposal::Recycled) {
        detail = "Its graphics are identical to this song's, so the two are the same track. Keeping "
                 "\"" + QFileInfo(conflict.winnerMain).fileName() + "\" and sending the spare to the Recycle "
                 "Bin.";
        if (conflict.promoteLoserAudio)
            detail += " The bigger of the two audio files is the one kept.";
    } else {
        detail = "The two share a name but their graphics differ, so they are different recordings. Nothing "
                 "will be deleted - \"" + QFileInfo(conflict.loserMain).fileName() + "\" and its audio are "
                 "moved to:\n\n" + reviewDir + "\n\nfor you to look at later.";
    }
    if (!conflict.losingAnOrphan()) {
        detail += "\n\nThis song's library entry is folded into the copy that is kept; queue entries, history "
                  "and favourites follow it.";
    } else {
        detail += "\n\nNothing has imported that file, so your song keeps its entry and gets the name.";
    }
    confirm.setInformativeText(detail);
    confirm.addButton(QMessageBox::Cancel);
    auto *mergeButton = confirm.addButton("Merge", QMessageBox::AcceptRole);
    confirm.exec();
    if (confirm.clickedButton() != mergeButton)
        return ConflictOutcome::Cancelled;

    // Same split the bulk cleanup uses: the row inside a transaction that can be
    // taken back, the files only once that has landed - the Recycle Bin does not
    // hand anything back on request.
    QSqlQuery transaction;
    transaction.exec("BEGIN TRANSACTION");
    if (!merger.foldRow(conflict, error) || !transaction.exec("COMMIT")) {
        transaction.exec("ROLLBACK");
        QMessageBox::warning(this, "Unable to merge",
                             "The two could not be merged (" + error + "). Nothing was changed.");
        return ConflictOutcome::Cancelled;
    }
    if (!merger.disposeFiles(conflict, reviewDir, error)) {
        QMessageBox::warning(this, "Merged, but the spare files are still there",
                             "The library entries were merged, but the spare files could not be moved (" + error
                                     + "). They are still on disk and will be imported again on the next "
                                       "library scan.");
    }

    return conflict.losingAnOrphan() ? ConflictOutcome::NameFreed : ConflictOutcome::SongWasMerged;
}

void MainWindow::editSong(const std::shared_ptr<okj::KaraokeSong>& song) {
    QSqlQuery query;
    bool isCdg = false;
    if (QFileInfo(song->path).suffix().toLower() == "cdg")
        isCdg = true;
    QString mediaFile;
    if (isCdg)
        mediaFile = findMatchingAudioFile(song->path);
    TableModelKaraokeSourceDirs model;
    SourceDir srcDir = model.getDirByPath(song->path);
    bool allowRename = true;
    bool showSongId = true;
    if (srcDir.getPattern() == SourceDir::AT || srcDir.getPattern() == SourceDir::TA)
        showSongId = false;
    if (srcDir.getPattern() == SourceDir::CUSTOM || srcDir.getPattern() == SourceDir::METADATA)
        allowRename = false;
    if (srcDir.getIndex() == -1) {
        allowRename = false;
        QMessageBox msgBoxErr;
        msgBoxErr.setText("Unable to find a configured source path containing the file.");
        msgBoxErr.setInformativeText(
                "You won't be able to rename the file.  To fix this, ensure that a source directory is configured in the database settings which contains this file.");
        msgBoxErr.setStandardButtons(QMessageBox::Ok);
        msgBoxErr.exec();
    }
    DlgEditSong dlg(song->artist, song->title, song->songid, showSongId, allowRename, this);
    int result = dlg.exec();
    if (result != QDialog::Accepted)
        return;
    if (song->artist == dlg.artist() && song->title == dlg.title() && song->songid == dlg.songId())
        return;
    if (dlg.renameFile()) {
        if (!QFileInfo(song->path).isWritable()) {
            QMessageBox msgBoxErr;
            msgBoxErr.setText("Unable to rename file");
            msgBoxErr.setInformativeText(
                    "Unable to rename file, your user does not have write permissions. Operation cancelled.");
            msgBoxErr.setStandardButtons(QMessageBox::Ok);
            msgBoxErr.exec();
            return;
        }
        if (isCdg) {
            if (!QFileInfo(mediaFile).isWritable()) {
                QMessageBox msgBoxErr;
                msgBoxErr.setText("Unable to rename file");
                msgBoxErr.setInformativeText(
                        "Unable to rename file, your user does not have write permissions. Operation cancelled.");
                msgBoxErr.setStandardButtons(QMessageBox::Ok);
                msgBoxErr.exec();
                return;
            }
        }
        QString newFn;
        QString newMediaFn;
        bool unsupported = false;
        switch (srcDir.getPattern()) {
            case SourceDir::SAT:
                newFn = dlg.songId() + " - " + dlg.artist() + " - " + dlg.title() + "." +
                        QFileInfo(song->path).suffix();
                if (isCdg)
                    newMediaFn = dlg.songId() + " - " + dlg.artist() + " - " + dlg.title() + "." +
                                 QFileInfo(mediaFile).suffix();
                break;
            case SourceDir::STA:
                newFn = dlg.songId() + " - " + dlg.title() + " - " + dlg.artist() + "." +
                        QFileInfo(song->path).suffix();
                if (isCdg)
                    newMediaFn = dlg.songId() + " - " + dlg.title() + " - " + dlg.artist() + "." +
                                 QFileInfo(mediaFile).suffix();
                break;
            case SourceDir::ATS:
                newFn = dlg.artist() + " - " + dlg.title() + " - " + dlg.songId() + "." +
                        QFileInfo(song->path).suffix();
                if (isCdg)
                    newMediaFn = dlg.artist() + " - " + dlg.title() + " - " + dlg.songId() + "." +
                                 QFileInfo(mediaFile).suffix();
                break;
            case SourceDir::TAS:
                newFn = dlg.title() + " - " + dlg.artist() + " - " + dlg.songId() + "." +
                        QFileInfo(song->path).suffix();
                if (isCdg)
                    newMediaFn = dlg.title() + " - " + dlg.artist() + " - " + dlg.songId() + "." +
                                 QFileInfo(mediaFile).suffix();
                break;
            case SourceDir::S_T_A:
                newFn = dlg.songId() + "_" + dlg.title() + "_" + dlg.artist() + "." +
                        QFileInfo(song->path).suffix();
                if (isCdg)
                    newMediaFn = dlg.songId() + "_" + dlg.title() + "_" + dlg.artist() + "." +
                                 QFileInfo(mediaFile).suffix();
                break;
            case SourceDir::AT:
                newFn = dlg.artist() + " - " + dlg.title() + "." + QFileInfo(song->path).suffix();
                if (isCdg)
                    newMediaFn = dlg.artist() + " - " + dlg.title() + "." + QFileInfo(mediaFile).suffix();
                break;
            case SourceDir::TA:
                newFn = dlg.title() + " - " + dlg.artist() + "." + QFileInfo(song->path).suffix();
                if (isCdg)
                    newMediaFn = dlg.title() + " - " + dlg.artist() + "." + QFileInfo(mediaFile).suffix();
                break;
            case SourceDir::CUSTOM:
            case SourceDir::METADATA:
                unsupported = true;
                break;
        }
        if (unsupported) {
            QMessageBox msgBoxErr;
            msgBoxErr.setText("Unable to rename file");
            msgBoxErr.setInformativeText(
                    "Unable to rename file, renaming custom and metadata based source files is not supported. Operation cancelled.");
            msgBoxErr.setStandardButtons(QMessageBox::Ok);
            msgBoxErr.exec();
            return;
        }
        // These used to be tested as bare filenames, which asks the working
        // directory rather than the song's folder - so a real collision sailed
        // past and turned into "an unknown error occurred" when the rename
        // failed. Both are absolute now.
        const QDir songDir = QFileInfo(song->path).absoluteDir();
        const QString newFilePath = songDir.absoluteFilePath(newFn);
        const QString newMediaPath = isCdg ? songDir.absoluteFilePath(newMediaFn) : QString();

        if (newFilePath != song->path) {
            // Fixing nothing but the capitalisation leaves the file looking like
            // it is standing in its own way, since Windows does not tell the two
            // names apart. Only the filesystem can separate that from a genuine
            // duplicate, which is what the two spellings would be on a
            // case-sensitive filesystem. QFile::rename copes with the case
            // change itself from there.
            const bool renamingOntoItself = LibraryMerger::sameFileOnDisk(newFilePath, song->path);

            if (!renamingOntoItself && QFile::exists(newFilePath)) {
                switch (resolveRenameConflict(song, newFilePath)) {
                    case ConflictOutcome::Cancelled:
                        return;
                    case ConflictOutcome::SongWasMerged:
                        // This song's row has been folded into the copy already
                        // holding the name, so there is nothing left to rename
                        // and nothing left to update.
                        m_karaokeSongsModel.loadData();
                        return;
                    case ConflictOutcome::NameFreed:
                        break;
                }
            }
            // A stray audio file on the wanted name with no CDG beside it is not
            // a duplicate song, so there is no pair to merge - just something in
            // the way. The companion follows the main file into a case-only
            // rename, where what is "in the way" is itself.
            const bool audioOntoItself = LibraryMerger::sameFileOnDisk(newMediaPath, mediaFile);
            if (isCdg && !mediaFile.isEmpty() && newMediaPath != mediaFile && !audioOntoItself
                && QFile::exists(newMediaPath)) {
                QMessageBox msgBoxErr;
                msgBoxErr.setText("Unable to rename file");
                msgBoxErr.setInformativeText(
                        "An audio file called \"" + newMediaFn + "\" is already in that folder and is not part "
                        "of a karaoke track OpenKJ knows about. Move it out of the way and try again. "
                        "Operation cancelled.");
                msgBoxErr.setStandardButtons(QMessageBox::Ok);
                msgBoxErr.exec();
                return;
            }

            if (!QFile::rename(song->path, newFilePath)) {
                QMessageBox msgBoxErr;
                msgBoxErr.setText("Error while renaming file!");
                msgBoxErr.setInformativeText("An unknown error occurred while renaming the file. Operation cancelled.");
                msgBoxErr.setStandardButtons(QMessageBox::Ok);
                msgBoxErr.exec();
                return;
            }
            if (isCdg && !mediaFile.isEmpty()) {
                if (!QFile::rename(mediaFile, newMediaPath)) {
                    // Never leave a CDG parted from its audio.
                    QFile::rename(newFilePath, song->path);
                    QMessageBox msgBoxErr;
                    msgBoxErr.setText("Error while renaming file!");
                    msgBoxErr.setInformativeText(
                            "An unknown error occurred while renaming the audio file. Operation cancelled.");
                    msgBoxErr.setStandardButtons(QMessageBox::Ok);
                    msgBoxErr.exec();
                    return;
                }
            }
        }
        m_logger->info("{} New filename: {}", m_loggingPrefix, newFn.toStdString());
        query.prepare(
                "UPDATE dbsongs SET artist = :artist, title = :title, discid = :songid, path = :path, filename = :filename, searchstring = :searchstring WHERE songid = :rowid");
        // Trimmed to keep browse-by-letter's prefix LIKE working - see dbInit() v109.
        QString newArtist = dlg.artist().trimmed();
        QString newTitle = dlg.title().trimmed();
        QString newSongId = dlg.songId();
        QString newPath = newFilePath;
        QString newSearchString =
                QFileInfo(newPath).completeBaseName() + " " + newArtist + " " + newTitle + " " + newSongId;
        query.bindValue(":artist", newArtist);
        query.bindValue(":title", newTitle);
        query.bindValue(":songid", newSongId);
        query.bindValue(":path", newPath);
        // DbUpdater stores the basename with its extension stripped, so matching
        // it keeps an edited row identical to one a fresh import would produce.
        query.bindValue(":filename", QFileInfo(newPath).completeBaseName());
        query.bindValue(":searchstring", newSearchString);
        query.bindValue(":rowid", song->id);
        query.exec();
        if (auto error = query.lastError(); error.type() != QSqlError::NoError) {
            m_logger->error("{} Database error: {}", m_loggingPrefix, error.text().toStdString());
            QMessageBox msgBoxErr;
            msgBoxErr.setText("Error while updating the database!");
            msgBoxErr.setInformativeText(query.lastError().text());
            msgBoxErr.setStandardButtons(QMessageBox::Ok);
            msgBoxErr.exec();
            return;
        } else {
            // dbSongs is the anchor, but queueSongs denormalizes the path at
            // insert and both history tables key their own lookups on it. Miss
            // any of them and the rows quietly orphan - the same set the bulk
            // name cleanup repoints in LibraryNameCleaner::repointSong.
            for (const auto &statement : {"UPDATE queuesongs SET path = :new WHERE path = :old",
                                          "UPDATE dbSongHistory SET filepath = :new WHERE filepath = :old",
                                          "UPDATE historySongs SET filepath = :new WHERE filepath = :old"}) {
                QSqlQuery repoint;
                repoint.prepare(statement);
                repoint.bindValue(":new", newPath);
                repoint.bindValue(":old", song->path);
                if (!repoint.exec())
                    m_logger->error("{} Could not repoint {}: {}", m_loggingPrefix, statement,
                                    repoint.lastError().text().toStdString());
            }
            QMessageBox msgBoxInfo;
            msgBoxInfo.setText("Edit successful");
            msgBoxInfo.setInformativeText("The file has been renamed and the database has been updated successfully.");
            msgBoxInfo.setStandardButtons(QMessageBox::Ok);
            msgBoxInfo.exec();
            m_karaokeSongsModel.loadData();
            return;
        }
    } else {
        query.prepare(
                "UPDATE dbsongs SET artist = :artist, title = :title, discid = :songid, searchstring = :searchstring WHERE songid = :rowid");
        // Trimmed to keep browse-by-letter's prefix LIKE working - see dbInit() v109.
        QString newArtist = dlg.artist().trimmed();
        QString newTitle = dlg.title().trimmed();
        QString newSongId = dlg.songId();
        QString newSearchString =
                QFileInfo(song->path).completeBaseName() + " " + newArtist + " " + newTitle + " " + newSongId;
        query.bindValue(":artist", newArtist);
        query.bindValue(":title", newTitle);
        query.bindValue(":songid", newSongId);
        query.bindValue(":searchstring", newSearchString);
        query.bindValue(":rowid", song->id);
        query.exec();
        if (auto error = query.lastError(); error.type() != QSqlError::NoError) {
            m_logger->error("{} Database error: {}", m_loggingPrefix, error.text().toStdString());
            QMessageBox msgBoxErr;
            msgBoxErr.setText("Error while updating the database!");
            msgBoxErr.setInformativeText(query.lastError().text());
            msgBoxErr.setStandardButtons(QMessageBox::Ok);
            msgBoxErr.exec();
            return;
        } else {
            QMessageBox msgBoxInfo;
            msgBoxInfo.setText("Edit successful");
            msgBoxInfo.setInformativeText("The database has been updated successfully.");
            msgBoxInfo.setStandardButtons(QMessageBox::Ok);
            msgBoxInfo.exec();
            m_karaokeSongsModel.loadData();
            return;
        }
    }
}

void MainWindow::markSongBad(const std::shared_ptr<okj::KaraokeSong>& song) {
    QMessageBox msgBox;
    QMessageBox msgBoxResult;
    msgBox.setWindowTitle("Mark song as bad?");
    msgBox.setText("Would you like mark the file as bad in the DB, or remove it from disk permanently?");
    msgBox.setIcon(QMessageBox::Question);
    msgBox.setInformativeText(song->path);
    auto markBadButton = msgBox.addButton(tr("Mark Bad"), QMessageBox::ActionRole);
    auto removeFileButton = msgBox.addButton(tr("Remove File"), QMessageBox::ActionRole);
    auto cancelButton = msgBox.addButton(QMessageBox::Cancel);
    msgBox.exec();
    if (msgBox.clickedButton() == markBadButton) {
        m_karaokeSongsModel.markSongBad(song->path);
        msgBoxResult.setText("File marked as bad and will no longer show up in searches.");
        msgBoxResult.setInformativeText(
                "Tick \"Bad songs\" next to the search box to see the songs you've marked, and to unmark "
                "or delete them.");
        msgBoxResult.setIcon(QMessageBox::Information);
        msgBoxResult.exec();
    } else if (msgBox.clickedButton() == removeFileButton) {
        deleteSongFile(song);
    }
}

void MainWindow::unmarkSongBad(const std::shared_ptr<okj::KaraokeSong> &song) {
    m_karaokeSongsModel.unmarkSongBad(song->path);
    m_logger->info("{} Song no longer marked bad: {}", m_loggingPrefix, song->path.toStdString());
}

void MainWindow::deleteSongFile(const std::shared_ptr<okj::KaraokeSong> &song) {
    QMessageBox confirm;
    confirm.setWindowTitle("Delete file from disk?");
    confirm.setText("Permanently delete this file from disk?");
    confirm.setIcon(QMessageBox::Warning);
    // A loose CDG is half a song, and removeBadSong takes its audio with it - say so
    // before the fact rather than reporting it afterwards.
    confirm.setInformativeText(song->path +
                               (QFileInfo(song->path).suffix().toLower() == "cdg"
                                        ? "\n\nThe matching audio file will be deleted too."
                                        : "") +
                               "\n\nThis cannot be undone.");
    confirm.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
    confirm.setDefaultButton(QMessageBox::Cancel);
    if (confirm.exec() != QMessageBox::Yes)
        return;

    QMessageBox msgBoxResult;
    switch (m_karaokeSongsModel.removeBadSong(song->path)) {
        case TableModelKaraokeSongs::DELETE_OK:
            m_logger->info("{} Deleted song file from disk: {}", m_loggingPrefix, song->path.toStdString());
            msgBoxResult.setText("File removed successfully");
            msgBoxResult.setIcon(QMessageBox::Information);
            msgBoxResult.exec();
            break;
        case TableModelKaraokeSongs::DELETE_FAIL:
            msgBoxResult.setText("Error while removing file");
            msgBoxResult.setIcon(QMessageBox::Warning);
            msgBoxResult.setInformativeText(
                    "Unable to remove the file.  Please check file permissions.\nOperation cancelled.");
            msgBoxResult.exec();
            break;
        case TableModelKaraokeSongs::DELETE_CDG_AUDIO_FAIL:
            msgBoxResult.setText("Error while removing file");
            msgBoxResult.setIcon(QMessageBox::Warning);
            msgBoxResult.setInformativeText(
                    "The cdg file was deleted, but there was an error while deleting the matching media file.  You will need to manually remove the file.");
            msgBoxResult.exec();
            break;
    }
}

void MainWindow::karaokeAATimerTimeout() {
    m_logger->info("{} KaraokeAA - timer timeout", m_loggingPrefix);
    m_timerKaraokeAA.stop();
    cdgWindow->showAlert(false);
    if (m_kAASkip) {
        m_logger->info("{} KaraokeAA - Aborted via stop button", m_loggingPrefix);
        m_kAASkip = false;
    } else {
        // Everything is read fresh rather than trusting what was picked when the
        // countdown started. The singer can reorder or remove their next song from their
        // phone in the meantime - the up-next alert invites exactly that - and the path
        // saved back then would play a song they took out, or play one song while
        // marking another as sung.
        const okj::RotationSinger singer = m_rotModel.getSinger(m_kAANextSinger);
        const QString songPath = (singer.isValid() && !singer.paused) ? singer.nextSongPath() : QString();
        if (!songPathIsPlayable(songPath)) {
            m_logger->info("{} KaraokeAA - {} no longer has a playable next song, picking again", m_loggingPrefix,
                           singer.name.toStdString());
            startAutoPlayIfIdle();
            return;
        }
        if (songPath != m_kAANextSongPath)
            m_logger->info("{} KaraokeAA - {}'s next song changed during the countdown, playing: {}",
                           m_loggingPrefix, singer.name.toStdString(), songPath.toStdString());
        const int queueSongId = singer.nextSongQueueId();
        const int keyChange = singer.nextSongKeyChg();
        const QString songId = singer.nextSongSongId();
        m_curSinger = singer.name;
        m_curArtist = singer.nextSongArtist();
        m_curTitle = singer.nextSongTitle();
        if (!play(songPath))
            return;
        ui->labelArtist->setText(m_curArtist);
        ui->labelTitle->setText(m_curTitle);
        ui->labelSinger->setText(m_curSinger);
        if (m_settings.treatAllSingersAsRegs() || singer.regular)
            m_historySongsModel.saveSong(m_curSinger, songPath, m_curArtist, m_curTitle, songId, keyChange);
        m_karaokeSongsModel.updateSongHistory(m_karaokeSongsModel.getIdForPath(songPath));
        m_mediaBackendKar.setPitchShift(keyChange);
        m_qModel.setPlayed(queueSongId);
        m_rotModel.setCurrentSinger(singer.id);
        m_rotDelegate.setCurrentSinger(singer.id);
        if (m_settings.rotationAltSortOrder()) {
            m_curSingerOriginalPosition = singer.position;
            if (singer.position != 0)
                m_rotModel.singerMove(singer.position, 0);
        }
    }
}

void MainWindow::timerButtonFlashTimeout() {
    static QString normalSS = " \
        QPushButton { \
            border: 2px solid #8f8f91; \
            border-radius: 6px; \
            background-color: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 1, stop: 0 #f6f7fa, stop: 1 #dadbde); \
            min-width: 80px; \
            padding-left: 5px; \
            padding-right: 5px; \
            padding-top: 3px; \
            padding-bottom: 3px; \
        } \
        QPushButton:pressed { \
            background-color: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 1, stop: 0 #dadbde, stop: 1 #f6f7fa); \
        } \
        QPushButton:flat { \
            border: none; /* no border for a flat push button */ \
        } \
        QPushButton:default { \
            border-color: navy; /* make the default button prominent */ \
        }";

    static QString blinkSS = " \
        QPushButton { \
            border: 2px solid #8f8f91; \
            border-radius: 6px; \
            background-color: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 1, stop: 0 #f6f700, stop: 1 #dadb00); \
            min-width: 80px; \
            padding-left: 5px; \
            padding-right: 5px; \
            padding-top: 3px; \
            padding-bottom: 3px; \
        } \
        QPushButton:pressed { \
            background-color: qlineargradient(x1: 0, y1: 0, x2: 0, y2: 1, stop: 0 #dadbde, stop: 1 #f6f7fa); \
        } \
        QPushButton:flat { \
            border: none; /* no border for a flat push button */ \
        } \
        QPushButton:default { \
            border-color: navy; /* make the default button prominent */ \
        } \
    ";

    if (requestsDialog->numRequests() > 0) {
        static bool flashed = false;
        if (m_settings.theme() != 0) {
            auto normal = this->palette().button().color();
            auto blink = QColor("yellow");
            auto blinkTxt = QColor("black");
            auto normalTxt = this->palette().buttonText().color();
            auto palette = QPalette(ui->pushButtonIncomingRequests->palette());
            palette.setColor(QPalette::Button, (flashed) ? normal : blink);
            palette.setColor(QPalette::ButtonText, (flashed) ? normalTxt : blinkTxt);
            ui->pushButtonIncomingRequests->setPalette(palette);
            ui->pushButtonIncomingRequests->setText(
                    QString("Requests (%1)").arg(requestsDialog->numRequests()));
            flashed = !flashed;
        } else {
            ui->pushButtonIncomingRequests->setText(
                    QString("Requests (%1)").arg(requestsDialog->numRequests()));
            ui->pushButtonIncomingRequests->setStyleSheet((flashed) ? normalSS : blinkSS);
            flashed = !flashed;
        }
        update();
    } else if (ui->pushButtonIncomingRequests->text() != "Requests" &&
               ui->pushButtonIncomingRequests->text() != "Classic Requests") {
        if (m_settings.theme() != 0) {
            ui->pushButtonIncomingRequests->setPalette(this->palette());
            refreshModeAwareLabels();
        } else {
            ui->pushButtonIncomingRequests->setStyleSheet(normalSS);
            refreshModeAwareLabels();
        }
        update();
    }
}

void MainWindow::bmAddPlaylist(const QString &title) {
    if (m_tableModelPlaylists->insertRow(m_tableModelPlaylists->rowCount())) {
        QModelIndex index = m_tableModelPlaylists->index(m_tableModelPlaylists->rowCount() - 1, 1);
        m_tableModelPlaylists->setData(index, title);
        m_tableModelPlaylists->submitAll();
        m_tableModelPlaylists->select();
        ui->comboBoxBmPlaylists->setCurrentIndex(index.row());
    }
}

void MainWindow::bmDbUpdated() {
    m_tableModelBreakSongs.loadDatabase();
    ui->comboBoxBmPlaylists->setCurrentIndex(0);
}

void MainWindow::bmDbCleared() {
    m_logger->info("{} bmDbCleared fired", m_loggingPrefix);
    m_tableModelBreakSongs.loadDatabase();
    bmAddPlaylist("Default");
    ui->comboBoxBmPlaylists->setCurrentIndex(0);
}

void MainWindow::bmMediaStateChanged(const MediaBackend::State &newState) {
    static MediaBackend::State lastState = MediaBackend::StoppedState;
    if (newState == lastState)
        return;
    lastState = newState;
    switch (newState) {
        case MediaBackend::StoppedState:
            resetBmLabels();
            break;
        case MediaBackend::EndOfMediaState: {
            if (ui->checkBoxBmBreak->isChecked()) {
                ui->checkBoxBmBreak->setChecked(false);
                m_mediaBackendBm.stop(true);
                resetBmLabels();
                return;
            }
            auto plSong = m_tableModelPlaylistSongs.getNextPlSong();
            if (plSong.has_value()) {
                m_mediaBackendBm.setMedia(plSong->get().path);
                m_tableModelPlaylistSongs.setCurrentPosition(plSong->get().position);
                m_logger->info("{} Break music auto-advancing to song: {}", m_loggingPrefix,
                               plSong->get().path.toStdString());
                m_mediaBackendBm.stop(true);
                m_mediaBackendBm.play();
                if (m_mediaBackendKar.state() == MediaBackend::PlayingState)
                    m_mediaBackendBm.fadeOutImmediate();
            } else {
                m_mediaBackendBm.stop(true);
                resetBmLabels();
            }
            break;
        }
        case MediaBackend::PlayingState: {
            auto plSong = m_tableModelPlaylistSongs.getCurrentSong();
            if (plSong.has_value())
                ui->labelBmPlaying->setText(plSong->get().artist + " - " + plSong->get().title);
            auto plNextSong = m_tableModelPlaylistSongs.getNextPlSong();
            if (!ui->checkBoxBmBreak->isChecked() && plNextSong.has_value())
                ui->labelBmNext->setText(plNextSong->get().artist + " - " + plNextSong->get().title);
            else
                ui->labelBmNext->setText("None - Breaking after current song");
            break;
        }
        case MediaBackend::PausedState:
            break;
        case MediaBackend::UnknownState:
            resetBmLabels();
            break;
    }
}

void MainWindow::bmMediaPositionChanged(const qint64 &position) {
    if (!m_sliderBmPositionPressed) {
        ui->sliderBmPosition->setValue((int) position);
    }
    ui->labelBmPosition->setText(QTime(0, 0, 0, 0).addMSecs((int) position).toString("m:ss"));
    ui->labelBmRemaining->setText(
            QTime(0, 0, 0, 0).addMSecs((int) (m_mediaBackendBm.duration() - position)).toString("m:ss"));
}

void MainWindow::bmMediaDurationChanged(const qint64 &duration) {
    ui->sliderBmPosition->setMaximum((int) duration);
    ui->labelBmDuration->setText(QTime(0, 0, 0, 0).addMSecs((int) duration).toString("m:ss"));
}

void MainWindow::tableViewBmPlaylistClicked(const QModelIndex &index) {
    if (index.column() == TableModelPlaylistSongs::COL_PATH) {
        if (m_tableModelPlaylistSongs.isCurrentlyPlayingSong(index.data(Qt::UserRole).toInt())) {
            if (m_mediaBackendBm.state() == MediaBackend::PlayingState ||
                m_mediaBackendBm.state() == MediaBackend::PausedState) {
                QMessageBox msgBox;
                msgBox.setWindowTitle("Unable to remove");
                msgBox.setText(
                        "The playlist song you are trying to remove is currently playing and can not be removed.");
                msgBox.exec();
                return;
            }
            m_tableModelPlaylistSongs.setCurrentPosition(-1);
            resetBmLabels();
        }
        m_tableModelPlaylistSongs.deleteSong(index.row());
        m_tableModelPlaylistSongs.savePlaylistChanges();
        if (m_tableModelPlaylistSongs.currentPosition() > index.row()) {
            m_tableModelPlaylistSongs.setCurrentPosition(m_tableModelPlaylistSongs.currentPosition() - 1);
        }
        if (ui->checkBoxBmBreak->isChecked()) {
            ui->labelBmNext->setText("None - Breaking after current song");
            return;
        }
        auto nextSong = m_tableModelPlaylistSongs.getNextPlSong();
        if (nextSong.has_value())
            ui->labelBmNext->setText(nextSong->get().artist + " - " + nextSong->get().title);
        else
            ui->labelBmNext->setText("None - Breaking after current song");
    }
}

void MainWindow::comboBoxBmPlaylistsIndexChanged(const int &index) {
    m_bmCurrentPlaylist = m_tableModelPlaylists->index(index, 0).data().toInt();
    m_tableModelPlaylistSongs.setCurrentPlaylist(m_bmCurrentPlaylist);
    auto nextPlSong = m_tableModelPlaylistSongs.getNextPlSong();
    if (nextPlSong.has_value())
        ui->labelBmNext->setText(nextPlSong->get().artist + " - " + nextPlSong->get().title);
    else
        ui->labelBmNext->setText("None - Breaking after current song");
    ui->tableViewBmPlaylist->clearSelection();
}

void MainWindow::checkBoxBmBreakToggled(const bool &checked) {
    if (!checked) {
        auto nextSong = m_tableModelPlaylistSongs.getNextPlSong();
        if (nextSong.has_value())
            ui->labelBmNext->setText(nextSong->get().artist + " - " + nextSong->get().title);
        return;
    }
    ui->labelBmNext->setText("None - Stopping after current song");
}

void MainWindow::tableViewBmDbDoubleClicked(const QModelIndex &index) {
    int songId = index.sibling(index.row(), 0).data().toInt();
    m_tableModelPlaylistSongs.addSong(songId);
    m_tableModelPlaylistSongs.savePlaylistChanges();
}

void MainWindow::buttonBmStopClicked() {
    m_mediaBackendBm.stop(false);
}

void MainWindow::searchBreakMusic() {
    m_tableModelBreakSongs.search(ui->lineEditBmSearch->text());
}

void MainWindow::tableViewBmPlaylistDoubleClicked(const QModelIndex &index) {
    if (m_mediaBackendBm.state() == MediaBackend::PlayingState || m_mediaBackendBm.state() == MediaBackend::PausedState)
        m_mediaBackendBm.stop(false);
    m_tableModelPlaylistSongs.setCurrentPosition(index.row());
    auto plSong = m_tableModelPlaylistSongs.getCurrentSong();
    if (!plSong.has_value())
        return;
    m_mediaBackendBm.setMedia(plSong->get().path);
    m_mediaBackendBm.play();
    if (m_mediaBackendKar.state() != MediaBackend::PlayingState)
        m_mediaBackendBm.fadeInImmediate();
}

void MainWindow::buttonBmPauseClicked(const bool &checked) {
    if (checked)
        m_mediaBackendBm.pause();
    else
        m_mediaBackendBm.play();
}

bool MainWindow::bmPlaylistExists(const QString &name) {
    for (int i = 0; i < m_tableModelPlaylists->rowCount(); i++) {
        if (m_tableModelPlaylists->index(i, 1).data().toString().toLower() == name.toLower())
            return true;
    }
    return false;
}

void MainWindow::actionDisplayMetadataToggled(const bool &arg1) {
    ui->tableViewBmDb->setColumnHidden(TableModelBreakSongs::COL_ARTIST, !arg1);
    ui->tableViewBmDb->setColumnHidden(TableModelBreakSongs::COL_TITLE, !arg1);
    ui->tableViewBmPlaylist->setColumnHidden(TableModelPlaylistSongs::COL_ARTIST, !arg1);
    ui->tableViewBmPlaylist->setColumnHidden(TableModelPlaylistSongs::COL_TITLE, !arg1);
    m_settings.bmSetShowMetadata(arg1);
    autosizeBmViews();
}

void MainWindow::actionDisplayFilenamesToggled(const bool &arg1) {
    ui->tableViewBmDb->setColumnHidden(TableModelBreakSongs::COL_FILENAME, !arg1);
    ui->tableViewBmPlaylist->setColumnHidden(TableModelPlaylistSongs::COL_FILENAME, !arg1);
    m_settings.bmSetShowFilenames(arg1);
    autosizeBmViews();
}

void MainWindow::actionPlaylistNewTriggered() {
    bool ok;
    QString title = QInputDialog::getText(this, tr("New Playlist"), tr("Playlist title:"), QLineEdit::Normal,
                                          tr("New Playlist"), &ok);
    if (ok && !title.isEmpty()) {
        bmAddPlaylist(title);
    }
}

void MainWindow::actionPlaylistImportTriggered() {
#ifdef Q_OS_LINUX
    QString importFile = QFileDialog::getOpenFileName(
            this,
            tr("Select playlist to import"),
            QStandardPaths::standardLocations(QStandardPaths::DocumentsLocation).at(0),
            tr("m3u playlist(*.m3u)"),
            nullptr,
            QFileDialog::DontUseNativeDialog
    );
#else
    QString importFile = QFileDialog::getOpenFileName(
            this,
            tr("Select playlist to import"),
            QStandardPaths::standardLocations(QStandardPaths::DocumentsLocation).at(0),
            tr("m3u playlist(*.m3u)"),
            nullptr
    );
#endif
    if (importFile != "") {
        QFileInfo fi(importFile);
        QString importPath = fi.absoluteDir().path();
        QStringList files;
        QFile textFile;
        textFile.setFileName(importFile);
        textFile.open(QFile::ReadOnly);
        QTextStream textStream(&textFile);
        while (true) {
            QString line = textStream.readLine();
            if (line.isNull())
                break;
            else {
                if (!line.startsWith("#"))
                    files.append(line.replace("\\", "/"));
            }
        }
        bool ok;
        QString plTitle = QInputDialog::getText(this, tr("New Playlist"), tr("Playlist title:"), QLineEdit::Normal,
                                                tr("New Playlist"), &ok);

        if (ok && !plTitle.isEmpty()) {
            if (!bmPlaylistExists(plTitle)) {
                if (m_tableModelPlaylists->insertRow(m_tableModelPlaylists->rowCount())) {
                    QModelIndex index = m_tableModelPlaylists->index(m_tableModelPlaylists->rowCount() - 1, 1);
                    m_tableModelPlaylists->setData(index, plTitle);
                    m_tableModelPlaylists->submitAll();
                    m_tableModelPlaylists->select();
                    ui->comboBoxBmPlaylists->setCurrentIndex(index.row());
                    m_tableModelPlaylistSongs.setCurrentPlaylist(
                            m_tableModelPlaylists->index(index.row(), 0).data().toInt());

                }
            }
        }
        QSqlQuery query;
        query.exec("BEGIN TRANSACTION");
        TagReader reader;
        for (int i = 0; i < files.size(); i++) {
            if (QFile(files.at(i)).exists()) {
                reader.setMedia(files.at(i).toLocal8Bit());
                QString duration = QString::number(reader.getDuration() / 1000);
                QString artist = reader.getArtist();
                QString title = reader.getTitle();
                QString filename = QFileInfo(files.at(i)).fileName();
                QString queryString =
                        "INSERT OR IGNORE INTO bmsongs (artist,title,path,filename,duration,searchstring) VALUES(\"" +
                        artist + "\",\"" + title + "\",\"" + files.at(i) + "\",\"" + filename + "\",\"" + duration +
                        "\",\"" + artist + title + filename + "\")";
                query.exec(queryString);
            } else if (QFile(importPath + "/" + files.at(i)).exists()) {
                reader.setMedia(importPath + "/" + files.at(i).toLocal8Bit());
                QString duration = QString::number(reader.getDuration() / 1000);
                QString artist = reader.getArtist();
                QString title = reader.getTitle();
                QString filename = QFileInfo(files.at(i)).fileName();
                QString path = importPath + "/" + files.at(i);
                QString searchstring = artist + " " + title + " " + filename;
                QString queryString = "INSERT OR IGNORE INTO bmsongs (artist,title,path,filename,duration,searchstring) VALUES(:artist,:title,:path,:filename,:duration,:searchstring)";
                query.prepare(queryString);
                query.bindValue(":artist", artist);
                query.bindValue(":title", title);
                query.bindValue(":path", path);
                query.bindValue(":filename", filename);
                query.bindValue(":duration", duration);
                query.bindValue(":searchstring", searchstring);
                query.exec();
            }
        }
        query.exec("COMMIT TRANSACTION");
        m_tableModelBreakSongs.loadDatabase();
        QApplication::processEvents();
        QList<int> songIds;
        for (int i = 0; i < files.size(); i++) {
            int songId = m_tableModelBreakSongs.getSongId(files.at(i));
            if (songId >= 0) {
                songIds.push_back(songId);
            } else {
                songId = m_tableModelBreakSongs.getSongId(importPath + "/" + files.at(i));
                if (songId >= 0) {
                    songIds.push_back(songId);
                }
            }
        }
        m_tableModelPlaylistSongs.setCurrentPlaylist(m_bmCurrentPlaylist);
        std::for_each(songIds.begin(), songIds.end(), [&](int songId) {
            m_tableModelPlaylistSongs.addSong(songId);
        });
        m_tableModelPlaylistSongs.savePlaylistChanges();
    }
}

void MainWindow::actionPlaylistExportTriggered() {
    QString defaultFilePath = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QDir::separator() +
                              ui->comboBoxBmPlaylists->currentText() + ".m3u";
    m_logger->debug("{} Default save location: {}", m_loggingPrefix, defaultFilePath.toStdString());
#ifdef Q_OS_LINUX
    QString saveFilePath = QFileDialog::getSaveFileName(
            this,
            tr("Select filename to save playlist as"),
            defaultFilePath,
            tr("m3u playlist(*.m3u)"),
            nullptr,
            QFileDialog::DontUseNativeDialog
    );
#else
    QString saveFilePath = QFileDialog::getSaveFileName(
            this,
            tr("Select filename to save playlist as"),
            defaultFilePath,
            tr("m3u playlist(*.m3u)"),
            nullptr
    );
#endif
    if (saveFilePath != "") {
        QFile file(saveFilePath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(this, tr("Error saving file"),
                                 tr("Unable to open selected file for writing.  Please verify that you have the proper permissions to write to that location."),
                                 QMessageBox::Close);
            return;
        }
        QTextStream out(&file);
        for (int i = 0; i < m_tableModelPlaylistSongs.rowCount(); i++) {
            out << m_tableModelPlaylistSongs.index(i, TableModelPlaylistSongs::COL_PATH).data().toString() << "\n";
        }
    }
}

void MainWindow::actionPlaylistDeleteTriggered() {
    QMessageBox msgBox;
    msgBox.setText("Are you sure?");
    msgBox.setInformativeText(
            "Are you sure you want to delete the current playlist?  If you have not exported it, you will not be able to undo this action!");
    msgBox.setIcon(QMessageBox::Warning);
    msgBox.addButton(QMessageBox::Cancel);
    QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
    msgBox.exec();
    if (msgBox.clickedButton() == yesButton) {
        QSqlQuery query;
        query.exec("DELETE FROM bmplsongs WHERE playlist == " +
                   QString::number(m_tableModelPlaylistSongs.currentPlaylist()));
        query.exec(
                "DELETE FROM bmplaylists WHERE playlistid == " +
                QString::number(m_tableModelPlaylistSongs.currentPlaylist()));
        m_tableModelPlaylists->select();
        if (m_tableModelPlaylists->rowCount() == 0) {
            bmAddPlaylist("Default");
        }
        ui->comboBoxBmPlaylists->setCurrentIndex(0);
        m_tableModelPlaylistSongs.setCurrentPlaylist(m_tableModelPlaylists->index(0, 0).data().toInt());
    }
}

void MainWindow::actionAboutTriggered() {
    QString title;
    QString text;
    QString date = QString::fromLocal8Bit(__DATE__) + " " + QString(__TIME__);
    title = "About OpenKJ";
    text =  "OpenKJ\nVersion: " + QString(OKJ_VERSION_STRING) + " " + QString(OKJ_VERSION_BRANCH);
    text += "\nLicense: GNU GPL v3+";
    text += "\nBuilt: " + date;
    text += "\n\nIncluded library info";
    text += "\n\nQt version: " + QString(QT_VERSION_STR);
    text += "\nLicense: GNU GPL v3";
    text += "\n\nGStreamer version: " + QString::number(GST_VERSION_MAJOR) + '.' + QString::number(GST_VERSION_MINOR) + '.' + QString::number(GST_VERSION_MICRO);
    text += "\nLicense: GNU LGPL v2.1";
    text += "\n\nspdlog version: " + QString::number(SPDLOG_VER_MAJOR) + '.' + QString::number(SPDLOG_VER_MINOR) + '.' + QString::number(SPDLOG_VER_PATCH);
    text += "\nLicense: MIT";
    text += "\n\nTagLib version: " + QString::number(TAGLIB_MAJOR_VERSION) + '.' + QString::number(TAGLIB_MINOR_VERSION) + '.' + QString::number(TAGLIB_PATCH_VERSION);
    text += "\nLicense: GNU LGPL v2.1";
    text += "\n\nMiniZ version: " + QString(MZ_VERSION);
    text += "\nLicense: MIT";
    QMessageBox::about(this, title, text);
}

void MainWindow::pushButtonMplxLeftToggled(const bool &checked) {
    if (!checked)
        return;
    m_settings.setMplxMode(Multiplex_LeftChannel);
    m_mediaBackendKar.setMplxMode(Multiplex_LeftChannel);

}

void MainWindow::pushButtonMplxBothToggled(const bool &checked) {
    if (!checked)
        return;
    m_settings.setMplxMode(Multiplex_Normal);
    m_mediaBackendKar.setMplxMode(Multiplex_Normal);
}

void MainWindow::pushButtonMplxRightToggled(const bool &checked) {
    if (!checked)
        return;
    m_settings.setMplxMode(Multiplex_RightChannel);
    m_mediaBackendKar.setMplxMode(Multiplex_RightChannel);
}

void MainWindow::lineEditSearchTextChanged(const QString &arg1) {
    if (!m_settings.progressiveSearchEnabled())
        return;
    ui->tableViewDB->scrollToTop();
    static QString lastVal;
    if (arg1.trimmed() != lastVal) {
        m_karaokeSongsModel.search(arg1);
        lastVal = arg1.trimmed();
    }
}

void MainWindow::setMultiPlayed() {
    QModelIndexList indexes = ui->tableViewQueue->selectionModel()->selectedIndexes();
    QModelIndex index;

            foreach(index, indexes) {
            if (index.column() == 0) {
                int queueId = index.sibling(index.row(), 0).data().toInt();
                m_logger->info("{} Selected row: {} - queueId: {}", m_loggingPrefix, index.row(), queueId);
                m_qModel.setPlayed(queueId);
            }
        }
}

void MainWindow::setMultiUnplayed() {
    QModelIndexList indexes = ui->tableViewQueue->selectionModel()->selectedIndexes();
    QModelIndex index;

            foreach(index, indexes) {
            if (index.column() == 0) {
                int queueId = index.sibling(index.row(), 0).data().toInt();
                m_logger->info("{} Selected row: {} - queueId: {}", m_loggingPrefix, index.row(), queueId);
                m_qModel.setPlayed(queueId, false);
            }
        }
}

void MainWindow::spinBoxTempoValueChanged(const int &arg1) {
    m_mediaBackendKar.setTempo(arg1);
    QTimer::singleShot(20, this, [this]() {
        ui->spinBoxTempo->findChild<QLineEdit *>()->deselect();
    });
}

void MainWindow::audioError(const QString &msg) {
    QMessageBox msgBox;
    msgBox.setTextFormat(Qt::RichText);
    msgBox.setText("Audio playback error! - " + msg);
    msgBox.setIcon(QMessageBox::Warning);
    msgBox.exec();
}

void MainWindow::closeEvent(QCloseEvent *event) {
    if (m_mediaBackendKar.state() == MediaBackend::PlayingState) {
        QMessageBox msgBox(this);
        msgBox.setIcon(QMessageBox::Warning);
        msgBox.setText("Are you sure you want to exit?");
        msgBox.setInformativeText(
                "There is currently a karaoke song playing.  If you continue, the current song will be stopped. Are you sure?");
        QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
        msgBox.addButton(QMessageBox::Cancel);
        msgBox.exec();
        if (msgBox.clickedButton() != yesButton) {
            event->ignore();
            return;
        }
    }
    if (!m_settings.cdgWindowFullscreen())
        m_settings.saveWindowState(cdgWindow.get());
    m_settings.setShowCdgWindow(cdgWindow->isVisible());
    cdgWindow->setVisible(false);
    dlgSongShop->setVisible(false);
    requestsDialog->setVisible(false);
    // Parentless, like the CDG window, so closing the main window doesn't take it with
    // it - and a visible top-level window left behind keeps the process alive.
    if (m_dlgQueueDisplay->isVisible()) {
        m_dlgQueueDisplay->close();
    }
    event->accept();
}

void MainWindow::sliderVolumeChanged(int value) {
    m_mediaBackendKar.setVolume(value);
    m_mediaBackendKar.fadeInImmediate();
}

void MainWindow::sliderBmVolumeChanged(int value) {
    m_mediaBackendBm.setVolume(value);
    if (m_mediaBackendKar.state() != MediaBackend::PlayingState)
        m_mediaBackendBm.fadeInImmediate();
}

void MainWindow::songDropNoSingerSel() {
    QMessageBox msgBox;
    msgBox.setText("No singer selected.  You must select a singer before you can add songs to a queue.");
    msgBox.setIcon(QMessageBox::Warning);
    msgBox.exec();
}

void MainWindow::newVersionAvailable(const QString &version) {
    QMessageBox msgBox;
    msgBox.setTextFormat(Qt::RichText);
    msgBox.setText("New version of OpenKJ is available: " + version);
    msgBox.setIcon(QMessageBox::Information);
    if (m_updateChecker->getOS() == "Linux") {
        msgBox.setInformativeText(
                "To install the update, please use your distribution's package manager or download and build the current source.");
    }
    if (m_updateChecker->getOS() == "Win32" || m_updateChecker->getOS() == "Win64") {
        msgBox.setInformativeText(
                "You can download the new version at <a href=https://openkj.org/software>https://openkj.org/software</a>");
    }
    if (m_updateChecker->getOS() == "MacOS") {
        msgBox.setInformativeText(
                "You can download the new version at <a href=https://openkj.org/software>https://openkj.org/software</a>");
    }
    msgBox.exec();
}

void MainWindow::filesDroppedOnQueue(const QList<QUrl> &urls, const int &singerId, const int &position) {
            foreach (QUrl url, urls) {
            QString file = url.toLocalFile();
            if (QFile(file).exists()) {
                if (file.endsWith(".zip", Qt::CaseInsensitive)) {
                    MzArchive archive(file);
                    if (!archive.isValidKaraokeFile()) {
                        QMessageBox msgBox;
                        msgBox.setWindowTitle("Invalid karaoke file!");
                        msgBox.setText("Invalid karaoke file dropped on queue");
                        msgBox.setIcon(QMessageBox::Warning);
                        msgBox.setInformativeText(file);
                        msgBox.exec();
                        continue;
                    }
                } else if (file.endsWith(".cdg", Qt::CaseInsensitive)) {
                    if (m_karaokeSongsModel.findCdgAudioFile(file) == QString()) {
                        QMessageBox msgBox;
                        msgBox.setWindowTitle("Invalid karaoke file!");
                        msgBox.setIcon(QMessageBox::Warning);
                        msgBox.setText("CDG file dropped on queue has no matching audio file");
                        msgBox.setInformativeText(file);
                        msgBox.exec();
                        continue;
                    }
                } else if (!file.endsWith(".mp4", Qt::CaseInsensitive) && !file.endsWith(".mkv", Qt::CaseInsensitive) &&
                           !file.endsWith(".avi", Qt::CaseInsensitive) && !file.endsWith(".m4v", Qt::CaseInsensitive)) {
                    QMessageBox msgBox;
                    msgBox.setWindowTitle("Invalid karaoke file!");
                    msgBox.setText(
                            "Unsupported file type dropped on queue.  Supported file types: mp3+g zip, cdg, mp4, mkv, avi");
                    msgBox.setIcon(QMessageBox::Warning);
                    msgBox.setInformativeText(file);
                    msgBox.exec();
                    continue;
                }
                m_logger->info("{} Karaoke file dropped. Singer: {} Pos: {} Path: {}", m_loggingPrefix, singerId,
                               position, file.toStdString());
                QFileInfo dFileInfo(file);

                okj::KaraokeSong droppedSong{
                        -1,
                        "--Dropped Song--",
                        "--dropped song--",
                        dFileInfo.completeBaseName(),
                        dFileInfo.completeBaseName().toLower(),
                        "!!DROPPED!!",
                        "!!dropped!!",
                        0,
                        dFileInfo.fileName(),
                        file,
                        "",
                        0,
                        QDateTime()
                };
                int songId = m_karaokeSongsModel.addSong(droppedSong);
                m_logger->info("{} addSong returned songid: {}", m_loggingPrefix, songId);
                if (songId == -1)
                    continue;
                m_qModel.insert(songId, position);
            }
        }
}

void MainWindow::appFontChanged(const QFont &font) {
    QApplication::setFont(font);
    ui->actionAbout->setFont(font);
    auto smallerFont = font;
    smallerFont.setPointSize(font.pointSize() - 2);
    auto smallerFontBold = smallerFont;
    smallerFontBold.setBold(true);
    ui->labelTotal->setFont(smallerFont);
    ui->labelTotalTime->setFont(smallerFont);
    ui->labelElapsed->setFont(smallerFont);
    ui->labelElapsedTime->setFont(smallerFont);
    ui->labelRemain->setFont(smallerFont);
    ui->labelRemainTime->setFont(smallerFont);
    ui->labelArtistHeader->setFont(smallerFontBold);
    ui->labelArtist->setFont(smallerFont);
    ui->labelTitleHeader->setFont(smallerFontBold);
    ui->labelTitle->setFont(smallerFont);
    ui->labelSingerHeader->setFont(smallerFontBold);
    ui->labelSinger->setFont(smallerFont);

    setFont(font);
    QFontMetrics fm(m_settings.applicationFont());
#if (QT_VERSION >= QT_VERSION_CHECK(5, 11, 0))
    int cvwWidth = std::max(300, fm.horizontalAdvance("Total: 00:00  Current:00:00  Remain: 00:00"));
#else
    int cvwWidth = std::max(300, fm.width("Total: 00:00  Current:00:00  Remain: 00:00"));
#endif
    m_logger->info("{} Resizing videoPreview to width: {}", m_loggingPrefix, cvwWidth);
    QSize mcbSize(fm.height(), fm.height());
    if (mcbSize.width() < 32) {
        mcbSize.setWidth(32);
        mcbSize.setHeight(32);
    }
    ui->buttonBmStop->resize(mcbSize);
    ui->buttonBmPause->resize(mcbSize);
    ui->buttonBmStop->setIconSize(mcbSize);
    ui->buttonBmPause->setIconSize(mcbSize);
    ui->buttonBmStop->setIcon(style()->standardIcon(QStyle::SP_MediaStop));
    ui->buttonBmPause->setIcon(style()->standardIcon(QStyle::SP_MediaPause));
    autosizeViews();
}

void MainWindow::autosizeRotationCols() {
    if (m_settings.rotationShowNextSong()) {
        ui->tableViewRotation->showColumn(TableModelRotation::COL_NEXT_SONG);
        ui->tableViewRotation->horizontalHeader()->setSectionResizeMode(TableModelRotation::COL_NAME,
                                                                        QHeaderView::Interactive);
        ui->tableViewRotation->horizontalHeader()->setSectionResizeMode(TableModelRotation::COL_NEXT_SONG,
                                                                        QHeaderView::Stretch);
    } else {
        ui->tableViewRotation->horizontalHeader()->setSectionResizeMode(TableModelRotation::COL_NAME,
                                                                        QHeaderView::Stretch);
        ui->tableViewRotation->hideColumn(TableModelRotation::COL_NEXT_SONG);
    }
}

void MainWindow::autosizeViews() {
    autosizeKaraokeDbCols();
    autosizeRotationCols();
    autosizeQueueCols();
    autosizeHistoryCols();
}

void MainWindow::autosizeKaraokeDbCols() const {
    // Toggling the mode on these to get the initial size then allowing manual resize
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_LASTPLAY, QHeaderView::ResizeToContents);
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_PLAYS, QHeaderView::ResizeToContents);
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_DURATION, QHeaderView::ResizeToContents);
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_ARTIST, QHeaderView::Stretch);
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_TITLE, QHeaderView::Stretch);
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_SONGID, QHeaderView::ResizeToContents);
    QApplication::processEvents();
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_ARTIST, QHeaderView::Interactive);
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_TITLE, QHeaderView::Interactive);
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_SONGID, QHeaderView::Interactive);
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_LASTPLAY, QHeaderView::Interactive);
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_PLAYS, QHeaderView::Interactive);
    ui->tableViewDB->horizontalHeader()->setSectionResizeMode(TableModelKaraokeSongs::COL_DURATION, QHeaderView::Interactive);
}

void MainWindow::autosizeQueueCols() {
    int fH = QFontMetrics(m_settings.applicationFont()).height();
    int iconWidth = fH + fH;
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_PATH, QHeaderView::Fixed);
    ui->tableViewQueue->horizontalHeader()->resizeSection(TableModelQueueSongs::COL_PATH, iconWidth);
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_ARTIST, QHeaderView::Stretch);
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_TITLE, QHeaderView::Stretch);
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_SONGID, QHeaderView::ResizeToContents);
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_DURATION, QHeaderView::ResizeToContents);
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_KEY, QHeaderView::ResizeToContents);
    QApplication::processEvents();
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_ARTIST, QHeaderView::Interactive);
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_TITLE, QHeaderView::Interactive);
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_SONGID, QHeaderView::Interactive);
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_DURATION, QHeaderView::Interactive);
    ui->tableViewQueue->horizontalHeader()->setSectionResizeMode(TableModelQueueSongs::COL_KEY, QHeaderView::Interactive);
}

void MainWindow::autosizeHistoryCols() {
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::LAST_SUNG, QHeaderView::ResizeToContents);
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::SUNG_COUNT, QHeaderView::ResizeToContents);
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::KEY_CHANGE, QHeaderView::ResizeToContents);
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::ARTIST, QHeaderView::Stretch);
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::TITLE, QHeaderView::Stretch);
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::SONGID, QHeaderView::ResizeToContents);
    QApplication::processEvents();
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::LAST_SUNG, QHeaderView::Interactive);
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::SUNG_COUNT, QHeaderView::Interactive);
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::KEY_CHANGE, QHeaderView::Interactive);
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::ARTIST, QHeaderView::Interactive);
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::TITLE, QHeaderView::Interactive);
    ui->tableViewHistory->horizontalHeader()->setSectionResizeMode(TableModelHistorySongs::SONGID, QHeaderView::Interactive);
}

void MainWindow::autosizeBmViews() {

    int fH = QFontMetrics(m_settings.applicationFont()).height();
    int iconWidth = fH + fH;
#if (QT_VERSION >= QT_VERSION_CHECK(5, 11, 0))
    int durationColSize = QFontMetrics(m_settings.applicationFont()).horizontalAdvance("Duration") + fH;
#else
    int durationColSize = QFontMetrics(m_settings.applicationFont()).width("Duration") + fH;
#endif
    // 4 = filename 1 = metadata artist 2 = metadata title

    int artistColSize = 0;
    int titleColSize = 0;
    int fileNameColSize = 0;
    int remainingSpace = ui->tableViewBmDb->width() - durationColSize - 15;
    if (m_settings.bmShowMetadata() && m_settings.bmShowFilenames()) {
        artistColSize = (int) ((float) remainingSpace * .25);
        titleColSize = (int) ((float) remainingSpace * .25);
        fileNameColSize = (int) ((float) remainingSpace * .5);
    } else if (m_settings.bmShowMetadata()) {
        artistColSize = (int) ((float) remainingSpace * .5);
        titleColSize = (int) ((float) remainingSpace * .5);
    } else if (m_settings.bmShowFilenames()) {
        fileNameColSize = remainingSpace;
    }
    ui->tableViewBmDb->horizontalHeader()->resizeSection(TableModelBreakSongs::COL_ARTIST, artistColSize);
    ui->tableViewBmDb->horizontalHeader()->resizeSection(TableModelBreakSongs::COL_TITLE, titleColSize);
    ui->tableViewBmDb->horizontalHeader()->resizeSection(TableModelBreakSongs::COL_FILENAME, fileNameColSize);
    ui->tableViewBmDb->horizontalHeader()->setSectionResizeMode(TableModelBreakSongs::COL_DURATION, QHeaderView::Fixed);
    ui->tableViewBmDb->horizontalHeader()->resizeSection(TableModelBreakSongs::COL_DURATION, durationColSize);


    remainingSpace = ui->tableViewBmPlaylist->width() - durationColSize - (iconWidth * 2) - 15;
    if (m_settings.bmShowMetadata() && m_settings.bmShowFilenames()) {
        artistColSize = (int) ((float) remainingSpace * .25);
        titleColSize = (int) ((float) remainingSpace * .25);
        fileNameColSize = (int) ((float) remainingSpace * .5);
    } else if (m_settings.bmShowMetadata()) {
        artistColSize = (int) ((float) remainingSpace * .5);
        titleColSize = (int) ((float) remainingSpace * .5);
    } else if (m_settings.bmShowFilenames()) {
        fileNameColSize = remainingSpace;
    }
    ui->tableViewBmPlaylist->horizontalHeader()->resizeSection(TableModelPlaylistSongs::COL_ARTIST, artistColSize);
    ui->tableViewBmPlaylist->horizontalHeader()->resizeSection(TableModelPlaylistSongs::COL_TITLE, titleColSize);
    ui->tableViewBmPlaylist->horizontalHeader()->resizeSection(TableModelPlaylistSongs::COL_FILENAME, fileNameColSize);
    ui->tableViewBmPlaylist->horizontalHeader()->resizeSection(TableModelPlaylistSongs::COL_DURATION, durationColSize);
    ui->tableViewBmPlaylist->horizontalHeader()->setSectionResizeMode(TableModelPlaylistSongs::COL_ID,
                                                                      QHeaderView::Fixed);
    ui->tableViewBmPlaylist->horizontalHeader()->resizeSection(TableModelPlaylistSongs::COL_ID, iconWidth);
    ui->tableViewBmPlaylist->horizontalHeader()->setSectionResizeMode(TableModelPlaylistSongs::COL_PATH,
                                                                      QHeaderView::Fixed);
    ui->tableViewBmPlaylist->horizontalHeader()->resizeSection(TableModelPlaylistSongs::COL_PATH, iconWidth);
}

void MainWindow::resizeEvent(QResizeEvent *event) {
    if (!m_initialUiSetupDone)
        return;
    QMainWindow::resizeEvent(event);
    autosizeViews();
    autosizeBmViews();
    if (ui->tabWidget->currentIndex() == 0) {
        autosizeViews();
        m_bNeedAutoSize = true;
        m_kNeedAutoSize = false;
    }
    if (ui->tabWidget->currentIndex() == 1) {
        autosizeBmViews();
        m_bNeedAutoSize = false;
        m_kNeedAutoSize = true;
    }
    m_settings.saveWindowState(this);
}

void MainWindow::tabWidgetCurrentChanged(const int &index) {
    if (m_bNeedAutoSize && index == 1) {
        autosizeBmViews();
        m_bNeedAutoSize = false;
    }
    if (m_kNeedAutoSize && index == 0) {
        autosizeViews();
        m_kNeedAutoSize = false;
    }
}

void MainWindow::bmDatabaseAboutToUpdate() {
    m_tableModelPlaylists->revertAll();
    m_tableModelPlaylists->setTable("");
}

void MainWindow::bmSongMoved(const int &oldPos, const int &newPos) {
    int curPlPos = m_tableModelPlaylistSongs.currentPosition();
    if (oldPos < curPlPos && newPos >= curPlPos)
        curPlPos--;
    else if (oldPos > curPlPos && newPos <= curPlPos)
        curPlPos++;
    else if (oldPos == curPlPos)
        curPlPos = newPos;
    m_tableModelPlaylistSongs.setCurrentPosition(curPlPos);
    auto nextPlSong = m_tableModelPlaylistSongs.getNextPlSong();
    if (!ui->checkBoxBmBreak->isChecked() && nextPlSong.has_value()) {
        ui->labelBmNext->setText(nextPlSong->get().artist + " - " + nextPlSong->get().title);
    } else
        ui->labelBmNext->setText("None - Breaking after current song");
}

void MainWindow::sliderBmPositionPressed() {
    m_logger->trace("{} BM slider down", m_loggingPrefix);
    m_sliderBmPositionPressed = true;
}

void MainWindow::sliderBmPositionReleased() {
    m_mediaBackendBm.setPosition(ui->sliderBmPosition->value());
    m_sliderBmPositionPressed = false;
    m_logger->trace("{} BM slider up.  Position: {}", m_loggingPrefix, ui->sliderBmPosition->value());
}

void MainWindow::sfxButtonPressed() {
    auto *btn = (SoundFxButton *) sender();
    m_mediaBackendSfx.setMedia(btn->buttonData().toString());
    m_mediaBackendSfx.setVolume(ui->sliderVolume->value());
    m_mediaBackendSfx.play();
}

void MainWindow::addSfxButtonPressed() {
#ifdef Q_OS_LINUX
    QString path = QFileDialog::getOpenFileName(
            this,
            "Select audio file",
            QStandardPaths::standardLocations(QStandardPaths::MusicLocation).at(0),
            "Audio (*.mp3 *.ogg *.wav *.wma)",
            nullptr,
            QFileDialog::DontUseNativeDialog
    );
#else
    QString path = QFileDialog::getOpenFileName(
            this,
            "Select audio file",
            QStandardPaths::standardLocations(QStandardPaths::MusicLocation).at(0),
            "Audio (*.mp3 *.ogg *.wav *.wma)",
            nullptr
    );
#endif
    if (path != "") {
        bool ok;
        QString btnLabel = QInputDialog::getText(this, tr("Button Text"), tr("Enter button text:"), QLineEdit::Normal,
                                             QString(), &ok);
        if (!ok || btnLabel.isEmpty())
            return;
        SfxEntry entry;
        entry.name = btnLabel;
        entry.path = path;
        m_settings.addSfxEntry(entry);
        addSfxButton(path, btnLabel);
    }

}

void MainWindow::stopSfxPlayback() {
    m_mediaBackendSfx.stop(true);
}

void MainWindow::removeSfxButton() {
    SfxEntryList entries = m_settings.getSfxEntries();
    SfxEntryList newEntries;
            foreach (SfxEntry entry, entries) {
            if (entry.name == m_lastRtClickedSfxBtn.name && entry.path == m_lastRtClickedSfxBtn.path)
                continue;
            newEntries.push_back(entry);
        }
    m_settings.setSfxEntries(newEntries);
    refreshSfxButtons();
}

void MainWindow::showAlert(const QString &title, const QString &message) {
    QMessageBox msgBox;
    msgBox.setWindowTitle(title);
    msgBox.setText(message);
    msgBox.exec();
}

void MainWindow::tableViewRotationCurrentChanged(const QModelIndex &cur, const QModelIndex &prev) {
    Q_UNUSED(prev)
    m_qModel.loadSinger(cur.data(Qt::UserRole).toInt());
    m_historySongsModel.loadSinger(m_rotModel.getSinger(cur.data(Qt::UserRole).toInt()).name);
    if (!m_settings.treatAllSingersAsRegs() && !cur.sibling(cur.row(), TableModelRotation::COL_REGULAR).data().toBool())
        ui->tabWidgetQueue->removeTab(1);
    else if (ui->tabWidgetQueue->count() == 1) {
        ui->tabWidgetQueue->addTab(m_historyTabWidget, "History");
    }
    ui->gbxQueue->setTitle(
            QString("Queue for " + cur.sibling(cur.row(), TableModelRotation::COL_NAME).data().toString()));
    if (!ui->tabWidgetQueue->isVisible()) {
        ui->tabWidgetQueue->setVisible(true);
        ui->labelNoSinger->setVisible(false);
        QApplication::processEvents();
        autosizeQueueCols();
        m_settings.restoreColumnWidths(ui->tableViewQueue);
    }
}

void MainWindow::updateRotationDuration() {
    QString text;
    int secs = m_rotModel.rotationDuration();
    if (secs > 0) {
        int hours = 0;
        int minutes = secs / 60;
        int seconds = secs % 60;
        if (seconds > 0)
            minutes++;
        if (minutes > 60) {
            hours = minutes / 60;
            minutes = minutes % 60;
            if (hours > 1)
                text = " Rotation Duration: " + QString::number(hours) + " hours " + QString::number(minutes) + " min";
            else
                text = " Rotation Duration: " + QString::number(hours) + " hour " + QString::number(minutes) + " min";
        } else
            text = " Rotation Duration: " + QString::number(minutes) + " min";
    } else
        text = " Rotation Duration: 0 min";
    m_labelRotationDuration.setText(text);

    // Piggy-backed on the rotation-duration tick rather than given a timer of its own:
    // this runs once a second whether or not the display is open, and it is the only
    // place that knows both the song actually on and whether it is still running.
    if (m_dlgQueueDisplay && m_dlgQueueDisplay->isVisible()) {
        const auto karState = m_mediaBackendKar.state();
        m_dlgQueueDisplay->setNowPlaying(m_curSinger, m_curArtist, m_curTitle,
                                         karState == MediaBackend::PlayingState ||
                                         karState == MediaBackend::PausedState);
        m_dlgQueueDisplay->refresh();
    }
}

void MainWindow::rotationSelectionChanged(const QItemSelection &selected, const QItemSelection &deselected) {
    if (selected.empty()) {
        m_logger->trace("{} Rotation Selection Cleared!", m_loggingPrefix);
        m_qModel.loadSinger(-1);
        ui->tableViewRotation->reset();
        ui->gbxQueue->setTitle("Queue");
        ui->tabWidgetQueue->setVisible(false);
        ui->labelNoSinger->setVisible(true);
    }
    m_logger->trace("{} Rotation Selection Changed", m_loggingPrefix);
}

void MainWindow::lineEditBmSearchChanged(const QString &arg1) {
    if (!m_settings.progressiveSearchEnabled())
        return;
    static QString lastVal;
    if (arg1.trimmed() != lastVal) {
        m_tableModelBreakSongs.search(arg1);
        lastVal = arg1.trimmed();
    }
}

void MainWindow::btnRotTopClicked() {
    auto indexes = ui->tableViewRotation->selectionModel()->selectedRows();
    std::vector<int> singerIds;
    std::for_each(indexes.begin(), indexes.end(), [&](QModelIndex index) {
        singerIds.emplace_back(index.data(Qt::UserRole).toInt());
    });
    std::for_each(singerIds.rbegin(), singerIds.rend(), [&](auto singerId) {
        m_rotModel.singerMove(m_rotModel.getSinger(singerId).position, 0);
    });
    auto topLeft = ui->tableViewRotation->model()->index(0, 0);
    auto bottomRight = ui->tableViewRotation->model()->index((int) singerIds.size() - 1, m_rotModel.columnCount(QModelIndex()) - 1);
    ui->tableViewRotation->clearSelection();
    ui->tableViewRotation->selectionModel()->select(QItemSelection(topLeft, bottomRight), QItemSelectionModel::Select);
    rotationDataChanged();
}

void MainWindow::btnRotUpClicked() {
    if (ui->tableViewRotation->selectionModel()->selectedRows().count() < 1)
        return;
    int curPos = ui->tableViewRotation->selectionModel()->selectedRows().at(0).row();
    if (curPos == 0)
        return;
    m_rotModel.singerMove(curPos, curPos - 1);
    ui->tableViewRotation->selectRow(curPos - 1);
    rotationDataChanged();
}

void MainWindow::btnRotDownClicked() {
    if (ui->tableViewRotation->selectionModel()->selectedRows().count() < 1)
        return;
    int curPos = ui->tableViewRotation->selectionModel()->selectedRows().at(0).row();
    if (curPos == m_rotModel.singerCount() - 1)
        return;
    m_rotModel.singerMove(curPos, curPos + 1);
    ui->tableViewRotation->selectRow(curPos + 1);
    rotationDataChanged();
}

void MainWindow::btnRotBottomClicked() {
    auto indexes = ui->tableViewRotation->selectionModel()->selectedRows();
    std::vector<int> singerIds;
    std::for_each(indexes.begin(), indexes.end(), [&](QModelIndex index) {
        singerIds.emplace_back(index.data(Qt::UserRole).toInt());
    });
    std::for_each(singerIds.begin(), singerIds.end(), [&](auto singerId) {
        m_rotModel.singerMove(m_rotModel.getSinger(singerId).position, m_rotModel.singerCount() - 1);
    });
    auto topLeft = ui->tableViewRotation->model()->index((int) (m_rotModel.singerCount() - singerIds.size()), 0);
    auto bottomRight = ui->tableViewRotation->model()->index(static_cast<int>(m_rotModel.singerCount() - 1), m_rotModel.columnCount(QModelIndex()) - 1);
    ui->tableViewRotation->clearSelection();
    ui->tableViewRotation->selectionModel()->select(QItemSelection(topLeft, bottomRight), QItemSelectionModel::Select);
    rotationDataChanged();
}

void MainWindow::btnQTopClicked() {
    auto indexes = ui->tableViewQueue->selectionModel()->selectedRows();
    std::vector<int> songIds;
    std::for_each(indexes.begin(), indexes.end(), [&](QModelIndex index) {
        songIds.emplace_back(index.data().toInt());
    });
    std::for_each(songIds.rbegin(), songIds.rend(), [&](auto songId) {
        m_qModel.moveSongId(songId, 0);
    });
    auto topLeft = ui->tableViewQueue->model()->index(0, 0);
    auto bottomRight = ui->tableViewQueue->model()->index((int) songIds.size() - 1, m_qModel.columnCount() - 1);
    ui->tableViewQueue->clearSelection();
    ui->tableViewQueue->selectionModel()->select(QItemSelection(topLeft, bottomRight), QItemSelectionModel::Select);
    rotationDataChanged();
}

void MainWindow::btnQUpClicked() {
    if (ui->tableViewQueue->selectionModel()->selectedRows().count() < 1)
        return;
    int curPos = ui->tableViewQueue->selectionModel()->selectedRows().at(0).row();
    if (curPos == 0)
        return;
    m_qModel.move(curPos, curPos - 1);
    ui->tableViewQueue->selectRow(curPos - 1);
    rotationDataChanged();
}

void MainWindow::btnQDownClicked() {
    if (ui->tableViewQueue->selectionModel()->selectedRows().count() < 1)
        return;
    int curPos = ui->tableViewQueue->selectionModel()->selectedRows().at(0).row();
    if (curPos == ui->tableViewQueue->model()->rowCount() - 1)
        return;
    m_qModel.move(curPos, curPos + 1);
    ui->tableViewQueue->selectRow(curPos + 1);
    rotationDataChanged();
}

void MainWindow::btnQBottomClicked() {
    auto indexes = ui->tableViewQueue->selectionModel()->selectedRows();
    std::vector<int> songIds;
    std::for_each(indexes.begin(), indexes.end(), [&](QModelIndex index) {
        songIds.emplace_back(index.data().toInt());
    });
    std::for_each(songIds.begin(), songIds.end(), [&](auto songId) {
        m_qModel.moveSongId(songId, m_qModel.rowCount() - 1);
    });
    auto topLeft = ui->tableViewQueue->model()->index((int) (m_qModel.rowCount() - songIds.size()), 0);
    auto bottomRight = ui->tableViewQueue->model()->index(m_qModel.rowCount() - 1, m_qModel.columnCount() - 1);
    ui->tableViewQueue->clearSelection();
    ui->tableViewQueue->selectionModel()->select(QItemSelection(topLeft, bottomRight), QItemSelectionModel::Select);
    rotationDataChanged();
}

void MainWindow::btnBmPlRandomizeClicked() {
    if (m_tableModelPlaylistSongs.rowCount() < 2)
        return;
    m_tableModelPlaylistSongs.randomizePlaylist();
}

void MainWindow::btnPlTopClicked() {
    auto indexes = ui->tableViewBmPlaylist->selectionModel()->selectedRows();
    std::vector<int> plSongIds;
    std::for_each(indexes.begin(), indexes.end(), [&](QModelIndex index) {
        plSongIds.emplace_back(index.data().toInt());
    });
    std::for_each(plSongIds.rbegin(), plSongIds.rend(), [&](auto plSongId) {
        m_tableModelPlaylistSongs.moveSong(m_tableModelPlaylistSongs.getSongPositionById(plSongId), 0);
    });
    m_tableModelPlaylistSongs.savePlaylistChanges();
    auto topLeft = ui->tableViewBmPlaylist->model()->index(0, 0);
    auto bottomRight = ui->tableViewBmPlaylist->model()->index((int) plSongIds.size() - 1, 7);
    ui->tableViewBmPlaylist->selectionModel()->select(QItemSelection(topLeft, bottomRight),
                                                      QItemSelectionModel::Select);
}

void MainWindow::btnPlUpClicked() {
    if (ui->tableViewBmPlaylist->selectionModel()->selectedRows().count() < 1)
        return;
    int curPos = ui->tableViewBmPlaylist->selectionModel()->selectedRows().at(0).row();
    if (curPos == 0)
        return;
    m_tableModelPlaylistSongs.moveSong(curPos, curPos - 1);
    m_tableModelPlaylistSongs.savePlaylistChanges();
    ui->tableViewBmPlaylist->selectRow(curPos - 1);
}

void MainWindow::btnPlDownClicked() {
    int maxPos = ui->tableViewBmPlaylist->model()->rowCount() - 1;
    if (ui->tableViewBmPlaylist->selectionModel()->selectedRows().count() < 1)
        return;
    int curPos = ui->tableViewBmPlaylist->selectionModel()->selectedRows().at(0).row();
    if (curPos == maxPos)
        return;
    m_tableModelPlaylistSongs.moveSong(curPos, curPos + 1);
    m_tableModelPlaylistSongs.savePlaylistChanges();
    ui->tableViewBmPlaylist->selectRow(curPos + 1);
}

void MainWindow::btnPlBottomClicked() {
    auto indexes = ui->tableViewBmPlaylist->selectionModel()->selectedRows();
    std::vector<int> plSongIds;
    std::for_each(indexes.begin(), indexes.end(), [&](QModelIndex index) {
        plSongIds.emplace_back(index.data().toInt());
    });
    std::for_each(plSongIds.begin(), plSongIds.end(), [&](auto plSongId) {
        m_tableModelPlaylistSongs.moveSong(m_tableModelPlaylistSongs.getSongPositionById(plSongId),
                                           m_tableModelPlaylistSongs.rowCount() - 1);
    });
    m_tableModelPlaylistSongs.savePlaylistChanges();
    auto topLeft = ui->tableViewBmPlaylist->model()->index(
            (int) (m_tableModelPlaylistSongs.rowCount() - plSongIds.size()), 0);
    auto bottomRight = ui->tableViewBmPlaylist->model()->index(m_tableModelPlaylistSongs.rowCount() - 1, 7);
    ui->tableViewBmPlaylist->selectionModel()->select(QItemSelection(topLeft, bottomRight),
                                                      QItemSelectionModel::Select);
}

void MainWindow::actionSoundClipsTriggered(const bool &checked) {
    if (checked) {
        ui->groupBoxSoundClips->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui->scrollAreaSoundClips->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui->scrollAreaWidgetContents->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        ui->verticalSpacerRtPanel->changeSize(0, 20, QSizePolicy::Ignored, QSizePolicy::Ignored);
    } else {
        ui->groupBoxSoundClips->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Ignored);
        ui->verticalSpacerRtPanel->changeSize(0, 20, QSizePolicy::Ignored, QSizePolicy::Expanding);
    }
    ui->groupBoxSoundClips->setVisible(checked);
    m_settings.setShowMainWindowSoundClips(checked);
}

void MainWindow::actionNowPlayingTriggered(const bool &checked) {
    ui->groupBoxNowPlaying->setVisible(checked);
    m_settings.setShowMainWindowNowPlaying(checked);
}

void MainWindow::actionVideoSmallTriggered() {
    ui->videoPreview->setMinimumSize(QSize(256, 144));
    ui->videoPreview->setMaximumSize(QSize(256, 144));
    ui->videoPreviewBm->setMinimumSize(QSize(256, 144));
    ui->videoPreviewBm->setMaximumSize(QSize(256, 144));
    ui->mediaFrame->setMaximumWidth(300);
    ui->mediaFrame->setMinimumWidth(300);
    m_settings.setMainWindowVideoSize(Settings::Small);
    QTimer::singleShot(15, this, [this]() { autosizeViews(); });
}

void MainWindow::actionVideoMediumTriggered() {
    ui->videoPreview->setMinimumSize(QSize(384, 216));
    ui->videoPreview->setMaximumSize(QSize(384, 216));
    ui->videoPreviewBm->setMinimumSize(QSize(384, 216));
    ui->videoPreviewBm->setMaximumSize(QSize(384, 216));
    ui->mediaFrame->setMaximumWidth(430);
    ui->mediaFrame->setMinimumWidth(430);
    m_settings.setMainWindowVideoSize(Settings::Medium);
    QTimer::singleShot(15, this, [this]() { autosizeViews(); });
}

void MainWindow::actionVideoLargeTriggered() {
    ui->videoPreview->setMinimumSize(QSize(512, 288));
    ui->videoPreview->setMaximumSize(QSize(512, 288));
    ui->videoPreviewBm->setMinimumSize(QSize(512, 288));
    ui->videoPreviewBm->setMaximumSize(QSize(512, 288));
    ui->mediaFrame->setMaximumWidth(560);
    ui->mediaFrame->setMinimumWidth(560);
    m_settings.setMainWindowVideoSize(Settings::Large);
    QTimer::singleShot(15, this, [this]() { autosizeViews(); });
}

void MainWindow::actionKaraokeTorture() {
#if (QT_VERSION >= QT_VERSION_CHECK(5, 10, 0))
    connect(&m_timerTest, &QTimer::timeout, [&]() {
        QApplication::beep();
        static int runs = 0;
        m_logger->info("{} Karaoke torture test timer timeout", m_loggingPrefix);
        m_logger->info("{} num songs in db: {}", m_loggingPrefix, m_karaokeSongsModel.rowCount(QModelIndex()));
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        auto dist = std::uniform_int_distribution<int>(0, m_karaokeSongsModel.rowCount(QModelIndex()) - 1);
        int randomNum = dist(rng);
        randomNum = 1;
        m_logger->info("{} randomNum: {}", m_loggingPrefix, randomNum);
        ui->tableViewDB->selectRow(randomNum);
        ui->tableViewDB->scrollTo(ui->tableViewDB->selectionModel()->selectedRows().at(0));
        play(m_karaokeSongsModel.getPath(
                     ui->tableViewDB->selectionModel()->selectedRows(TableModelKaraokeSongs::COL_ID).at(0).data().toInt()),
             true);
        ui->labelSinger->setText("Torture run (" + QString::number(++runs) + ")");
    });
    m_timerTest.start(4000);
#endif
}

void MainWindow::actionKAndBTorture() {
#if (QT_VERSION >= QT_VERSION_CHECK(5, 10, 0))
    connect(&m_timerTest, &QTimer::timeout, [&]() {
        QApplication::beep();
        static bool playing = false;
        static int runs = 0;
        if (playing) {
            buttonStopClicked();
            playing = false;
            ui->labelSinger->setText("Torture run (" + QString::number(runs) + ")");
            return;
        }
        m_logger->info("{} Karaoke torture test timer timeout", m_loggingPrefix);
        m_logger->info("{} num songs in db: {}", m_loggingPrefix, m_karaokeSongsModel.rowCount(QModelIndex()));
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        int randomNum = 0;
        if (m_karaokeSongsModel.rowCount(QModelIndex()) > 0) {
            auto dist = std::uniform_int_distribution<int>(0, m_karaokeSongsModel.rowCount(QModelIndex()) - 1);
            randomNum = dist(rng);
        }
        m_logger->info("{} randomNum: {}", m_loggingPrefix, randomNum);
        ui->tableViewDB->selectRow(randomNum);
        ui->tableViewDB->scrollTo(ui->tableViewDB->selectionModel()->selectedRows().at(0));
        play(ui->tableViewDB->selectionModel()->selectedRows(5).at(0).data().toString(), false);
        ui->labelSinger->setText("Torture run (" + QString::number(++runs) + ")");
        playing = true;
    });
    m_timerTest.start(2000);
#endif
}

void MainWindow::actionBurnIn() {
#if (QT_VERSION >= QT_VERSION_CHECK(5, 10, 0))
    m_testMode = true;
    emit ui->buttonClearRotation->clicked();
    for (auto i = 0; i < 21; i++) {
        auto singerName = "Test Singer " + QString::number(i);
        m_rotModel.singerAdd(singerName);
    }
    connect(&m_timerTest, &QTimer::timeout, [&]() {
        QApplication::beep();
        static bool playing = false;
        static int runs = 0;
        if (playing) {
            buttonStopClicked();
            playing = false;
            ui->labelSinger->setText("Torture run (" + QString::number(runs) + ")");
            return;
        }
        auto dist = std::uniform_int_distribution<int>(0, 19);
        m_rotModel.singerMove(dist(rng), dist(rng));
        ui->tableViewRotation->selectRow(dist(rng));
        int randomNum{0};
        if (m_karaokeSongsModel.rowCount(QModelIndex()) > 1) {
            dist = std::uniform_int_distribution<int>(0, m_karaokeSongsModel.rowCount(QModelIndex()) - 1);
            randomNum = dist(rng);
        }
        m_logger->info("{} randomNum: {}", m_loggingPrefix, randomNum);
        ui->tableViewDB->selectRow(randomNum);
        ui->tableViewDB->scrollTo(ui->tableViewDB->selectionModel()->selectedRows().at(0));
        emit ui->tableViewDB->doubleClicked(ui->tableViewDB->selectionModel()->selectedRows().at(0));
        ui->tableViewQueue->selectRow(m_qModel.rowCount() - 1);
        ui->tableViewQueue->scrollTo(ui->tableViewQueue->selectionModel()->selectedRows().at(0));
        if (m_qModel.rowCount() > 2) {
            dist = std::uniform_int_distribution<int>(0, m_qModel.rowCount() - 1);
            int newPos = dist(rng);
            m_qModel.move(m_qModel.rowCount() - 1, newPos);
            ui->tableViewQueue->selectRow(newPos);
            ui->tableViewQueue->scrollTo(ui->tableViewQueue->selectionModel()->selectedRows().at(0));
        }
        auto idx = ui->tableViewQueue->selectionModel()->selectedRows().at(0);
        emit ui->tableViewQueue->doubleClicked(idx);
        ui->tableViewQueue->selectRow(idx.row());
        playing = true;
        m_logger->info("{} Burn in test cycle: {}", m_loggingPrefix, ++runs);
    });
    m_timerTest.start(3000);
#endif
}

void MainWindow::actionPreviewBurnIn() {
#if (QT_VERSION >= QT_VERSION_CHECK(5, 10, 0))
    m_testMode = true;
    connect(&m_timerTest, &QTimer::timeout, [&]() {
        QApplication::beep();
        static bool playing = false;
        static int runs = 0;
        ui->labelSinger->setText("Preview burn-in run (" + QString::number(runs) + ")");
        int randomNum{0};
        if (m_karaokeSongsModel.rowCount(QModelIndex()) > 1)
        {
            auto dist = std::uniform_int_distribution<int>(0, m_karaokeSongsModel.rowCount(QModelIndex()) - 1);
            randomNum = dist(rng);
        }
        m_logger->info("{} randomNum: {}", m_loggingPrefix, randomNum);
        ui->tableViewDB->selectRow(randomNum);
        ui->tableViewDB->scrollTo(ui->tableViewDB->selectionModel()->selectedRows().at(0));
        auto selRow = ui->tableViewDB->selectionModel()->selectedRows().at(0);
        int songId = selRow.sibling(selRow.row(), TableModelKaraokeSongs::COL_ID).data().toInt();
        previewKaraokeSong(m_karaokeSongsModel.getPath(songId));
        m_logger->info("{} Preview burn-in test cycle: {}", m_loggingPrefix, ++runs);
    });
    m_timerTest.start(3250);
#endif
}

void MainWindow::actionCdgDecodeTorture() {
#if (QT_VERSION >= QT_VERSION_CHECK(5, 10, 0))
    connect(&m_timerTest, &QTimer::timeout, [&]() {
        QApplication::beep();
        static int runs = 0;
        m_logger->info("{} Karaoke torture test timer timeout", m_loggingPrefix);
        m_logger->info("{} num songs in db: {}", m_loggingPrefix, m_karaokeSongsModel.rowCount(QModelIndex()));
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        ui->tableViewDB->scrollToBottom();
        int randomNum{0};
        if (m_karaokeSongsModel.rowCount(QModelIndex()) > 0)
        {
            auto dist = std::uniform_int_distribution<int>(0, m_karaokeSongsModel.rowCount(QModelIndex()) - 1);
            randomNum = dist(rng);
        }
        m_logger->info("{} randomNum: {}", m_loggingPrefix, randomNum);
        ui->tableViewDB->selectRow(randomNum);
        ui->tableViewDB->scrollTo(ui->tableViewDB->selectionModel()->selectedRows().at(0));
        QString karaokeFilePath = ui->tableViewDB->selectionModel()->selectedRows(5).at(0).data().toString();
        if (!karaokeFilePath.endsWith("zip", Qt::CaseInsensitive) &&
            !karaokeFilePath.endsWith("cdg", Qt::CaseInsensitive)) {
            return;
        }
        if (karaokeFilePath.endsWith(".zip", Qt::CaseInsensitive)) {
            MzArchive archive(karaokeFilePath);
            if ((archive.checkCDG()) && (archive.checkAudio())) {
                if (archive.checkAudio()) {
                    if (!archive.extractAudio(m_mediaTempDir->path(), "tmp" + archive.audioExtension())) {
                        return;
                    }
                    if (!archive.extractCdg(m_mediaTempDir->path(), "tmp.cdg")) {
                        return;
                    }
                    QString audioFile = m_mediaTempDir->path() + QDir::separator() + "tmp" + archive.audioExtension();
                    QString cdgFile = m_mediaTempDir->path() + QDir::separator() + "tmp.cdg";
                    m_logger->info("{} Extracted audio file size: {}", m_loggingPrefix, QFileInfo(audioFile).size());
                    m_logger->info("{} Setting karaoke backend source file to: {}", m_loggingPrefix,
                                   audioFile.toStdString());
                    m_mediaBackendKar.setMediaCdg(cdgFile, audioFile);
                    //m_mediaBackendKar.testCdgDecode(); // todo: andth
                }
            } else {
                return;
            }
        } else if (karaokeFilePath.endsWith(".cdg", Qt::CaseInsensitive)) {
            QString cdgTmpFile = "tmp.cdg";
            QString audTmpFile = "tmp.mp3";
            QFile cdgFile(karaokeFilePath);
            if (!cdgFile.exists() || cdgFile.size() == 0) {
                return;
            }
            QString audioFilename = findMatchingAudioFile(karaokeFilePath);
            if (audioFilename == "") {
                return;
            }
            QFile audioFile(audioFilename);
            if (audioFile.size() == 0) {
                return;
            }
            cdgFile.copy(m_mediaTempDir->path() + QDir::separator() + cdgTmpFile);
            QFile::copy(audioFilename, m_mediaTempDir->path() + QDir::separator() + audTmpFile);
            m_mediaBackendKar.setMediaCdg(m_mediaTempDir->path() + QDir::separator() + cdgTmpFile,
                                          m_mediaTempDir->path() + QDir::separator() + audTmpFile);
            // m_mediaBackendKar.testCdgDecode(); // todo: andth
        }
        ui->labelSinger->setText("Torture run (" + QString::number(++runs) + ")");
    });
    m_timerTest.start(2000);
#endif
}

void MainWindow::writeGstPipelineDiagramToDisk() {
    QString outputFolder = QStandardPaths::standardLocations(QStandardPaths::PicturesLocation).at(0);
    m_mediaBackendKar.writePipelinesGraphToFile(outputFolder);
    m_mediaBackendBm.writePipelinesGraphToFile(outputFolder);
    m_mediaBackendSfx.writePipelinesGraphToFile(outputFolder);
}

void MainWindow::comboBoxSearchTypeIndexChanged(int index) {
    switch (index) {
        case 1:
            m_karaokeSongsModel.setSearchType(TableModelKaraokeSongs::SEARCH_TYPE_ARTIST);
            break;
        case 2:
            m_karaokeSongsModel.setSearchType(TableModelKaraokeSongs::SEARCH_TYPE_TITLE);
            break;
        default:
            m_karaokeSongsModel.setSearchType(TableModelKaraokeSongs::SEARCH_TYPE_ALL);
            break;
    }
}

void MainWindow::actionDocumentation() {
    QDesktopServices::openUrl(QUrl("https://docs.openkj.org"));
}

void MainWindow::buttonHistoryPlayClicked() {
    auto selRows = ui->tableViewHistory->selectionModel()->selectedRows();
    if (selRows.empty())
        return;
    auto index = selRows.at(0);
    m_k2kTransition = false;
    if (m_mediaBackendKar.state() == MediaBackend::PlayingState) {
        if (m_settings.showSongInterruptionWarning()) {
            QMessageBox msgBox(this);
            auto *cb = new QCheckBox("Show this warning in the future");
            cb->setChecked(m_settings.showSongInterruptionWarning());
            msgBox.setIcon(QMessageBox::Warning);
            msgBox.setText("Interrupt currently playing karaoke song?");
            msgBox.setInformativeText(
                    "There is currently a karaoke song playing.  If you continue, the current song will be stopped.  Are you sure?");
            QPushButton *yesButton = msgBox.addButton(QMessageBox::Yes);
            msgBox.addButton(QMessageBox::Cancel);
            msgBox.setCheckBox(cb);
            connect(cb, &QCheckBox::toggled, &m_settings, &Settings::setShowSongInterruptionWarning);
            msgBox.exec();
            if (msgBox.clickedButton() != yesButton) {
                return;
            }
        }
        m_k2kTransition = true;
    }
    if (m_mediaBackendKar.state() == MediaBackend::PausedState) {
        if (m_settings.karaokeAutoAdvance()) {
            m_kAASkip = true;
            cdgWindow->showAlert(false);
        }
        audioRecorder.stop();
        m_mediaBackendKar.stop(true);
    }
    int curSingerId = m_rotModel.getSingerByName(m_historySongsModel.currentSingerName()).id;
    m_curSinger = m_rotModel.getSinger(curSingerId).name;
    m_curArtist = index.sibling(index.row(), 3).data().toString();
    m_curTitle = index.sibling(index.row(), 4).data().toString();
    QString curSongId = index.sibling(index.row(), 5).data().toString();
    QString filePath = index.sibling(index.row(), 2).data().toString();
    int curKeyChange = index.sibling(index.row(), 6).data().toInt();
    ui->labelSinger->setText(m_curSinger);
    ui->labelArtist->setText(m_curArtist);
    ui->labelTitle->setText(m_curTitle);
    if (!play(filePath, m_k2kTransition))
        return;
    m_karaokeSongsModel.updateSongHistory(m_karaokeSongsModel.getIdForPath(filePath));
    if (m_settings.treatAllSingersAsRegs() || m_rotModel.getSinger(curSingerId).regular)
        m_historySongsModel.saveSong(m_curSinger, filePath, m_curArtist, m_curTitle, curSongId, curKeyChange);
    m_mediaBackendKar.setPitchShift(curKeyChange);
    m_rotModel.setCurrentSinger(curSingerId);
    m_rotDelegate.setCurrentSinger(curSingerId);
    if (m_settings.rotationAltSortOrder()) {
        auto curSingerPos = m_rotModel.getSinger(curSingerId).position;
        m_curSingerOriginalPosition = curSingerPos;
        if (curSingerPos != 0)
            m_rotModel.singerMove(curSingerPos, 0);
    }
}

void MainWindow::buttonHistoryToQueueClicked() {
    auto selRows = ui->tableViewHistory->selectionModel()->selectedRows();
    if (selRows.empty())
        return;

    std::for_each(selRows.begin(), selRows.end(), [&](auto index) {
        auto path = index.sibling(index.row(), 2).data().toString();
        int curSingerId = m_rotModel.getSingerByName(m_historySongsModel.currentSingerName()).id;
        int key = index.sibling(index.row(), 6).data().toInt();
        int dbSongId = m_karaokeSongsModel.getIdForPath(path);
        if (dbSongId == -1) {
            QMessageBox::warning(this,
                                 "Unable to add history song",
                                 "Unable to find a matching song in the database for the selected "
                                 "history song.  This usually happens when a file that was once in "
                                 "OpenKJ's database has been removed or renamed outside of OpenKJ\n\n"
                                 "Song: " + path
            );
            return;
        }
        m_qModel.songAddSlot(dbSongId, curSingerId, key);
    });
    ui->tableViewHistory->clearSelection();
    ui->tabWidgetQueue->setCurrentIndex(0);
}

void MainWindow::tableViewHistoryDoubleClicked([[maybe_unused]]const QModelIndex &index) {
    switch (ui->comboBoxHistoryDblClick->currentIndex()) {
        case 0:
            buttonHistoryToQueueClicked();
            break;
        case 1:
            buttonHistoryPlayClicked();
            break;
    }
}

void MainWindow::tableViewHistoryContextMenu(const QPoint &pos) {
    int selCount = ui->tableViewHistory->selectionModel()->selectedRows().size();
    if (selCount == 1) {
        QModelIndex index = ui->tableViewHistory->indexAt(pos);
        if (index.isValid()) {
            QMenu contextMenu(this);
            contextMenu.addAction("Preview", [&]() {
                QString filename = index.sibling(index.row(), 2).data().toString();
                if (!QFile::exists(filename)) {
                    QMessageBox::warning(this, tr("Missing File!"),
                                         "Specified karaoke file missing, preview aborted!\n\n" + m_dbRtClickFile,
                                         QMessageBox::Ok);
                    return;
                }
                auto *videoPreview = new DlgVideoPreview(filename, this);
                videoPreview->setAttribute(Qt::WA_DeleteOnClose);
                videoPreview->show();
            });
            contextMenu.addAction("Play", this, &MainWindow::buttonHistoryPlayClicked);
            contextMenu.addAction("Add to queue", this, &MainWindow::buttonHistoryToQueueClicked);
            contextMenu.addSeparator();
            contextMenu.addAction("Delete", [&]() {
                QMessageBox msgBox;
                msgBox.setText("Delete song from singer history?");
                msgBox.setIcon(QMessageBox::Warning);
                msgBox.setInformativeText("Are you sure you want to remove this song from the singer's history?");
                msgBox.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
                msgBox.setDefaultButton(QMessageBox::Cancel);
                int ret = msgBox.exec();
                if (ret == QMessageBox::Cancel)
                    return;
                int songIndex = index.sibling(index.row(), 0).data().toInt();
                m_historySongsModel.deleteSong(songIndex);
                ui->tableViewHistory->clearSelection();
            });
            contextMenu.exec(QCursor::pos());
        }
    } else if (selCount > 1) {
        QMenu contextMenu(this);
        contextMenu.addAction("Add to queue", this, &MainWindow::buttonHistoryToQueueClicked);
        contextMenu.addSeparator();
        contextMenu.addAction("Delete", [&]() {
            QMessageBox msgBox;
            msgBox.setText("Delete songs from singer history?");
            msgBox.setIcon(QMessageBox::Warning);
            msgBox.setInformativeText("Are you sure you want to remove these songs from the singer's history?");
            msgBox.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
            msgBox.setDefaultButton(QMessageBox::Cancel);
            int ret = msgBox.exec();
            if (ret == QMessageBox::Cancel)
                return;
            auto indexes = ui->tableViewHistory->selectionModel()->selectedRows();
            std::for_each(indexes.rbegin(), indexes.rend(), [&](QModelIndex index) {
                m_historySongsModel.deleteSong(index.data().toInt());
            });
            ui->tableViewHistory->clearSelection();
        });

        contextMenu.exec(QCursor::pos());
    }
}

void MainWindow::actionBreakMusicTorture() {
    m_tableModelPlaylists->select();
    bmAddPlaylist("torture");
    m_tableModelPlaylists->select();
    ui->comboBoxBmPlaylists->setCurrentText("torture");
    ui->tableViewBmDb->selectAll();
    auto mimeData = m_tableModelBreakSongs.mimeData(ui->tableViewBmDb->selectionModel()->selectedIndexes());
    auto throwaway = m_tableModelPlaylistSongs.dropMimeData(mimeData, Qt::CopyAction, 0, 3, QModelIndex());

    connect(&m_timerTest, &QTimer::timeout, [&]() {
        QApplication::beep();
        static int runs = 0;
        m_logger->info("{} Karaoke torture test timer timeout", m_loggingPrefix);
        ui->tableViewBmPlaylist->selectRow(0);
        tableViewBmPlaylistDoubleClicked(ui->tableViewBmPlaylist->selectionModel()->selectedRows().at(0));
        m_logger->info("{} test runs: ", m_loggingPrefix, ++runs);
    });
    m_timerTest.start(2000);
}

void MainWindow::tableViewBmDbClicked([[maybe_unused]]const QModelIndex &index) {
#ifdef Q_OS_WIN
    ui->tableViewBmPlaylist->setAttribute(Qt::WA_AcceptDrops, false);
    ui->tableViewBmPlaylist->setAttribute(Qt::WA_AcceptDrops, true);
#endif
}

void MainWindow::resetBmLabels() {
    ui->labelBmPlaying->setText("None");
    ui->labelBmNext->setText("None");
    ui->labelBmDuration->setText("00:00");
    ui->labelBmRemaining->setText("00:00");
    ui->labelBmPosition->setText("00:00");
    ui->sliderBmPosition->setValue(0);
}

void MainWindow::actionBurnInEosJump() {
#if (QT_VERSION >= QT_VERSION_CHECK(5, 10, 0))
    m_testMode = true;
    emit ui->buttonClearRotation->clicked();
    for (auto i = 0; i < 21; i++) {
        auto singerName = "Test Singer " + QString::number(i);
        m_rotModel.singerAdd(singerName);
        // m_rotModel.regularDelete(singerName);
    }
    connect(&m_timerTest, &QTimer::timeout, [&]() {
        QApplication::beep();
        static bool playing = false;
        static int runs = 0;
        auto dist = std::uniform_int_distribution<int>(0, 19);
        m_rotModel.singerMove(dist(rng), dist(rng));
        ui->tableViewRotation->selectRow(dist(rng));
        int randomNum{0};
        if (m_karaokeSongsModel.rowCount(QModelIndex()) > 1)
        {
            dist = std::uniform_int_distribution<int>(0, m_karaokeSongsModel.rowCount(QModelIndex()) - 1);
            randomNum = dist(rng);
        }
        m_logger->info("{} randomNum: {}", m_loggingPrefix, randomNum);
        ui->tableViewDB->selectRow(randomNum);
        ui->tableViewDB->scrollTo(ui->tableViewDB->selectionModel()->selectedRows().at(0));
        emit ui->tableViewDB->doubleClicked(ui->tableViewDB->selectionModel()->selectedRows().at(0));
        ui->tableViewQueue->selectRow(m_qModel.rowCount() - 1);
        ui->tableViewQueue->scrollTo(ui->tableViewQueue->selectionModel()->selectedRows().at(0));
        if (m_qModel.rowCount() > 2) {
            dist = std::uniform_int_distribution<int>(0, m_qModel.rowCount() - 1);
            int newPos = dist(rng);
            m_qModel.move(m_qModel.rowCount() - 1, newPos);
            ui->tableViewQueue->selectRow(newPos);
            ui->tableViewQueue->scrollTo(ui->tableViewQueue->selectionModel()->selectedRows().at(0));
        }
        auto idx = ui->tableViewQueue->selectionModel()->selectedRows().at(0);
        emit ui->tableViewQueue->doubleClicked(idx);
        ui->tableViewQueue->selectRow(idx.row());
        playing = true;
        QTimer::singleShot(500, this, [this]() {
            auto duration = m_mediaBackendKar.duration();
            auto jumpPoint = duration - 10000;
            m_mediaBackendKar.setPosition(jumpPoint);
        });
        m_logger->info("{} Burn in test cycle: {}", m_loggingPrefix, ++runs);
        ui->labelSinger->setText("Torture run (" + QString::number(runs) + ")");
    });
    m_timerTest.start(13000);
#endif
}

void MainWindow::showAddSingerDialog() {
    auto dlgAddSinger = findChild<DlgAddSinger *>(QString(), Qt::FindDirectChildrenOnly);
    if (dlgAddSinger == nullptr)
    {
        dlgAddSinger = new DlgAddSinger(m_rotModel, this);
        connect(dlgAddSinger, &DlgAddSinger::finished, dlgAddSinger, &DlgAddSinger::deleteLater);
        connect(dlgAddSinger, &DlgAddSinger::newSingerAdded, [&](auto pos) {
            ui->tableViewRotation->selectRow(pos);
            ui->lineEdit->setFocus();
        });
        dlgAddSinger->show();
    } else
        dlgAddSinger->raise();
}

// Starts the autoplay countdown for the next unplayed song in the rotation, but only
// if nothing is playing or paused and no countdown is already running. Triggered by
// song submissions from the embedded API and, when the "auto play first song" setting
// is enabled, by songs added locally through the UI.
QString MainWindow::noSongsToPlayMessage() const {
    const QString base = tr("Sorry, no unsung karaoke songs are currently in any singer's queue");
    if (const int pending = m_youtubeFetcher.pendingCount(); pending > 0) {
        // Otherwise the KJ is told the queue is empty while a request sits right there
        // in the rotation, waiting on its download.
        return base + tr("\n\n%n song(s) requested from YouTube are still downloading and will "
                         "become playable once they finish.", nullptr, pending);
    }
    return base;
}

bool MainWindow::findNextPlayableSinger(const int startPosition, const bool deferCurrentSinger,
                                        okj::RotationSinger &nextSinger, QString &nextSongPath) {
    nextSongPath.clear();
    // Nobody in the rotation is the same answer as nobody with a playable song, and
    // bailing here keeps the search below from reaching for a singer at a position that
    // doesn't exist. That lookup yields the model's placeholder singer, whose id of -1
    // matches any queue rows orphaned by a deleted singer - so an empty rotation could
    // otherwise start playing a song that belongs to nobody.
    if (m_rotModel.singerCount() == 0)
        return false;
    bool empty{false};
    const int curSingerId = m_rotModel.currentSinger();
    int curPos = startPosition;
    // Under "current singer on top", the current singer still physically occupies
    // position 0 when this runs (they aren't moved to the bottom until afterwards), so
    // if their original position was last in line, wrapping around would immediately
    // land back on themselves. Don't let that count as "next" until every other singer
    // has had a chance, otherwise a singer with 2+ queued songs can play back to back.
    const int otherSingers = std::max(static_cast<int>(m_rotModel.singerCount()) - 1, 0);
    int loops = 0;
    while ((nextSongPath == "") && (!empty)) {
        if (loops > static_cast<int>(m_rotModel.singerCount())) {
            empty = true;
        } else {
            if (++curPos >= static_cast<int>(m_rotModel.singerCount()))
                curPos = 0;
            nextSinger = m_rotModel.getSingerAtPosition(curPos);
            const bool turnIsTheirs =
                    !deferCurrentSinger || nextSinger.id != curSingerId || loops >= otherSingers;
            if (turnIsTheirs && !nextSinger.paused) {
                // A video requested from YouTube that hasn't finished downloading is not
                // playable yet. Pass over the singer for this round rather than stalling
                // the rotation or spending their turn on a file that isn't there - the
                // request stays queued and comes back around on the next pass.
                if (const QString candidate = nextSinger.nextSongPath(); songPathIsPlayable(candidate)) {
                    nextSongPath = candidate;
                } else if (!candidate.isEmpty()) {
                    // Logged because the pass-over is otherwise invisible: from the
                    // floor it just looks like the singer is being skipped, and a
                    // download that never lands makes that permanent.
                    m_logger->info("{} Passing over {} - next song is not playable ({}): {}", m_loggingPrefix,
                                   nextSinger.name.toStdString(),
                                   nextSinger.nextSongUnplayableReason().toStdString(),
                                   candidate.toStdString());
                }
            }
            loops++;
        }
    }
    return !empty;
}

void MainWindow::startAutoPlayIfIdle() {
    if (!m_settings.karaokeAutoAdvance() && !m_settings.karaokeAutoPlayFirstSong())
        return;
    if (m_timerKaraokeAA.isActive())
        return;
    auto karState = m_mediaBackendKar.state();
    if (karState == MediaBackend::PlayingState || karState == MediaBackend::PausedState)
        return;

    okj::RotationSinger nextSinger;
    QString nextSongPath;
    int curSingerId = m_rotModel.currentSinger();
    int curPos = m_rotModel.getSinger(curSingerId).position;
    if (m_settings.rotationAltSortOrder())
        curPos = m_curSingerOriginalPosition;
    if (curSingerId == -1)
        curPos = static_cast<int>(m_rotModel.singerCount() - 1);
    if (!findNextPlayableSinger(curPos, true, nextSinger, nextSongPath)) {
        m_logger->info("{} KaraokeAA (idle) - No unplayed songs found, not starting autoplay", m_loggingPrefix);
        return;
    }
    m_kAANextSinger = nextSinger.id;
    m_kAANextSongPath = nextSongPath;
    m_logger->info("{} KaraokeAA (idle) - Resuming autoplay for: {}", m_loggingPrefix, nextSinger.name.toStdString());
    m_timerKaraokeAA.start(m_settings.karaokeAATimeout() * 1000);
    cdgWindow->setNextSinger(nextSinger.name);
    cdgWindow->setNextSong(nextSinger.nextSongArtistTitle());
    cdgWindow->setCountdownSecs(m_settings.karaokeAATimeout());
    cdgWindow->showAlert(true);
}
