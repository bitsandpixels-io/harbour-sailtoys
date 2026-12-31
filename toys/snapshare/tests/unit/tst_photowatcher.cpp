#include "PhotoWatcher.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <sys/stat.h>
#include <unistd.h>

class TestPhotoWatcher : public QObject
{
    Q_OBJECT

private slots:
    void ignoresPreexistingAndNonImageFiles();
    void detectsNewlyCreatedPngAndJpeg();
    void detectsMovedInImage();
    void updatesWatchedDirectoriesIncrementally();
    void normalizesAndValidatesAccessibleDirectories();
    void watchesNestedDownloadStyleDirectory();
    void detectsMimeTypes();
};

void TestPhotoWatcher::ignoresPreexistingAndNonImageFiles()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const QString preexisting = QDir(tmpDir.path()).filePath(QStringLiteral("existing.png"));
    QVERIFY(PhotoWatcher::createSamplePhoto(preexisting));

    PhotoWatcher watcher;
    watcher.setWatchedDirectories({ tmpDir.path() });

    QSignalSpy spy(&watcher, &PhotoWatcher::photoCaptured);

    // Hidden temp files and text files must not trigger photoCaptured.
    QFile hidden(QDir(tmpDir.path()).filePath(QStringLiteral(".tmp_photo.jpg")));
    QVERIFY(hidden.open(QIODevice::WriteOnly));
    hidden.write("not-an-image");
    hidden.close();

    QFile textFile(QDir(tmpDir.path()).filePath(QStringLiteral("notes.txt")));
    QVERIFY(textFile.open(QIODevice::WriteOnly));
    textFile.write("hello");
    textFile.close();

    QTest::qWait(250);
    QCOMPARE(spy.count(), 0);
}

void TestPhotoWatcher::detectsNewlyCreatedPngAndJpeg()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    PhotoWatcher watcher;
    watcher.setWatchedDirectories({ tmpDir.path() });

    QSignalSpy spy(&watcher, &PhotoWatcher::photoCaptured);

    const QString newPng = QDir(tmpDir.path()).filePath(QStringLiteral("shot1.png"));
    QVERIFY(PhotoWatcher::createSamplePhoto(newPng, QStringLiteral("Unit Test")));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
    QCOMPARE(spy.at(0).at(0).toString(), QFileInfo(newPng).absoluteFilePath());
    QCOMPARE(spy.at(0).at(1).toString(), QStringLiteral("image/png"));

    const QString newJpg = QDir(tmpDir.path()).filePath(QStringLiteral("shot2.jpg"));
    QVERIFY(PhotoWatcher::createSamplePhoto(newJpg, QStringLiteral("Unit JPEG")));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, 2000);
    QCOMPARE(spy.at(1).at(0).toString(), QFileInfo(newJpg).absoluteFilePath());
    QCOMPARE(spy.at(1).at(1).toString(), QStringLiteral("image/jpeg"));
}

void TestPhotoWatcher::detectsMovedInImage()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    PhotoWatcher watcher;
    watcher.setWatchedDirectories({ tmpDir.path() });

    QSignalSpy spy(&watcher, &PhotoWatcher::photoCaptured);

    // Simulate atomic write to hidden temp file followed by rename (IN_MOVED_TO).
    const QString stagingPath = QDir(tmpDir.path()).filePath(QStringLiteral(".staging_shot.png"));
    const QString finalPath = QDir(tmpDir.path()).filePath(QStringLiteral("moved_shot.png"));
    QVERIFY(PhotoWatcher::createSamplePhoto(stagingPath, QStringLiteral("Moved PNG")));
    QTest::qWait(50);
    QCOMPARE(spy.count(), 0);

    QVERIFY(QFile::rename(stagingPath, finalPath));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
    QCOMPARE(spy.at(0).at(0).toString(), QFileInfo(finalPath).absoluteFilePath());
    QCOMPARE(spy.at(0).at(1).toString(), QStringLiteral("image/png"));
}

void TestPhotoWatcher::updatesWatchedDirectoriesIncrementally()
{
    QTemporaryDir dirA;
    QTemporaryDir dirB;
    QVERIFY(dirA.isValid());
    QVERIFY(dirB.isValid());

    PhotoWatcher watcher;
    QSignalSpy spy(&watcher, &PhotoWatcher::photoCaptured);

    watcher.setWatchedDirectories({ dirA.path() });
    QCOMPARE(watcher.watchedDirectories(), QStringList{ QDir::cleanPath(dirA.path()) });

    // Add dirB while keeping dirA watched
    watcher.setWatchedDirectories({ dirA.path(), dirB.path() });
    QCOMPARE(watcher.watchedDirectories().size(), 2);

    const QString photoA = QDir(dirA.path()).filePath(QStringLiteral("a.png"));
    const QString photoB = QDir(dirB.path()).filePath(QStringLiteral("b.png"));
    QVERIFY(PhotoWatcher::createSamplePhoto(photoA));
    QVERIFY(PhotoWatcher::createSamplePhoto(photoB));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, 2000);

    // Remove dirA, keep dirB -> new files in dirA no longer fire
    watcher.setWatchedDirectories({ dirB.path() });
    QCOMPARE(watcher.watchedDirectories(), QStringList{ QDir::cleanPath(dirB.path()) });

    spy.clear();
    QVERIFY(PhotoWatcher::createSamplePhoto(QDir(dirA.path()).filePath(QStringLiteral("ignored_a.png"))));
    QVERIFY(PhotoWatcher::createSamplePhoto(QDir(dirB.path()).filePath(QStringLiteral("kept_b.png"))));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
    QCOMPARE(spy.at(0).at(0).toString(), QFileInfo(QDir(dirB.path()).filePath(QStringLiteral("kept_b.png"))).absoluteFilePath());

    // Clearing all watched folders disables active watching cleanly
    watcher.setWatchedDirectories({});
    QVERIFY(watcher.watchedDirectories().isEmpty());
    spy.clear();
    QVERIFY(PhotoWatcher::createSamplePhoto(QDir(dirB.path()).filePath(QStringLiteral("ignored_b.png"))));
    QTest::qWait(200);
    QCOMPARE(spy.count(), 0);
}

