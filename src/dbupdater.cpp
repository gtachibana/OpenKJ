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

#define SQL(...) #__VA_ARGS__
#include "dbupdater.h"
#include "okjutil.h"
#include <QHash>
#include <array>
#include <QSqlQuery>
#include <QFileInfo>
#include <QDir>
#include <QDirIterator>
#include <QStandardPaths>
#include <QApplication>
#include "mzarchive.h"
#include "karaokefileinfo.h"

DbUpdater::DbUpdater(QObject *parent) :
        QObject(parent) {
}

// Process files and do database update on the current directory.
// Constraint: access the filesystem as little as possible to optimize performance for slow file access/network.
// Strategy: read list of files to memory and compare list to database to find added or removed files.
bool DbUpdater::process(const QList<QString> &paths, ProcessingOptions options)
{
    // Make sure only one dbupdater runs at a time.
    // Even though the program is primarily single threaded, excessive use of
    // QApplication::processEvents can cause reentrant calls.

    static std::mutex mutex;
    if (!mutex.try_lock()) {
        m_errors.append("Scanner already running");
        return false;
    }
    const std::lock_guard<std::mutex> locker(mutex, std::adopt_lock);

    m_missingFilesSongIds.clear();
    setPaths(paths);

    emit stateChanged("Scanning disk for files...");
    DiskEnumerator diskEnumerator(*this);
    diskEnumerator.findKaraokeFilesOnDisk();

    emit stateChanged("Scanning database for files...");
    QApplication::processEvents();
    DbEnumerator dbEnumerator(*this);
    dbEnumerator.prepareQuery(!options.testFlag(FixMovedFilesSearchInWholeDB));

    emit stateChanged("Checking files against database...");
    qInfo() << "Checking for new songs";
    int progressMax = MAX(diskEnumerator.count(), dbEnumerator.count());

    QStringList newFilesOnDisk; newFilesOnDisk.reserve(20000);
    QVector<DbSongRecord> filesMissingOnDisk;
    bool keepTrackOfMissing = options.testFlag(FixMovedFiles) || options.testFlag(PrepareForRemovalOfMissing);

    int run = 0;
    do {
        // Comparison result:
        //   when negative: file is on disk but not in database.
        //   when positive: file is in database but not on disk.
        //   when 0: file is on disk AND in database.
        int comp_result = 0;

        if (run > 0) {
            if (diskEnumerator.IsValid && dbEnumerator.IsValid) {
                comp_result = QString::compare(diskEnumerator.CurrentFile, dbEnumerator.CurrentRecord.path);
            }
            else {
                comp_result = (int)(dbEnumerator.IsValid) - (int)(diskEnumerator.IsValid);
            }

            if (comp_result < 0) {
                newFilesOnDisk.append(diskEnumerator.CurrentFile);
            }

            if (comp_result > 0 && keepTrackOfMissing) {
                filesMissingOnDisk.append(dbEnumerator.CurrentRecord);
            }

            if (comp_result == 0 && dbEnumerator.CurrentRecord.isDropped) {
                // Add drag'n'dropped files to the list of new songs so they
                // will be properly added (upserted) to the database.
                newFilesOnDisk.append(diskEnumerator.CurrentFile);
            }
        }

        if (comp_result <= 0) {
            diskEnumerator.readNextDiskFile();
        }

        if (comp_result >= 0) {
            dbEnumerator.readNextRecord();
        }
        run++;
        if (shouldUpdateGui()) {
            emit progressChanged(run, progressMax);
            QApplication::processEvents();
        }
    }
    while (diskEnumerator.IsValid || dbEnumerator.IsValid);


    if (options.testFlag(FixMovedFiles) && !newFilesOnDisk.empty() && !filesMissingOnDisk.empty()) {
        fixMissingFiles(filesMissingOnDisk, newFilesOnDisk);
    }

    addFilesToDatabase(newFilesOnDisk);

    if (options.testFlag(PrepareForRemovalOfMissing)) {
        m_missingFilesSongIds.reserve(filesMissingOnDisk.size());
        foreach(const auto &rec, filesMissingOnDisk) {
            m_missingFilesSongIds.append(rec.id);
        }
    }

    return true;
}

