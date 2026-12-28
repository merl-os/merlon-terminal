#include "window.h"
#include "page.h"
#include "pane.h"
#include "titlebar.h"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QMenu>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

/** The window with real shells, in the offscreen platform. */
class WindowTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        QVERIFY(m_folder.isValid());
    }

    void program_data()
    {
        QTest::addColumn<QStringList>("arguments");
        QTest::addColumn<QStringList>("program");
        QTest::addColumn<QStringList>("rest");
        QTest::newRow("none") << QStringList{u"t"_s, u"--workdir"_s, u"/"_s} << QStringList{} << QStringList{u"t"_s, u"--workdir"_s, u"/"_s};
        QTest::newRow("apart") << QStringList{u"t"_s, u"-e"_s, u"ls"_s, u"-e"_s, u"a b"_s} << QStringList{u"ls"_s, u"-e"_s, u"a b"_s} << QStringList{u"t"_s};
        QTest::newRow("a single line") << QStringList{u"t"_s, u"-e"_s, u"ls -l 'a b'"_s} << QStringList{u"ls"_s, u"-l"_s, u"a b"_s} << QStringList{u"t"_s};
        QTest::newRow("for the shell") << QStringList{u"t"_s, u"-e"_s, u"ls | wc"_s} << QStringList{u"/bin/sh"_s, u"-c"_s, u"ls | wc"_s} << QStringList{u"t"_s};
        QTest::newRow("nothing after it") << QStringList{u"t"_s, u"-e"_s} << QStringList{} << QStringList{u"t"_s};
    }
    void program()
    {
        QFETCH(QStringList, arguments);
        QTEST(Command::takeProgram(arguments), "program");
        QTEST(arguments, "rest");
    }

    void programInItsFolder()
    {
        Window window({.folder = m_folder.path(), .program = {u"/bin/sh"_s, u"-c"_s, u"pwd >here"_s}, .profile = {}});
        QFile written(m_folder.filePath(u"here"_s));
        QTRY_VERIFY(written.size() > 0);
        QVERIFY(written.open(QIODevice::ReadOnly));
        QCOMPARE(QString::fromLocal8Bit(written.readAll()).trimmed(), QDir(m_folder.path()).canonicalPath());
        // It closes when the program ends.
        QTRY_COMPARE(window.count(), 0);
    }

    void tabs()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}});
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCOMPARE(window.count(), 1);
        QVERIFY(window.current()->current()->isValid());
        QTRY_COMPARE(QDir(window.current()->current()->folder()).canonicalPath(), QDir(m_folder.path()).canonicalPath());

        // A new one opens in the same folder, and is the one that is seen.
        window.action(u"new-tab"_s)->trigger();
        QCOMPARE(window.count(), 2);
        Page *second = window.page(1);
        QCOMPARE(window.current(), second);
        QTRY_COMPARE(QDir(second->current()->folder()).canonicalPath(), QDir(m_folder.path()).canonicalPath());

        // They go round.
        window.action(u"next-tab"_s)->trigger();
        QCOMPARE(window.current(), window.page(0));
        window.action(u"previous-tab"_s)->trigger();
        QCOMPARE(window.current(), second);

        // When moving them, each one keeps its terminal.
        window.findChild<Tabs *>()->moveTab(1, 0);
        QCOMPARE(window.page(0), second);
        QCOMPARE(window.current(), second);

        // “exit” closes its tab, and the last one, the window.
        QTRY_VERIFY(second->current()->runningProgram().isEmpty());
        second->current()->sendText(u"exit\n"_s);
        QTRY_COMPARE(window.count(), 1);
        QVERIFY(window.current() && window.current() != second);
        QVERIFY(window.closeTab(0));
        QTRY_VERIFY(!window.isVisible());
    }

    void panes()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}});
        window.show();
        window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&window));
        Page *page = window.current();
        Pane *left = page->current();
        page->split(Qt::Horizontal);
        QCOMPARE(page->panes().size(), 2);
        Pane *right = page->current();
        QVERIFY(right != left);
        page->split(Qt::Vertical);
        Pane *below = page->current();
        QCOMPARE(page->panes().size(), 3);
        QCoreApplication::processEvents();
        QVERIFY(left->width() > 100 && right->width() > 100 && below->height() > 100);
        QVERIFY(left->height() > right->height());

        page->moveFocus(Qt::UpArrow);
        QCOMPARE(page->current(), right);
        page->moveFocus(Qt::LeftArrow);
        QCOMPARE(page->current(), left);
        page->moveFocus(Qt::LeftArrow);
        QCOMPARE(page->current(), left);

        page->closeCurrent();
        QCOMPARE(page->panes().size(), 2);
        QTRY_VERIFY(right->isVisible() && below->isVisible());
        page->closeCurrent();
        page->closeCurrent();
        QTRY_COMPARE(window.count(), 0);
    }

    void runningProgram()
    {
        Window window({.folder = m_folder.path(), .program = {u"/bin/sleep"_s, u"60"_s}, .profile = {}});
        window.show();
        QTest::qWait(500);
        // It is what the terminal was opened for, so there is no shell to go back to.
        QCOMPARE(window.count(), 1);

        window.addTab({.folder = m_folder.path(), .program = {}, .profile = {}});
        Pane *pane = window.current()->current();
        QVERIFY(pane->runningProgram().isEmpty());
        pane->sendText(u"sleep 60\n"_s);
        QTRY_COMPARE(pane->runningProgram(), u"sleep"_s);
    }

    /** The tabs are narrower when there are many, and always leave room for the rest of the bar. */
    void manyTabs()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}});
        window.resize(800, 500);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        const auto *tabs = window.findChild<Tabs *>();
        const int one = tabs->tabRect(0).width();
        for (int i = 0; i < 4; ++i) {
            window.addTab({.folder = m_folder.path(), .program = {}, .profile = {}});
        }
        QCoreApplication::processEvents();
        QVERIFY(tabs->tabRect(0).width() < one);
        const auto *close = window.findChildren<CaptionButton *>().last();
        QVERIFY(tabs->geometry().right() < close->geometry().left() - 100);
        QCOMPARE(close->geometry().right(), close->parentWidget()->rect().right());
    }

    void everyShortcutIsOne()
    {
        Window window({.folder = m_folder.path(), .program = {}, .profile = {}});
        QStringList seen;
        for (const QAction *action : window.actions()) {
            for (const QKeySequence &keys : action->shortcuts()) {
                QVERIFY2(!seen.contains(keys.toString()), qPrintable(keys.toString()));
                seen.append(keys.toString());
            }
        }
        QVERIFY(seen.size() > 15);
    }

private:
    QTemporaryDir m_folder;
};

QTEST_MAIN(WindowTest)
#include "windowtest.moc"