void TestPhotoWatcher::normalizesAndValidatesAccessibleDirectories()
{
    QVERIFY(!PhotoWatcher::defaultDownloadsDirectory().isEmpty());
    QCOMPARE(PhotoWatcher::normalizeDirectoryPath(QStringLiteral("~/Downloads/")),
             QDir::cleanPath(QDir::homePath() + QStringLiteral("/Downloads")));
    QCOMPARE(PhotoWatcher::normalizeDirectoryPath(QStringLiteral("~")),
             QDir::cleanPath(QDir::homePath()));

    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    QVERIFY(PhotoWatcher::isAccessibleDirectory(tmpDir.path()));

    const QString missingDir = QDir(tmpDir.path()).filePath(QStringLiteral("does_not_exist"));
    QVERIFY(!PhotoWatcher::isAccessibleDirectory(missingDir));

    const QString regularFile = QDir(tmpDir.path()).filePath(QStringLiteral("plain.txt"));
    QFile f(regularFile);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("data");
    f.close();
    QVERIFY(!PhotoWatcher::isAccessibleDirectory(regularFile));

    const QString lockedDir = QDir(tmpDir.path()).filePath(QStringLiteral("locked"));
    QVERIFY(QDir().mkpath(lockedDir));
    const QByteArray lockedEncoded = QFile::encodeName(lockedDir);

    PhotoWatcher watcher;
    if (::geteuid() != 0) {
        QCOMPARE(::chmod(lockedEncoded.constData(), 0), 0);
        QVERIFY(!PhotoWatcher::isAccessibleDirectory(lockedDir));

        watcher.setWatchedDirectories({ tmpDir.path(), missingDir, regularFile, lockedDir });
        QCOMPARE(watcher.watchedDirectories(), QStringList{ QDir::cleanPath(tmpDir.path()) });

        // Restore permissions so QTemporaryDir cleanup succeeds.
        QCOMPARE(::chmod(lockedEncoded.constData(), 0700), 0);
    } else {
        watcher.setWatchedDirectories({ tmpDir.path(), missingDir, regularFile });
        QCOMPARE(watcher.watchedDirectories(), QStringList{ QDir::cleanPath(tmpDir.path()) });
    }
    // Missing arbitrary directory must not have been auto-created.
    QVERIFY(!QDir(missingDir).exists());
}

void TestPhotoWatcher::watchesNestedDownloadStyleDirectory()
{
    QTemporaryDir rootDir;
    QVERIFY(rootDir.isValid());

    const QString nestedDownloads = QDir(rootDir.path()).filePath(QStringLiteral("Downloads/Images"));
    QVERIFY(QDir().mkpath(nestedDownloads));

    PhotoWatcher watcher;
    watcher.setWatchedDirectories({ nestedDownloads });
    QCOMPARE(watcher.watchedDirectories(), QStringList{ QDir::cleanPath(nestedDownloads) });

    QSignalSpy spy(&watcher, &PhotoWatcher::photoCaptured);

    // Simulate a browser download writing to a .part file and renaming to .jpg.
    const QString partFile = QDir(nestedDownloads).filePath(QStringLiteral("download_01.jpg.part"));
    const QString finalFile = QDir(nestedDownloads).filePath(QStringLiteral("download_01.jpg"));
    QVERIFY(PhotoWatcher::createSamplePhoto(partFile, QStringLiteral("Download")));
    QTest::qWait(80);
    QCOMPARE(spy.count(), 0);

    QVERIFY(QFile::rename(partFile, finalFile));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
    QCOMPARE(spy.at(0).at(0).toString(), QFileInfo(finalFile).absoluteFilePath());
    QCOMPARE(spy.at(0).at(1).toString(), QStringLiteral("image/jpeg"));
}

void TestPhotoWatcher::detectsMimeTypes()
{
    QCOMPARE(PhotoWatcher::detectMimeType(QStringLiteral("/tmp/a.jpg")), QStringLiteral("image/jpeg"));
    QCOMPARE(PhotoWatcher::detectMimeType(QStringLiteral("/tmp/a.JPEG")), QStringLiteral("image/jpeg"));
    QCOMPARE(PhotoWatcher::detectMimeType(QStringLiteral("/tmp/a.png")), QStringLiteral("image/png"));
    QCOMPARE(PhotoWatcher::detectMimeType(QStringLiteral("/tmp/a.webp")), QStringLiteral("image/webp"));
}

QTEST_MAIN(TestPhotoWatcher)
#include "tst_photowatcher.moc"