void DbUpdater::addFilesToDatabase(const QList<QString> &files)
{
    if (files.empty())
        return;

    emit stateChanged("Adding new files to database...")    ;

    QSqlQuery query;
    query.exec("PRAGMA synchronous=OFF");
    query.exec("PRAGMA cache_size=500000");
    query.exec("PRAGMA temp_store=2");
    query.exec("BEGIN TRANSACTION");
    query.prepare(SQL(
            INSERT INTO dbSongs (discid, artist, title, path, filename, duration, searchstring)
            VALUES(:discid, :artist, :title, :path, :filename, :duration, :searchstring)
            ON CONFLICT(path) DO UPDATE SET
                discid = :discid,
                artist = :artist,
                title = :title,
                filename = :filename,
                duration = :duration,
                searchstring = :searchstring
            WHERE dbSongs.discid IS NOT '!!YOUTUBE!!'
           ));

    MzArchive archive;
    KaraokeFileInfo parser(this);
    QFileInfo fileInfo;
    int loops = 0;

    for (const auto &filePath : files) {
        loops++;
        int duration{-2};
        fileInfo.setFile(filePath);
#ifdef Q_OS_WIN
        if (filePath.contains("*") || filePath.contains("?") || filePath.contains("<") || filePath.contains(">") || filePath.contains("|"))
        {
            // illegal character
            m_errors.append("Illegal character in filename: " + filePath);
            emit progressMessage("Illegal character in filename: " + filePath);
            emit progressChanged(loops, files.length());
            continue;
        }
#endif
        parser.setFile(filePath);

        if (!m_settings.dbLazyLoadDurations())
            duration = parser.getDuration();
        if (filePath.endsWith(".zip", Qt::CaseInsensitive) && !m_settings.dbSkipValidation()) {
            archive.setArchiveFile(filePath);
            if (!archive.isValidKaraokeFile()) {
                m_errors.append(archive.getLastError() + ": " + filePath);
                continue;
            }
        }
        query.bindValue(":discid", parser.getSongId());
        // Trimmed because the embedded API browses by first letter with a plain prefix
        // LIKE on these columns so the index can seek; a leading space would drop the row
        // out of its letter. Media tags in particular often carry stray whitespace.
        query.bindValue(":artist", parser.getArtist().trimmed());
        // If metadata parse wasn't successful, just put the filename in the title field
        query.bindValue(":title", (parser.parsedSuccessfully()) ? parser.getTitle().trimmed()
                                                                : fileInfo.completeBaseName().trimmed());
        query.bindValue(":path", filePath);
        query.bindValue(":filename", fileInfo.completeBaseName());
        query.bindValue(":duration", duration);
        // searchString contains the metadata plus the basename to work around people's libraries that are
        // misnamed and don't import properly or who use media tags and have bad tags.
        query.bindValue(":searchstring", fileInfo.completeBaseName() + " " + parser.getArtist() + " " + parser.getTitle() + " " + parser.getSongId());
        query.exec();
        if (shouldUpdateGui()) {
            emit progressChanged(loops, files.length());
            //emit stateChanged(QString("Importing new files into the karaoke database... %1 of %2").arg(loops).arg(files.length()));
            QApplication::processEvents();
        }
    }
    query.exec("COMMIT");

    emit progressMessage("Done processing new files.");

    if (!m_errors.empty()) {
        emit errorsGenerated(m_errors);
    }
}

int DbUpdater::missingFilesCount()
{
    return m_missingFilesSongIds.length();
}

void DbUpdater::removeMissingFilesFromDatabase()
{
    if (m_missingFilesSongIds.empty())
        return;

    emit stateChanged("Removing missing files from database...");

    QSqlQuery query;
    if (!query.exec("BEGIN TRANSACTION")) {
        emit errorsGenerated(QStringList{query.lastError().text()});
        return;
    }
    const auto abortCleanup = [&]() {
        const auto error = query.lastError().text();
        query.exec("ROLLBACK");
        emit errorsGenerated(QStringList{error});
    };
    if (!query.prepare("DELETE FROM dbSongs WHERE songid = :id"))
        return abortCleanup();
    for (const int id : m_missingFilesSongIds) {
        query.bindValue(":id", id);
        if (!query.exec())
            return abortCleanup();
    }

    if (!query.exec("DELETE FROM queueSongs WHERE song NOT IN (SELECT songid FROM dbSongs)") ||
        !query.exec("DELETE FROM regularSongs WHERE songid NOT IN (SELECT songid FROM dbSongs)") ||
        !query.exec("WITH ranked AS (SELECT qsongid, ROW_NUMBER() OVER "
                    "(PARTITION BY singer ORDER BY position, qsongid) - 1 AS pos FROM queuesongs) "
                    "UPDATE queuesongs SET position = (SELECT pos FROM ranked WHERE ranked.qsongid = queuesongs.qsongid)") ||
        !query.exec("COMMIT"))
        return abortCleanup();
    m_missingFilesSongIds.clear();
}

// Finds all potential supported karaoke files in a given directory
void DbUpdater::DiskEnumerator::findKaraokeFilesOnDisk() {

    emit m_parent.progressChanged(0, 0);

    // cdg and zip files
    QStringList karaoke_files;
    // audio files to match with cdg files
    QStringList audio_files;
    karaoke_files.reserve(200000);
    audio_files.reserve(200000);

    foreach(auto path, m_parent.m_paths ) {
        emit m_parent.stateChanged("Finding karaoke files in " + path);
        QApplication::processEvents();

        int foundInPath = 0;
        QDir dir(path);
        QDirIterator iterator(dir.absolutePath(), QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            iterator.next();
            if (!iterator.fileInfo().isDir()) {
                const std::string ext = iterator.fileInfo().suffix().toLower().toStdString();

                if (std::binary_search(m_parent.karaoke_file_extensions.begin(), m_parent.karaoke_file_extensions.end(), ext)) {
                    karaoke_files.append(iterator.filePath());
                    foundInPath++;
                }
                else if (std::binary_search(m_parent.audio_file_extensions.begin(), m_parent.audio_file_extensions.end(), ext)) {
                    const QString filePath = iterator.filePath();
                    audio_files.append(filePath.left(filePath.lastIndexOf('.')));
                }
            }
            if (m_parent.shouldUpdateGui()) {
                emit m_parent.stateChanged(QString("Scanning %1\n    %2 found, %3 total...")
                                  .arg(path)
                                  .arg(foundInPath)
                                  .arg(karaoke_files.length()));
                QApplication::processEvents();
            }
        }
    }

    emit m_parent.stateChanged("Sorting...");
    QApplication::processEvents();

    karaoke_files.sort();
    audio_files.sort();

    emit m_parent.stateChanged("Done searching for files.");

    m_karaokeFilesOnDisk = karaoke_files;
    m_audioFilesOnDisk = audio_files;
}

void DbUpdater::DiskEnumerator::readNextDiskFile()
{
    bool invalid_file_found;
    do {
        m_i_kar++;
        CurrentFile = m_i_kar < m_karaokeFilesOnDisk.size() ? m_karaokeFilesOnDisk.at(m_i_kar) : nullptr;

        if (CurrentFile != nullptr && CurrentFile.endsWith(".cdg", Qt::CaseInsensitive)) {

            // File type is "cdg" and is only valid if there is an audio file with the same filename.
            // Look for an entry with the same filename in the list of audio files.
            invalid_file_found = true;
            const QString disk_path_without_ext = CurrentFile.left(CurrentFile.length() - 4);

            while (m_i_aud < m_audioFilesOnDisk.size()) {
                int comp_result_audio = disk_path_without_ext.compare(m_audioFilesOnDisk.at(m_i_aud));
                if (comp_result_audio == 0) {
                    // match found!
                    invalid_file_found = false;
                    m_i_aud++;
                    break;
                }
                if (comp_result_audio < 0) {
                    // no match found...
                    break;
                }

                // keep looking - advance to the next audio file in the list
                m_i_aud++;
            }
#ifdef Q_OS_WIN
            // Confirm actual filesystem behavior for mixed-case companions.
            if (invalid_file_found)
                invalid_file_found = findMatchingAudioFile(CurrentFile).isEmpty();
#endif
        }
        else {
            invalid_file_found = false;
        }

    } while (invalid_file_found);
    IsValid = CurrentFile != nullptr;
}

void DbUpdater::DbEnumerator::prepareQuery(bool limitToPaths)
{
    if (!limitToPaths) {
        m_dbSongs.prepare("SELECT songid, path, CASE discid WHEN '!!DROPPED!!' THEN 1 ELSE 0 END FROM dbsongs WHERE discid IS NOT '!!YOUTUBE!!' ORDER BY path");
    }
    else {
        QStringList sql_path_filter;
        for(int i = 0; i < m_parent.m_paths.size(); i++) {
            sql_path_filter.append(QString("path LIKE :pathfilter%1 ESCAPE '!'").arg(i));
        }

        // No paths means no rows, and it has to be said in SQL that parses. Joining an
        // empty filter list produced "... FROM dbsongs WHERE  ORDER BY path", which
        // fails to prepare - and the failure is silent, so the enumerator reported an
        // empty library rather than an error.
        if (sql_path_filter.isEmpty())
            sql_path_filter.append("0");

        m_dbSongs.prepare("SELECT songid, path, CASE discid WHEN '!!DROPPED!!' THEN 1 ELSE 0 END FROM dbsongs WHERE discid IS NOT '!!YOUTUBE!!' AND (" + sql_path_filter.join(" OR ") + ") ORDER BY path");
        for(int i = 0; i < m_parent.m_paths.size(); i++) {
            auto key = QString(":pathfilter%1").arg(i);
            QString prefix = m_parent.m_paths[i];
            prefix.replace("!", "!!").replace("%", "!%").replace("_", "!_");
            m_dbSongs.bindValue(key, prefix + "%");
        }
    }
    m_dbSongs.exec();

    // trick to do count in SQlite:
    m_count = 0;
    if(m_dbSongs.last())
    {
        m_count =  m_dbSongs.at() + 1;
        m_dbSongs.first();
        m_dbSongs.previous();
    }
}

void DbUpdater::DbEnumerator::readNextRecord()
{
    if ((IsValid = m_dbSongs.next())) {
        CurrentRecord = DbSongRecord {
            .id =        m_dbSongs.value(0).toInt(),
            .isDropped = m_dbSongs.value(2).toBool(),
            .path =      m_dbSongs.value(1).toString()
        };
    }
}

void DbUpdater::setPaths(const QList<QString> &paths)
{
    // Normalize paths:
    //  * Ensure ending separator
    //  * Remove any subpath as parent paths are scanned recursively
    m_paths = QStringList();
    foreach(auto path, paths) {
        m_paths << (path.endsWith("/")
                ? path
                : path + "/");
    }

    m_paths.sort();

    int i=1;
    while (i < m_paths.length()) {
        if (m_paths[i].startsWith(m_paths[i-1]) && m_paths[i].length() > m_paths[i-1].length()) {
            m_paths.removeAt(i);
        }
        else {
            i++;
        }
    }
}

// Given a list of files found on disk, checks them against files that are
// currently missing to determine if they've just been moved or their case has just changed.  For any that have
// been determined to have moved, the existing db entry is updated with the new path
// and the entry is removed from the provided existing files list.
void DbUpdater::fixMissingFiles(QVector<DbSongRecord> &filesMissingOnDisk, QStringList &newFilesOnDisk) {

    emit stateChanged("Detecting and updating missing or moved files...");

    int count{0};
    qInfo() << "Looking for missing files";

    // Only a one-to-one basename match can preserve an existing song id.
    QHash<QString, QString> candidates;
    QHash<QString, int> missingCounts;
    for (const auto &file : filesMissingOnDisk)
        ++missingCounts[QFileInfo(file.path).fileName().toCaseFolded()];
    for (const auto &path : newFilesOnDisk) {
        const auto name = QFileInfo(path).fileName().toCaseFolded();
        if (missingCounts.value(name) == 1)
            candidates.insert(name, candidates.contains(name) ? QString() : path);
    }

    // Copy records that are still missing to a new list instead of removing them from filesMissingOnDisk. It's faster that way.
    QVector<DbSongRecord> filesMissingOnDisk_still;
    QSqlQuery query;
    if (!query.exec("BEGIN TRANSACTION")) {
        m_errors.append(query.lastError().text());
        return;
    }
    QStringList matchedPaths;
    query.prepare("UPDATE dbsongs SET path = :newpath WHERE songid = :id");

    foreach(auto missingFile, filesMissingOnDisk) {

        emit progressMessage("Looking for matches to missing db song: " + missingFile.path + "...");
        qInfo() << "Looking for match for missing file: " << missingFile.path;

        QApplication::processEvents();

        bool matchFound = false;
        const auto match = candidates.take(QFileInfo(missingFile.path).fileName().toCaseFolded());
        if (!match.isEmpty()) {
            query.bindValue(":newpath", match);
            query.bindValue(":id", missingFile.id);

            if (query.exec()) {
                emit progressMessage("Found match! Modifying existing song.");
                qInfo() << "Missing file found at new location";
                qInfo() << "  old: " << missingFile.path;
                qInfo() << "  new: " << match;

                matchedPaths.append(match);
                matchFound = true;
            }
            else {
                qInfo() << "Error updating database: " << query.lastError();
            }
        }

        if (!matchFound) {
            filesMissingOnDisk_still.append(missingFile);
            emit progressMessage("No match found");
        }
        count++;
        if (shouldUpdateGui()) {
            emit progressChanged(count, filesMissingOnDisk.size());
        }
    }
    if (!query.exec("COMMIT")) {
        m_errors.append(query.lastError().text());
        query.exec("ROLLBACK");
        return;
    }
    for (const auto &path : matchedPaths)
        newFilesOnDisk.removeOne(path);
    filesMissingOnDisk = filesMissingOnDisk_still;
}

bool DbUpdater::shouldUpdateGui()
{
    if (!m_guiUpdateTimer.isValid())
        m_guiUpdateTimer.start();

    if (m_guiUpdateTimer.elapsed() > 200) {
        m_guiUpdateTimer.restart();
        return true;
    }
    return false;
}

// Returns a list of errors encountered while processing
QStringList DbUpdater::getErrors() {
    return m_errors;
}
